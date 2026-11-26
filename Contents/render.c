#include "render.h"
#include <SDL3/SDL.h>
#include <ccd_sdl.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

typedef struct { float pos[3]; unsigned char rgba[4]; } Vertex;
enum { VERTEX_MAX=16384 };
static Vertex vertices[VERTEX_MAX];
static unsigned count, world_count;
static SDL_Window *surface;
static SDL_GPUDevice *gpu;
static SDL_GPUGraphicsPipeline *pipeline;
static SDL_GPUBuffer *world_mesh,*live_mesh;
static SDL_GPUTransferBuffer *transfer;
static SDL_GPUTexture *depth;
static unsigned depth_w,depth_h;
static int surface_w,surface_h, video;
static char diagnostic[256];
const char *relay_video_error(void) { return diagnostic; }

static float dot(V3 a,V3 b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
static V3 v3(float x,float y,float z) { return (V3){x,y,z}; }
static V3 plus(V3 p,V3 q,float f) { return v3(p.x+q.x*f,p.y+q.y*f,p.z+q.z*f); }
static V3 unit(V3 p) {
    float n=sqrtf(dot(p,p));
    return n>.00001f ? v3(p.x/n,p.y/n,p.z/n) : v3(1,0,0);
}
static V3 cross(V3 a,V3 b) { return v3(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x); }
static unsigned shade(unsigned s,float k) {
    unsigned r=(unsigned)(((s>>16)&255u)*k),g=(unsigned)(((s>>8)&255u)*k),b=(unsigned)((s&255u)*k);
    return r<<16|g<<8|b;
}
static void vertex(V3 p,unsigned rgb) {
    if (count>=VERTEX_MAX) return;
    vertices[count++]=(Vertex){{p.x,p.y,p.z},{(unsigned char)(rgb>>16),(unsigned char)(rgb>>8),(unsigned char)rgb,255}};
}
static void gradient(V3 a,V3 b,V3 c,V3 d,unsigned low,unsigned high) {
    if (count+6>VERTEX_MAX) return;
    vertex(a,low);vertex(b,low);vertex(c,high);vertex(a,low);vertex(c,high);vertex(d,high);
}
static void quad(V3 a,V3 b,V3 c,V3 d,unsigned rgb) { gradient(a,b,c,d,rgb,rgb); }
typedef struct { V3 origin; float c,s; } Pose;
static V3 orient(Pose p,float x,float y,float z) {
    return v3(p.origin.x+x*p.c-z*p.s,p.origin.y+y,p.origin.z+z*p.c+x*p.s);
}
static void part(Pose p,float x,float y,float z,float w,float h,float l,unsigned col) {
    V3 a=orient(p,x,y,z),b=orient(p,x+w,y,z),c=orient(p,x+w,y,z+l),d=orient(p,x,y,z+l);
    V3 e=orient(p,x,y+h,z),f=orient(p,x+w,y+h,z),g=orient(p,x+w,y+h,z+l),h1=orient(p,x,y+h,z+l);
    quad(e,f,g,h1,col);
    quad(a,b,f,e,shade(col,.80f));quad(b,c,g,f,shade(col,.60f));
    quad(c,d,h1,g,shade(col,.68f));quad(d,a,e,h1,shade(col,.87f));
    quad(a,b,c,d,shade(col,.54f));
}
static void box(float x,float y,float z,float w,float h,float l,unsigned col) {
    part((Pose){{0,0,0},1,0},x,y,z,w,h,l,col);
}
static void floor_quad(float x,float y,float z,float w,float l,unsigned col) {
    quad(v3(x,y,z),v3(x+w,y,z),v3(x+w,y,z+l),v3(x,y,z+l),col);
}
static void pole_disc(V3 center,float radius,unsigned col) {
    for (int i=0;i<16;++i) {
        float a=i*(2.f*PI_F/16.f),b=(i+1)*(2.f*PI_F/16.f);
        vertex(center,col);
        vertex(v3(center.x+cosf(a)*radius,center.y,center.z+sinf(a)*radius),col);
        vertex(v3(center.x+cosf(b)*radius,center.y,center.z+sinf(b)*radius),col);
    }
}
static void beam(V3 p,V3 q,float width,unsigned col) {
    V3 d=unit(v3(q.x-p.x,q.y-p.y,q.z-p.z));
    V3 side=unit(cross(d,v3(0,1,0))), up=unit(cross(side,d));
    quad(plus(p,side,-width),plus(q,side,-width),plus(q,side,width),plus(p,side,width),col);
    quad(plus(p,up,-width),plus(q,up,-width),plus(q,up,width),plus(p,up,width),col);
}
static void cover_model(Cover b) {
    static const unsigned shell[]={0x5d8293,0x527981,0xb6976f,0x596a80};
    static const unsigned lamp[]={0x9cfff4,0x78dfd3,0xffd899,0xbdd7ff};
    float w=b.x1-b.x0,l=b.z1-b.z0;
    unsigned color=shell[b.finish],sign=lamp[b.finish];
    box(b.x0,0,b.z0,w,b.h-.13f,l,color);
    box(b.x0,b.h-.13f,b.z0,w,.13f,l,b.finish==2 ? 0xd5ad7a : 0x809ba8);
    float seam=fminf(.22f,w*.10f);
    for (float x=b.x0+.22f; x+seam<b.x1; x+=.82f) {
        box(x,.10f,b.z0-.004f,seam,b.h-.25f,.008f,shade(color,.75f));
        box(x,.10f,b.z1-.004f,seam,b.h-.25f,.008f,shade(color,.75f));
    }
    if (w>.9f && b.h>1.1f) for (int side=0;side<2;++side) {
        float z=side ? b.z1-.012f : b.z0-.012f;
        box(b.x0+.19f,b.h-.49f,z,w-.38f,.30f,.024f,0x213645);
        box(b.x0+.22f,b.h-.34f,z-.002f,w-.44f,.035f,.028f,sign);
        for (int i=0;i<3;++i) box(b.x0+.27f+i*.139f,b.h-.445f,z-.008f,.073f,.049f,.039f,sign);
    }
}
static void stage_model(void) {
    count=0;
    /* Mesh and palette are procedural and original, including every sign. */
    floor_quad(-122,-1.42f,-122,244,244,0x254b65);
    for (unsigned i=0;i<160;++i) {
        float x=(float)((i*113u+17u)%174u)-87.f,z=(float)((i*71u+19u)%176u)-88.f;
        if (fabsf(x)<16.f && fabsf(z)<22.f) continue;
        floor_quad(x,-1.416f,z,.35f+(float)(i%11)*.29f,.036f+(float)(i%4)*.016f,i%3 ? 0x315c75 : 0x427888);
    }
    box(-15.25f,-.73f,-21.24f,30.5f,.73f,42.48f,0x344959);
    for (int x=0;x<10;++x) for (int z=0;z<14;++z) {
        unsigned grey=(unsigned)((x*41+z*17+x*z*13)%6);
        floor_quad(-15.f+(float)x*3,.006f,-21.f+(float)z*3,2.98f,2.98f,0x506571u+grey*0x030302u);
    }
    for (int side=-1;side<=1;side+=2) {
        float x=side<0?-15.28f:15.f,z=side<0?-21.28f:21.f;
        box(x,0,-21.28f,.28f,.75f,42.56f,0x657d8b);
        box(-15.f,0,z,30.f,.75f,.28f,0x607887);
        box(x,.72f,-21.28f,.28f,.035f,42.56f,0xa1c2c5);
        for (int i=0;i<19;++i) {
            float k=-20.f+i*2.18f;
            floor_quad(side*13.85f,.011f,k,.088f,1.01f,0xa0c4c0);
            if (i%3==0) box(x-.036f,.79f,k,.35f,.21f,.35f,0xddf1cf);
        }
    }
    for (int i=0;i<relay_cover_count;++i) cover_model(relay_cover[i]);
    for (int side=-1;side<=1;side+=2) {
        unsigned t=side>0 ? 0x76ebe3 : 0xffbd7b;
        float z=side*20.35f;
        for (int i=-2;i<=2;++i) {
            float x=i*4.f;
            floor_quad(x-.49f,.014f,side*17.0f-.49f,.98f,.98f,0x3a5466);
            floor_quad(x-.50f,.016f,side*17.0f+.43f,1.0f,.064f,t);
        }
        for (int j=-1;j<=1;j+=2) {
            box(j*10.4f-.23f,0,z-.23f,.46f,4.85f,.46f,0x41546a);
            box(j*10.4f-.26f,3.99f,z-.26f,.52f,.16f,.52f,t);
        }
        box(-10.4f,4.48f,z-.16f,20.80f,.30f,.32f,0x516c81);
        box(-3.6f,4.48f,z-.23f,7.20f,.074f,.46f,t);
    }
    /* An elevated radio array and pale ocean pylons define the skyline. */
    box(-2.76f,3.6f,-.95f,4.42f,.19f,1.9f,0x325168);
    box(-.48f,3.76f,-.18f,.24f,6.35f,.36f,0x405e73);
    box(-4.45f,6.88f,-.24f,8.85f,.15f,.38f,0x416477);
    box(-2.28f,8.44f,-.23f,4.56f,.12f,.32f,0x709ba4);
    for (int i=-4;i<=4;++i)
        box(i*.97f-.035f,6.84f,-.31f,.07f,.68f,.53f,i%2 ? 0x456677 : 0x81d4c8);
    box(-.53f,9.99f,-.23f,.34f,.16f,.46f,0xffbc8d);
    for (int side=-1;side<=1;side+=2) for (int i=0;i<7;++i) {
        float x=side*(28.f+i*9.f),z=-28.f+i*3.f;
        box(x,-1.43f,z,.79f,3.2f+(i%3)*1.5f,.79f,0x485c76);
        box(x-.32f,1.61f+(i%3)*1.5f,z-.30f,1.43f,.24f,1.39f,0x70919d);
    }
    world_count=count;
}
static void robot(const Unit *u,float phase) {
    unsigned body=u->team ? 0xeb9663 : 0x64c8c7, light=u->team ? 0xffd4a1 : 0xadfff6;
    if (u->flash>.02f) body=0xfafbff;
    static const unsigned plate=0x273a50;
    Pose p={{u->x,0,u->z},cosf(u->yaw),sinf(u->yaw)};
    float sway=.115f*sinf(phase*10.f+u->x*1.3f);
    pole_disc(v3(u->x,.019f,u->z),.38f,0x344553);
    part(p,-.24f,.87f,-.2f,.48f,.50f,.38f,body);
    part(p,-.17f,1.34f,-.17f,.34f,.24f,.33f,plate);
    part(p,-.137f,1.405f,-.184f,.274f,.071f,.034f,light);
    part(p,-.087f,1.02f,-.22f,.174f,.154f,.05f,light);
    for (int s=-1;s<=1;s+=2) {
        part(p,s*.125f-.07f,.08f,-.11f+s*sway,.14f,.86f,.21f,plate);
        part(p,s*.126f-.09f,.065f,-.19f+s*sway,.18f,.135f,.32f,body);
        part(p,s*.285f-.065f,.82f,-.24f,.13f,.41f,.37f,plate);
    }
}
static void build_live(const Arena *a,float seconds,V3 eye,V3 f,V3 right,int match) {
    count=0;
    if (!match) return;
    for (int i=1;i<UNIT_MAX;++i) if (i%TEAM_MAX<a->per_team && a->units[i].hp>0)
        robot(&a->units[i],seconds);
    for (int i=0;i<PULSE_MAX;++i) {
        const Pulse *p=&a->pulses[i];
        if (p->life<=0.f) continue;
        V3 start=p->origin; start.y-=.085f;
        beam(start,p->end,p->hit?.029f:.016f,p->team ? 0xffb269 : 0x9efff7);
        if (p->hit) box(p->end.x-.035f,p->end.y-.035f,p->end.z-.035f,.07f,.07f,.07f,0xffebb4);
    }
    if (a->units[0].hp>0 && !a->finished) {
        V3 up=cross(right,f);
        V3 h=plus(plus(plus(eye,f,.46f),right,.123f),up,-.18f);
        Pose tool={h,cosf(a->units[0].yaw),sinf(a->units[0].yaw)};
        part(tool,-.066f,-.04f,-.095f,.132f,.11f,.23f,0x344d61);
        part(tool,-.052f,.067f,-.086f,.104f,.031f,.165f,0x73e8d8);
        part(tool,-.045f,-.019f,-.129f,.09f,.064f,.057f,
            a->feedback>.10f ? 0xd8fff3 : 0x67a7b2);
    }
}

static SDL_GPUShader *shader(const char *entry,SDL_GPUShaderStage stage) {
    Uint8 source[4096];
    FILE *f=fopen("Shaders/relay.metal","rb");
    if (!f) { SDL_SetError("找不到 Shaders/relay.metal"); return NULL; }
    size_t n=fread(source,1,sizeof source,f);
    int failed=ferror(f); fclose(f);
    if (failed || n==0 || n>=sizeof source) { SDL_SetError("着色器不可读"); return NULL; }
    source[n]=0;
    SDL_GPUShaderCreateInfo info={0};
    info.code=source; info.code_size=n; info.entrypoint=entry;
    info.format=SDL_GPU_SHADERFORMAT_MSL; info.stage=stage;
    info.num_uniform_buffers=stage==SDL_GPU_SHADERSTAGE_VERTEX ? 1u : 0u;
    return SDL_CreateGPUShader(gpu,&info);
}
static int open_surface(int w,int h) {
    surface=SDL_CreateWindow("潮汐中继",w,h,SDL_WINDOW_RESIZABLE);
    if (!surface) return 0;
    if (SDL_ClaimWindowForGPUDevice(gpu,surface)) { surface_w=w;surface_h=h;return 1; }
    SDL_DestroyWindow(surface);surface=NULL;
    return 0;
}
static int upload(SDL_GPUCommandBuffer *cmd,SDL_GPUBuffer *dest,unsigned n,int cycle) {
    if (!n) return 1;
    Uint32 size=n*(Uint32)sizeof(Vertex);
    void *memory=SDL_MapGPUTransferBuffer(gpu,transfer,cycle!=0);
    if (!memory) return 0;
    memcpy(memory,vertices,size);
    SDL_UnmapGPUTransferBuffer(gpu,transfer);
    SDL_GPUCopyPass *pass=SDL_BeginGPUCopyPass(cmd);
    if (!pass) return 0;
    SDL_GPUTransferBufferLocation from={transfer,0};
    SDL_GPUBufferRegion to={dest,0,size};
    SDL_UploadToGPUBuffer(pass,&from,&to,cycle!=0);
    SDL_EndGPUCopyPass(pass);
    return 1;
}
static int publish_mesh(SDL_GPUBuffer *mesh,unsigned n,int cycle) {
    if (!n) return 1;
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(gpu);
    if (!cmd) return 0;
    if (!upload(cmd,mesh,n,cycle)) { SDL_CancelGPUCommandBuffer(cmd);return 0; }
    return SDL_SubmitGPUCommandBuffer(cmd);
}
void relay_video_close(void) {
    if (depth) SDL_ReleaseGPUTexture(gpu,depth);
    if (world_mesh) SDL_ReleaseGPUBuffer(gpu,world_mesh);
    if (live_mesh) SDL_ReleaseGPUBuffer(gpu,live_mesh);
    if (transfer) SDL_ReleaseGPUTransferBuffer(gpu,transfer);
    if (pipeline) SDL_ReleaseGPUGraphicsPipeline(gpu,pipeline);
    if (surface) { SDL_ReleaseWindowFromGPUDevice(gpu,surface);SDL_DestroyWindow(surface); }
    if (gpu) SDL_DestroyGPUDevice(gpu);
    if (video) SDL_QuitSubSystem(SDL_INIT_VIDEO);
    depth=NULL;world_mesh=NULL;live_mesh=NULL;transfer=NULL;pipeline=NULL;surface=NULL;gpu=NULL;video=0;
    depth_w=depth_h=0;
}
static int setup_pipeline(void) {
    SDL_GPUShader *v=shader("relayVertex",SDL_GPU_SHADERSTAGE_VERTEX);
    if (!v) return 0;
    SDL_GPUShader *f=shader("relayFragment",SDL_GPU_SHADERSTAGE_FRAGMENT);
    if (!f) { SDL_ReleaseGPUShader(gpu,v);return 0; }
    SDL_GPUVertexAttribute inputs[2]={{0,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,0},
        {1,0,SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM,12}};
    SDL_GPUVertexBufferDescription binding={0,(Uint32)sizeof(Vertex),SDL_GPU_VERTEXINPUTRATE_VERTEX,0};
    SDL_GPUColorTargetDescription color={.format=SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM};
    SDL_GPUGraphicsPipelineCreateInfo info={0};
    info.vertex_shader=v;info.fragment_shader=f;info.primitive_type=SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.vertex_input_state=(SDL_GPUVertexInputState){&binding,1,inputs,2};
    info.rasterizer_state.enable_depth_clip=true;
    info.depth_stencil_state.enable_depth_test=true;info.depth_stencil_state.enable_depth_write=true;
    info.depth_stencil_state.compare_op=SDL_GPU_COMPAREOP_LESS;
    info.target_info=(SDL_GPUGraphicsPipelineTargetInfo){&color,1,SDL_GPU_TEXTUREFORMAT_D32_FLOAT,true};
    pipeline=SDL_CreateGPUGraphicsPipeline(gpu,&info);
    SDL_ReleaseGPUShader(gpu,f);SDL_ReleaseGPUShader(gpu,v);
    return pipeline!=NULL;
}
int relay_video_open(int w,int h) {
    if (surface) return 1;
    const char *step="SDL_Init";
    if (!SDL_Init(SDL_INIT_VIDEO)) goto fail;
    video=1;
    step="CCDUI 嵌入"; if (!ccd_sdl_use_ccdui()) goto fail;
    step="Metal 设备"; if (!(gpu=SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL,false,NULL))) goto fail;
    step="画面窗口"; if (!open_surface(w,h)) goto fail;
    step="Metal 管线"; if (!setup_pipeline()) goto fail;
    stage_model();
    {
        step="GPU 缓冲区";
        SDL_GPUBufferCreateInfo wcfg={SDL_GPU_BUFFERUSAGE_VERTEX,world_count*(Uint32)sizeof(Vertex),0};
        SDL_GPUBufferCreateInfo dcfg={SDL_GPU_BUFFERUSAGE_VERTEX,(Uint32)sizeof(vertices),0};
        SDL_GPUTransferBufferCreateInfo tcfg={SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD,(Uint32)sizeof(vertices),0};
        world_mesh=SDL_CreateGPUBuffer(gpu,&wcfg);live_mesh=SDL_CreateGPUBuffer(gpu,&dcfg);
        transfer=SDL_CreateGPUTransferBuffer(gpu,&tcfg);
        if (!world_mesh || !live_mesh || !transfer) goto fail;
        step="初始场地提交";
        if (!publish_mesh(world_mesh,world_count,0)) goto fail;
    }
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
    if (SDL_SetWindowSize(surface,w,h)) { surface_w=w;surface_h=h;return 1; }
    SDL_ReleaseWindowFromGPUDevice(gpu,surface);
    SDL_DestroyWindow(surface);
    surface=NULL;
    return open_surface(w,h);
}
static int want_depth(unsigned w,unsigned h) {
    if (depth && w==depth_w && h==depth_h) return 1;
    SDL_GPUTextureCreateInfo info={.type=SDL_GPU_TEXTURETYPE_2D,.format=SDL_GPU_TEXTUREFORMAT_D32_FLOAT};
    info.usage=SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;info.width=w;info.height=h;
    info.layer_count_or_depth=1;info.num_levels=1;info.sample_count=SDL_GPU_SAMPLECOUNT_1;
    SDL_GPUTexture *next=SDL_CreateGPUTexture(gpu,&info);
    if (!next) return 0;
    if (depth) SDL_ReleaseGPUTexture(gpu,depth);
    depth=next;depth_w=w;depth_h=h;
    return 1;
}
static void view_projection(float *m,V3 eye,V3 f,V3 s,V3 u,float aspect) {
    float view[16]={s.x,u.x,-f.x,0,s.y,u.y,-f.y,0,s.z,u.z,-f.z,0,-dot(s,eye),-dot(u,eye),dot(f,eye),1};
    const float near=.045f,far=136.f;
    /* Preserve usable horizontal view in narrow editor panes. */
    const float y=fminf(1.46f,1.24f*aspect);
    float pr[16]={y/aspect,0,0,0,0,y,0,0,0,0,far/(near-far),-1,0,0,near*far/(near-far),0};
    for (int c=0;c<4;++c) for (int r=0;r<4;++r) {
        m[c*4+r]=0.f;
        for (int j=0;j<4;++j) m[c*4+r]+=pr[j*4+r]*view[c*4+j];
    }
}
int relay_video_frame(const Arena *a,float yaw,float pitch,int match) {
    if (!surface) return 0;
    V3 eye=v3(a->units[0].x,EYE_Y,a->units[0].z);
    if (!match) { eye=v3(13.f,6.4f,21.f);yaw=-.43f;pitch=-.25f; }
    if (match && a->units[0].hp<=0) eye.y=.77f;
    V3 f=pulse_direction(yaw,pitch),right=v3(cosf(yaw),0,sinf(yaw)),up=cross(right,f);
    build_live(a,(float)(SDL_GetTicks()%100000u)*.001f,eye,f,right,match);
    /* The CCD backend has a separate copy submission: swapchain acquisition
       rejects pending copies and cannot be followed by a copy pass. */
    if (!publish_mesh(live_mesh,count,1)) return 0;
    SDL_GPUCommandBuffer *cmd=SDL_AcquireGPUCommandBuffer(gpu);
    if (!cmd) return 0;
    SDL_GPUTexture *swap=NULL;
    Uint32 w=0,h=0;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmd,surface,&swap,&w,&h)) { SDL_CancelGPUCommandBuffer(cmd);return 0; }
    if (!swap || !w || !h) return SDL_SubmitGPUCommandBuffer(cmd);
    if (!want_depth(w,h)) {
        SDL_SubmitGPUCommandBuffer(cmd);return 0;
    }
    float matrix[16];
    view_projection(matrix,eye,f,right,up,(float)w/(float)h);
    SDL_GPUColorTargetInfo color={0};
    color.texture=swap;color.load_op=SDL_GPU_LOADOP_CLEAR;color.store_op=SDL_GPU_STOREOP_STORE;
    color.clear_color=(SDL_FColor){.275f,.403f,.521f,1.f};
    SDL_GPUDepthStencilTargetInfo z={0};
    z.texture=depth;z.clear_depth=1.f;z.load_op=SDL_GPU_LOADOP_CLEAR;z.store_op=SDL_GPU_STOREOP_DONT_CARE;
    z.stencil_load_op=SDL_GPU_LOADOP_DONT_CARE;z.stencil_store_op=SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass *pass=SDL_BeginGPURenderPass(cmd,&color,1,&z);
    if (!pass) { SDL_SubmitGPUCommandBuffer(cmd);return 0; }
    SDL_BindGPUGraphicsPipeline(pass,pipeline);
    SDL_PushGPUVertexUniformData(cmd,0,matrix,sizeof matrix);
    SDL_GPUBufferBinding b={world_mesh,0};
    SDL_BindGPUVertexBuffers(pass,0,&b,1);
    SDL_DrawGPUPrimitives(pass,world_count,1,0,0);
    if (count) {
        b.buffer=live_mesh;SDL_BindGPUVertexBuffers(pass,0,&b,1);
        SDL_DrawGPUPrimitives(pass,count,1,0,0);
    }
    SDL_EndGPURenderPass(pass);
    return SDL_SubmitGPUCommandBuffer(cmd);
}
