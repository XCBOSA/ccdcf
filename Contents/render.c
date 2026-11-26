#include "render.h"
#include "mesh.h"
#include <SDL3/SDL.h>
#include <ccd_sdl.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { float m[16],eye[4],right[4],up[4],forward[4]; } Camera;
typedef struct { float pose[4],motion[4],from[4],to[4]; } Object;
static SDL_Window *surface;
static SDL_GPUDevice *gpu;
static SDL_GPUGraphicsPipeline *pipeline;
static SDL_GPUBuffer *mesh;
static SDL_GPUTexture *depth;
static RelayMeshes geometry;
static unsigned depth_w,depth_h,logged_w,logged_h;
static int surface_w,surface_h,video;
static char diagnostic[256];
const char *relay_video_error(void) { return diagnostic; }

static V3 v3(float x,float y,float z) { return (V3){x,y,z}; }
static V3 cross(V3 a,V3 b) { return v3(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x); }
static V3 add(V3 a,V3 b,float k) { return v3(a.x+b.x*k,a.y+b.y*k,a.z+b.z*k); }
static float dot(V3 a,V3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
static void xyzw(float dst[4],V3 v,float w) { dst[0]=v.x;dst[1]=v.y;dst[2]=v.z;dst[3]=w; }
static int read_shader(char **source,size_t *bytes) {
    const size_t limit=32768u;
    FILE *f=fopen("Shaders/relay.metal","rb");
    if (!f) return SDL_SetError("找不到 Shaders/relay.metal");
    char *memory=(char *)malloc(limit+1);
    if (!memory) { fclose(f);return SDL_SetError("着色器内存不足"); }
    size_t n=fread(memory,1,limit+1,f);
    int failed=ferror(f);fclose(f);
    if (failed || n==0 || n>limit) { free(memory);return SDL_SetError("着色器不可读或超过大小限制"); }
    memory[n]=0;*source=memory;*bytes=n;return 1;
}
static SDL_GPUShader *shader(const char *src,size_t n,const char *entry,SDL_GPUShaderStage stage) {
    SDL_GPUShaderCreateInfo info={0};
    info.code=(const Uint8 *)src;info.code_size=n;info.entrypoint=entry;
    info.format=SDL_GPU_SHADERFORMAT_MSL;info.stage=stage;
    info.num_uniform_buffers=stage==SDL_GPU_SHADERSTAGE_VERTEX ? 2u : 0u;
    return SDL_CreateGPUShader(gpu,&info);
}
static int setup_pipeline(void) {
    char *src=NULL;size_t n=0;
    if (!read_shader(&src,&n)) return 0;
    SDL_GPUShader *v=shader(src,n,"relayVertex",SDL_GPU_SHADERSTAGE_VERTEX);
    SDL_GPUShader *f=v ? shader(src,n,"relayFragment",SDL_GPU_SHADERSTAGE_FRAGMENT) : NULL;
    free(src);
    if (!f) { if (v) SDL_ReleaseGPUShader(gpu,v);return 0; }
    SDL_GPUVertexAttribute inputs[]={
        {0,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,offsetof(RelayVertex,pos)},
        {1,0,SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM,offsetof(RelayVertex,rgb)},
        {2,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,offsetof(RelayVertex,oct)}
    };
    SDL_GPUVertexBufferDescription binding={0,sizeof(RelayVertex),SDL_GPU_VERTEXINPUTRATE_VERTEX,0};
    SDL_GPUColorTargetDescription color={.format=SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM};
    color.blend_state=(SDL_GPUColorTargetBlendState){
        .src_color_blendfactor=SDL_GPU_BLENDFACTOR_SRC_ALPHA,.dst_color_blendfactor=SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,
        .color_blend_op=SDL_GPU_BLENDOP_ADD,.src_alpha_blendfactor=SDL_GPU_BLENDFACTOR_ONE,
        .dst_alpha_blendfactor=SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA,.alpha_blend_op=SDL_GPU_BLENDOP_ADD,.enable_blend=true
    };
    SDL_GPUGraphicsPipelineCreateInfo info={0};
    info.vertex_shader=v;info.fragment_shader=f;info.primitive_type=SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.vertex_input_state=(SDL_GPUVertexInputState){&binding,1,inputs,3};
    info.rasterizer_state.enable_depth_clip=true;
    info.depth_stencil_state.enable_depth_test=true;info.depth_stencil_state.enable_depth_write=true;
    info.depth_stencil_state.compare_op=SDL_GPU_COMPAREOP_LESS;
    info.target_info=(SDL_GPUGraphicsPipelineTargetInfo){
        .color_target_descriptions=&color,.num_color_targets=1,
        .depth_stencil_format=SDL_GPU_TEXTUREFORMAT_D32_FLOAT,.has_depth_stencil_target=true
    };
    pipeline=SDL_CreateGPUGraphicsPipeline(gpu,&info);
    SDL_ReleaseGPUShader(gpu,f);SDL_ReleaseGPUShader(gpu,v);
    return pipeline!=NULL;
}
static int upload_geometry(void) {
    Uint64 start=SDL_GetTicksNS();
    RelayVertex *vertices=(RelayVertex *)malloc(MESH_CAPACITY*sizeof *vertices);
    if (!vertices) return SDL_SetError("场景几何内存不足");
    geometry=relay_make_meshes(vertices,MESH_CAPACITY);
    Uint32 size=(geometry.effect.first+geometry.effect.count)*(Uint32)sizeof(RelayVertex);
    if (!size) { free(vertices);return SDL_SetError("场景几何超过预算"); }
    SDL_GPUBufferCreateInfo a={SDL_GPU_BUFFERUSAGE_VERTEX,size,0};
    SDL_GPUTransferBufferCreateInfo b={SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,size,0};
    mesh=SDL_CreateGPUBuffer(gpu,&a);
    SDL_GPUTransferBuffer *transfer=mesh ? SDL_CreateGPUTransferBuffer(gpu,&b) : NULL;
    if (!transfer) { free(vertices);return 0; }
    void *dst=SDL_MapGPUTransferBuffer(gpu,transfer,false);
    if (!dst) { free(vertices);SDL_ReleaseGPUTransferBuffer(gpu,transfer);return 0; }
    memcpy(dst,vertices,size);
    free(vertices);
    SDL_UnmapGPUTransferBuffer(gpu,transfer);
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(gpu);
    SDL_GPUCopyPass *copy=cmd ? SDL_BeginGPUCopyPass(cmd) : NULL;
    int ok=0;
    if (copy) {
        SDL_GPUTransferBufferLocation from={transfer,0};
        SDL_GPUBufferRegion to={mesh,0,size};
        SDL_UploadToGPUBuffer(copy,&from,&to,false);
        SDL_EndGPUCopyPass(copy);
        ok=SDL_SubmitGPUCommandBuffer(cmd);
    } else if (cmd) SDL_CancelGPUCommandBuffer(cmd);
    SDL_ReleaseGPUTransferBuffer(gpu,transfer);
    if (ok) printf("RELAY geometry immutable=%u bytes=%.0f build-upload-ms=%.2f\n",size/(unsigned)sizeof(RelayVertex),
        (double)size,(double)(SDL_GetTicksNS()-start)/1000000.);
    return ok;
}
static SDL_Window *make_window(int w,int h) {
    return SDL_CreateWindow("潮汐中继",w,h,SDL_WINDOW_RESIZABLE);
}
void relay_video_close(void) {
    if (depth) SDL_ReleaseGPUTexture(gpu,depth);
    if (mesh) SDL_ReleaseGPUBuffer(gpu,mesh);
    if (pipeline) SDL_ReleaseGPUGraphicsPipeline(gpu,pipeline);
    if (surface) {
        if (gpu) SDL_ReleaseWindowFromGPUDevice(gpu,surface);
        SDL_DestroyWindow(surface);
    }
    if (gpu) SDL_DestroyGPUDevice(gpu);
    if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    depth=NULL;mesh=NULL;pipeline=NULL;surface=NULL;gpu=NULL;video=0;depth_w=depth_h=logged_w=logged_h=0;
}
int relay_video_open(int w,int h) {
    if (surface) return 1;
    const char *step="SDL_Init";
    if (!SDL_Init(SDL_INIT_VIDEO)) goto fail;
    video=1;
    step="CCDUI 嵌入";if (!ccd_sdl_use_ccdui()) goto fail;
    step="Metal 设备";if (!(gpu=SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL,false,NULL))) goto fail;
    step="渲染窗口";
    surface=make_window(w,h);
    if (!surface || !SDL_ClaimWindowForGPUDevice(gpu,surface)) goto fail;
    surface_w=w;surface_h=h;
    step="Metal 管线";if (!setup_pipeline()) goto fail;
    step="静态几何上传";if (!upload_geometry()) goto fail;
    diagnostic[0]=0;
    return 1;
fail:
    snprintf(diagnostic,sizeof diagnostic,"%s：%s",step,SDL_GetError());
    fprintf(stderr,"Relay GPU: %s\n",diagnostic);fflush(stderr);
    relay_video_close();
    return 0;
}
int relay_video_resize(int w,int h) {
    if (!surface || w<1 || h<1) return 0;
    if (w==surface_w && h==surface_h) return 1;
    const char *driver=SDL_GetCurrentVideoDriver();
    if ((!driver || strcmp(driver,"ccd")!=0) && SDL_SetWindowSize(surface,w,h)) {
        surface_w=w;surface_h=h;return 1;
    }
    /* CCD has no SetWindowSize backend. Generic SDL may still return true,
       although the remote GPU surface remains unchanged. Recreate it. */
    SDL_Window *replacement=make_window(w,h);
    SDL_Window *previous=surface;
    if (!replacement) {
        /* Some host configurations allow just one SDL surface. Do not tear
           down the game state or the GPU resources when re-opening. */
        SDL_ReleaseWindowFromGPUDevice(gpu,previous);
        SDL_DestroyWindow(previous);
        surface=NULL;
        replacement=make_window(w,h);
        if (replacement && SDL_ClaimWindowForGPUDevice(gpu,replacement)) {
            surface=replacement;surface_w=w;surface_h=h;return 1;
        }
        if (replacement) SDL_DestroyWindow(replacement);
        previous=make_window(surface_w,surface_h);
        if (previous) {
            if (SDL_ClaimWindowForGPUDevice(gpu,previous)) surface=previous;
            else SDL_DestroyWindow(previous);
        }
        return 0;
    }
    SDL_ReleaseWindowFromGPUDevice(gpu,previous);
    if (!SDL_ClaimWindowForGPUDevice(gpu,replacement)) {
        SDL_DestroyWindow(replacement);
        if (!SDL_ClaimWindowForGPUDevice(gpu,previous)) {
            SDL_DestroyWindow(previous);
            surface=NULL;
        }
        return 0;
    }
    surface=replacement;surface_w=w;surface_h=h;
    SDL_DestroyWindow(previous);
    return 1;
}
static int want_depth(unsigned w,unsigned h) {
    if (depth && w==depth_w && h==depth_h) return 1;
    SDL_GPUTextureCreateInfo info={.type=SDL_GPU_TEXTURETYPE_2D,.format=SDL_GPU_TEXTUREFORMAT_D32_FLOAT};
    info.usage=SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;info.width=w;info.height=h;
    info.layer_count_or_depth=1;info.num_levels=1;info.sample_count=SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *next=SDL_CreateGPUTexture(gpu,&info);
    if (!next) return 0;
    if (depth) SDL_ReleaseGPUTexture(gpu,depth);
    depth=next;depth_w=w;depth_h=h;return 1;
}
static Camera view_camera(V3 eye,V3 f,V3 s,V3 u,float aspect,float time) {
    Camera out={0};
    float view[16]={s.x,u.x,-f.x,0,s.y,u.y,-f.y,0,s.z,u.z,-f.z,0,-dot(s,eye),-dot(u,eye),dot(f,eye),1};
    const float near=.048f,far=252.f;
    const float y=fminf(1.46f,1.24f*aspect),x=y/aspect;
    float pr[16]={x,0,0,0,0,y,0,0,0,0,far/(near-far),-1,0,0,near*far/(near-far),0};
    for (int c=0;c<4;++c) for (int r=0;r<4;++r)
        for (int j=0;j<4;++j) out.m[c*4+r]+=pr[j*4+r]*view[c*4+j];
    xyzw(out.eye,eye,time);xyzw(out.right,s,1.f/x);xyzw(out.up,u,1.f/y);xyzw(out.forward,f,0.f);
    return out;
}
static void draw(SDL_GPUCommandBuffer *cmd,SDL_GPURenderPass *pass,RelaySpan part,const Object *object) {
    SDL_PushGPUVertexUniformData(cmd,1,object,sizeof *object);
    SDL_DrawGPUPrimitives(pass,part.count,1,part.first,0);
}
static int in_view(const Unit *u,V3 eye,V3 f,V3 right,V3 up,const Camera *camera) {
    /* The radius covers the full falling pose and ground shadow. Keep
       straddling characters visible; reject only spheres fully outside. */
    V3 at=v3(u->x-eye.x,.87f-eye.y,u->z-eye.z);
    float z=dot(at,f);
    float x=camera->right[3],y=camera->up[3],radius=1.68f;
    return z>=-radius && fabsf(dot(at,right))<=z*x+radius*(1.f+x) &&
        fabsf(dot(at,up))<=z*y+radius*(1.f+y);
}
static void effects(const Arena *a,SDL_GPUCommandBuffer *cmd,SDL_GPURenderPass *pass) {
    /* Bounded, short-lived crosses. No transfer buffer and no particle
       allocation in the frame loop. Draw only currently visible state. */
    for (unsigned i=0;i<PULSE_MAX;++i) {
        const Pulse *p=&a->pulses[i];
        if (p->life<=0.f) continue;
        float age=(p->hit?.26f:.115f)-p->life;
        V3 from=p->origin,delta=add(p->end,from,-1.f);from.y-=.105f;
        Object sample={0};
        if (age<.084f && dot(delta,delta)>.002f) {
            xyzw(sample.from,add(from,delta,relay_clamp(0.f,age*12.f,.77f)),p->team ? -1.f:1.f);
            xyzw(sample.to,p->end,.014f+.010f*(1.f-age/.084f));
            draw(cmd,pass,geometry.effect,&sample);
        }
        if (!p->hit) continue;
        float st=relay_clamp(0.f,age/.26f,1.f),power=1.f-st;
        for (int k=0;k<(p->elimination?4:2);++k) {
            float angle=(float)k*2.39996f+(float)i*.81f;
            V3 v=v3(cosf(angle),.90f+(float)k*.12f,sinf(angle));
            V3 at=add(p->end,v,age*(p->elimination?3.2f:1.44f));
            at.y-=age*age*3.1f;
            xyzw(sample.from,at,p->team?-1.f:1.f);
            xyzw(sample.to,add(at,v,.055f+power*.112f),.012f+.018f*power);
            draw(cmd,pass,geometry.effect,&sample);
        }
    }
}
int relay_video_frame(const Arena *a,float yaw,float pitch,int match) {
    if (!surface) return RELAY_FRAME_ERROR;
    V3 eye=v3(a->units[0].x,EYE_Y,a->units[0].z);
    const float tm=(float)(SDL_GetTicks()%480000u)*.001f;
    if (!match) {
        /* Original venue, live 3D, not a flat loading backdrop. */
        eye=v3(12.75f+sinf(tm*.18f)*1.4f,4.2f,23.8f);
        yaw=-.38f;pitch=-.125f;
    }
    if (match && a->units[0].hp<=0) eye.y=.84f;
    V3 f=pulse_direction(yaw,pitch),right=v3(cosf(yaw),0,sinf(yaw)),up=cross(right,f);
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(gpu);
    if (!cmd) return RELAY_FRAME_ERROR;
    SDL_GPUTexture *swap=NULL;
    Uint32 w=0,h=0;
    if (!SDL_AcquireGPUSwapchainTexture(cmd,surface,&swap,&w,&h)) {
        SDL_CancelGPUCommandBuffer(cmd);return RELAY_FRAME_ERROR;
    }
    if (!swap || !w || !h) return SDL_SubmitGPUCommandBuffer(cmd) ? RELAY_FRAME_SKIPPED : RELAY_FRAME_ERROR;
    if (w!=logged_w || h!=logged_h) {
        printf("RELAY backing drawable=%ux%u\n",(unsigned)w,(unsigned)h);
        logged_w=w;logged_h=h;
    }
    if (!want_depth(w,h)) { SDL_SubmitGPUCommandBuffer(cmd);return RELAY_FRAME_ERROR; }
    Camera camera=view_camera(eye,f,right,up,(float)w/(float)h,tm);
    SDL_GPUColorTargetInfo color={0};
    color.texture=swap;color.load_op=SDL_GPU_LOADOP_CLEAR;color.store_op=SDL_GPU_STOREOP_STORE;
    color.clear_color=(SDL_FColor){.24f,.33f,.39f,1.f};
    SDL_GPUDepthStencilTargetInfo z={0};
    z.texture=depth;z.clear_depth=1;z.load_op=SDL_GPU_LOADOP_CLEAR;z.store_op=SDL_GPU_STOREOP_DONT_CARE;
    z.stencil_load_op=SDL_GPU_LOADOP_DONT_CARE;
    SDL_GPURenderPass *pass=SDL_BeginGPURenderPass(cmd,&color,1,&z);
    if (!pass) { SDL_SubmitGPUCommandBuffer(cmd);return RELAY_FRAME_ERROR; }
    SDL_BindGPUGraphicsPipeline(pass,pipeline);
    SDL_PushGPUVertexUniformData(cmd,0,&camera,sizeof camera);
    SDL_GPUBufferBinding b={mesh,0};
    SDL_BindGPUVertexBuffers(pass,0,&b,1);
    const Object empty={0};
    draw(cmd,pass,geometry.environment,&empty);
    if (match) {
        for (int i=1;i<UNIT_MAX;++i) {
            if (i%TEAM_MAX>=a->per_team) continue;
            const Unit *u=&a->units[i];
            float death=u->hp>0.f?0.f:1.f+RESPAWN_SECONDS-u->spawn;
            if (death>1.f+ELIMINATION_SECONDS || !in_view(u,eye,f,right,up,&camera)) continue;
            const Object obj={{u->x,u->z,cosf(u->yaw),sinf(u->yaw)},
                {u->gait,u->pace,u->team ? -1.f:1.f,death},
                {u->flash,u->recoil,0,0},{0}};
            draw(cmd,pass,geometry.robot,&obj);
        }
        if (a->units[0].hp>0 && !a->finished) {
            Object tool={0};
            tool.from[0]=a->units[0].gait;
            tool.from[1]=a->units[0].recoil;
            tool.from[2]=a->units[0].pace;
            draw(cmd,pass,geometry.tool,&tool);
        }
        effects(a,cmd,pass);
    }
    SDL_EndGPURenderPass(pass);
    return SDL_SubmitGPUCommandBuffer(cmd) ? RELAY_FRAME_READY : RELAY_FRAME_ERROR;
}
