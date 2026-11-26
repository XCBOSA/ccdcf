#include "mesh.h"
#include <math.h>

typedef struct { V3 p; float c,s; int part; } Pose;
typedef struct { RelayVertex *v; unsigned n,cap; int failed; } Builder;
static V3 v3(float x,float y,float z) { return (V3){x,y,z}; }
static V3 add(V3 a,V3 b) { return v3(a.x+b.x,a.y+b.y,a.z+b.z); }
static V3 sub(V3 a,V3 b) { return v3(a.x-b.x,a.y-b.y,a.z-b.z); }
static V3 cross(V3 a,V3 b) { return v3(a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x); }
static V3 scale(V3 a,float s) { return v3(a.x*s,a.y*s,a.z*s); }
static V3 norm(V3 v) {
    float l=sqrtf(v.x*v.x+v.y*v.y+v.z*v.z);
    return l>.00001f ? scale(v,1.f/l) : v3(0,1,0);
}
static V3 axis(int i,float n) { return v3(i==0?n:0.f,i==1?n:0.f,i==2?n:0.f); }
static V3 rotated(Pose p,V3 v) { return v3(v.x*p.c+v.z*p.s,v.y,v.z*p.c-v.x*p.s); }
static Pose pose(float x,float y,float z,float yaw,int part) { return (Pose){{x,y,z},cosf(yaw),sinf(yaw),part}; }
static void emit(Builder *b,Pose p,V3 v,V3 n,unsigned color,int material) {
    if (b->n>=b->cap) { b->failed=1;return; }
    v=add(p.p,rotated(p,v));n=rotated(p,n);
    float sum=fabsf(n.x)+fabsf(n.y)+fabsf(n.z);
    float x=n.x/sum,z=n.z/sum;
    if (n.y<0.f) {
        float prev=x;
        x=(1.f-fabsf(z))*(prev>=0.f?1.f:-1.f);
        z=(1.f-fabsf(prev))*(z>=0.f?1.f:-1.f);
    }
    b->v[b->n++]=(RelayVertex){{v.x,v.y,v.z},
        {(unsigned char)(color>>16),(unsigned char)(color>>8),(unsigned char)color,(unsigned char)(material+16*p.part)},
        {x,z}};
}
static void quad(Builder *b,Pose p,V3 a,V3 c,V3 d,V3 e,V3 n,unsigned tint,int mat) {
    emit(b,p,a,n,tint,mat);emit(b,p,c,n,tint,mat);emit(b,p,d,n,tint,mat);
    emit(b,p,a,n,tint,mat);emit(b,p,d,n,tint,mat);emit(b,p,e,n,tint,mat);
}
static void corner_tri(Builder *b,Pose p,V3 a,V3 c,V3 d,V3 n,unsigned tint,int mat) {
    emit(b,p,a,n,tint,mat);emit(b,p,c,n,tint,mat);emit(b,p,d,n,tint,mat);
}

/* A true beveled cuboid: central faces, continuous edge strips and eight
   corners. Face normals are explicit, not inferred from screen derivatives. */
static void shell(Builder *b,Pose p,float w,float h,float z,float radius,unsigned tint,int mat) {
    float half[]={w*.5f,h*.5f,z*.5f};
    float r=fminf(radius,fminf(half[0],fminf(half[1],half[2]))*.98f);
    float in[]={half[0]-r,half[1]-r,half[2]-r};
    for (int i=0;i<3;++i) for (int sign=-1;sign<=1;sign+=2) {
        int j=(i+1)%3,k=(i+2)%3;
        V3 n=axis(i,(float)sign), o=scale(n,half[i]), u=axis(j,in[j]),v=axis(k,in[k]);
        quad(b,p,sub(sub(o,u),v),sub(add(o,u),v),add(add(o,u),v),add(sub(o,u),v),n,tint,mat);
    }
    if (r<.0001f) return;
    for (int i=0;i<3;++i) {
        int j=(i+1)%3,k=(i+2)%3;
        V3 run=axis(i,in[i]);
        for (int u=-1;u<=1;u+=2) for (int v=-1;v<=1;v+=2) {
            V3 a=add(axis(j,half[j]*u),axis(k,in[k]*v));
            V3 c=add(axis(j,in[j]*u),axis(k,half[k]*v));
            quad(b,p,sub(a,run),sub(c,run),add(c,run),add(a,run),norm(add(axis(j,(float)u),axis(k,(float)v))),tint,mat);
        }
    }
    for (int x=-1;x<=1;x+=2) for (int y=-1;y<=1;y+=2) for (int z1=-1;z1<=1;z1+=2)
        corner_tri(b,p,v3(x*half[0],y*in[1],z1*in[2]),v3(x*in[0],y*half[1],z1*in[2]),
            v3(x*in[0],y*in[1],z1*half[2]),norm(v3((float)x,(float)y,(float)z1)),tint,mat);
}
static V3 components(const float r[3]) { return v3(r[0],r[1],r[2]); }
/* Close-up props and body armor get curved fillets with shared normals
   instead of the cheaper single chamfer used for distant structures. */
static void smooth_shell(Builder *b,Pose p,float w,float h,float d,float radius,unsigned tint,int mat) {
    const float half[]={w*.5f,h*.5f,d*.5f};
    const float r=fminf(radius,.89f*fminf(half[0],fminf(half[1],half[2])));
    const float in[]={half[0]-r,half[1]-r,half[2]-r};
    const int order[]={0,1,2,0,2,3};
    for (int ia=0;ia<3;++ia) {
        int ja=(ia+1)%3,ka=(ia+2)%3;
        const float u[]={-half[ja],-in[ja],in[ja],half[ja]};
        const float v[]={-half[ka],-in[ka],in[ka],half[ka]};
        for (int s=-1;s<=1;s+=2) for (int j=0;j<3;++j) for (int k=0;k<3;++k) {
            V3 pts[4],n[4];
            for (int corner=0;corner<4;++corner) {
                float sample[3],base[3];
                sample[ia]=s*half[ia];
                sample[ja]=u[j+(corner==1 || corner==2)];
                sample[ka]=v[k+(corner>=2)];
                for (int z=0;z<3;++z) base[z]=relay_clamp(-in[z],sample[z],in[z]);
                n[corner]=norm(sub(components(sample),components(base)));
                pts[corner]=add(components(base),scale(n[corner],r));
            }
            for (int i=0;i<6;++i) emit(b,p,pts[order[i]],n[order[i]],tint,mat);
        }
    }
}
static void cube(Builder *b,float x,float y,float z,float w,float h,float d,float r,unsigned col,int mat) {
    shell(b,pose(x,y,z,0,STATIC_PART),w,h,d,r,col,mat);
}
static void surface(Builder *b,float x,float y,float z,float w,float d,unsigned col,int mat) {
    quad(b,pose(x,y,z,0,STATIC_PART),v3(-w*.5f,0,-d*.5f),v3(w*.5f,0,-d*.5f),
         v3(w*.5f,0,d*.5f),v3(-w*.5f,0,d*.5f),v3(0,1,0),col,mat);
}
static void tube(Builder *b,Pose p,V3 v,V3 w,float r0,float r1,unsigned col,int mat,int sides) {
    V3 up=norm(sub(w,v));
    V3 east=norm(cross(up,fabsf(up.y)>.9f?v3(1,0,0):v3(0,1,0)));
    V3 north=cross(up,east);
    for (int i=0;i<sides;++i) {
        float a=2.f*PI_F*(float)i/(float)sides;
        float c=2.f*PI_F*(float)(i+1)/(float)sides;
        V3 n=add(scale(east,cosf(a)),scale(north,sinf(a)));
        V3 m=add(scale(east,cosf(c)),scale(north,sinf(c)));
        V3 p0=add(v,scale(n,r0)),p1=add(v,scale(m,r0)),q0=add(w,scale(n,r1)),q1=add(w,scale(m,r1));
        emit(b,p,p0,n,col,mat);emit(b,p,p1,m,col,mat);emit(b,p,q1,m,col,mat);
        emit(b,p,p0,n,col,mat);emit(b,p,q1,m,col,mat);emit(b,p,q0,n,col,mat);
        corner_tri(b,p,v,p0,p1,scale(up,-1),col,mat);
        corner_tri(b,p,w,q0,q1,up,col,mat);
    }
}
static void capsule(Builder *b,Pose p,float rx,float ry,float rz,unsigned col,int mat,int segments) {
    const int bands=8;
    for (int i=0;i<bands;++i) for (int j=0;j<segments;++j) {
        V3 n[4],v[4];
        const int dy[]={0,0,1,1},dx[]={0,1,1,0};
        for (int k=0;k<4;++k) {
            float lat=PI_F*((float)(i+dy[k])/bands-.5f);
            float lng=2.f*PI_F*(float)(j+dx[k])/(float)segments;
            V3 d=v3(cosf(lat)*cosf(lng),sinf(lat),cosf(lat)*sinf(lng));
            v[k]=v3(d.x*rx,d.y*ry,d.z*rz);
            n[k]=norm(v3(d.x/rx,d.y/ry,d.z/rz));
        }
        const int triangles[]={0,1,2,0,2,3};
        for (int k=0;k<6;++k) emit(b,p,v[triangles[k]],n[triangles[k]],col,mat);
    }
}
static void strut(Builder *b,V3 from,V3 to,float r,unsigned tint) {
    tube(b,pose(0,0,0,0,STATIC_PART),from,to,r,r,tint,M_STEEL,8);
}
static void markers(Builder *b,float x,float z,float w,int side,unsigned tint) {
    float origin=(float)side*17.9f;
    surface(b,x-w*.5f,.007f,origin,.048f,1.9f,tint,M_STRIPE);
    surface(b,x+w*.5f,.007f,origin,.048f,1.9f,tint,M_STRIPE);
    surface(b,x,.007f,z,w,.055f,tint,M_STRIPE);
}
static void cover(Builder *b,Cover c) {
    static const unsigned coatings[]={0x687e80,0x697b7c,0x99623c,0x526674};
    const unsigned col=coatings[c.finish];
    float w=c.x1-c.x0,d=c.z1-c.z0,cx=(c.x0+c.x1)*.5f,cz=(c.z0+c.z1)*.5f;
    cube(b,cx,c.h*.5f,cz,w-.034f,c.h-.016f,d-.034f,.072f,col,M_PAINT);
    cube(b,cx,.14f,cz,w,.25f,d,.04f,0x394850,M_STEEL);
    cube(b,cx,c.h-.076f,cz,w,.12f,d,.032f,0x5c6668,M_STEEL);
    for (int sign=-1;sign<=1;sign+=2) {
        float z=cz+sign*d*.5f;
        for (int edge=-1;edge<=1;edge+=2)
            cube(b,cx+edge*(w*.5f-.083f),c.h*.50f,z-.014f*sign,.137f,c.h-.28f,.06f,.018f,0x515e63,M_STEEL);
        float width=c.finish==0 ? w*.60f : fminf(1.04f,w*.64f);
        /* Original hazard and service markings; geometry has real depth. */
        cube(b,cx,c.h*.62f,z+sign*.015f,width,.47f,.053f,.025f,0x333e44,M_RUBBER);
        cube(b,cx,c.h*.64f,z+sign*.046f,width*.72f,.039f,.018f,.005f,
             c.finish==2 ? 0xf5ba71 : 0x9de8dc,M_LAMP);
        for (int k=0;k<3;++k)
            cube(b,cx+width*(.12f-.14f*k),c.h*.55f,z+sign*.05f,.04f,.039f,.017f,.004f,0xacb2a6,M_PAINT);
        if (c.finish==0) for (int i=0;i<8;++i)
            cube(b,cx-w*.37f+i*w*.105f,c.h*.26f,z+sign*.021f,.14f,.50f,.038f,.012f,0x434e53,M_STEEL);
    }
    for (int sign=-1;sign<=1;sign+=2) {
        float x=cx+sign*w*.5f;
        for (float z=c.z0+.28f;z<c.z1-.2f;z+=.53f)
            /* Narrow stamped ribs are far below a bevel's visual radius.
               Keep real relief without spending bevel triangles on each rib. */
            cube(b,x-sign*.012f,c.h*.51f,z,.045f,c.h*.74f,.058f,0.f,col,M_PAINT);
        if (c.finish==0) cube(b,x,c.h*.64f,cz,.075f,1.23f,d*.76f,.025f,0x465a62,M_STEEL);
    }
    if (c.finish==0) {
        for (int k=0;k<3;++k) {
            float yy=c.h*.77f+.095f*k;
            strut(b,v3(c.x0+.20f,yy,c.z1+.025f),v3(c.x0+1.53f,yy,c.z1+.025f),.034f,0x77818a);
        }
        for (int side=-1;side<=1;side+=2) {
            float y=c.h*.42f,z=cz+side*d*.29f,x=c.x1+.013f;
            cube(b,x,y,z,.084f,.80f,.61f,.027f,0x3c484e,M_STEEL);
            for (int k=0;k<5;++k)
                cube(b,x+.045f,y-.26f+k*.113f,z,.014f,.043f,.50f,0.f,0x8f9d9e,M_PAINT);
            /* Original "07" stencilled on the relay housing. */
            static const float seg[7][4]={{0,.23f,.24f,.034f},{.12f,.115f,.033f,.23f},
                {.12f,-.115f,.033f,.23f},{0,-.23f,.24f,.034f},{-.12f,-.115f,.033f,.23f},
                {-.12f,.115f,.033f,.23f},{0,0,.24f,.034f}};
            for (int digit=0;digit<2;++digit) {
                unsigned bits=digit ? 7u:63u;
                for (int s=0;s<7;++s) if (bits&(1u<<s))
                    cube(b,cx+c.finish*.1f+side*((digit?1.11f:.78f)+seg[s][0]),
                         c.h*.40f+seg[s][1],cz+side*(d*.5f+.006f),
                         seg[s][2],seg[s][3],.011f,0.f,0xb7b19a,M_PAINT);
            }
        }
    }
}
static void landscape(Builder *b) {
    Pose p=pose(0,0,0,0,STATIC_PART);
    corner_tri(b,p,v3(-1,-1,0),v3(3,-1,0),v3(-1,3,0),v3(0,1,0),0xffffff,M_SKY);
    surface(b,0,-1.7f,0,490,490,0x2a5262,M_SEA);
    cube(b,0,-.68f,0,30.56f,1.31f,42.56f,.12f,0x43565b,M_STEEL);
    surface(b,0,0,0,30.0f,42.0f,0x859098,M_DECK);
    surface(b,0,.003f,0,.066f,42.f,0xe3bd70,M_STRIPE);
    for (int dir=-1;dir<=1;dir+=2) {
        float x=dir*14.45f,z=dir*20.43f;
        surface(b,x,.004f,0,.092f,41.4f,0xf0be5f,M_STRIPE);
        cube(b,x+dir*.6f,.37f,0,.24f,.74f,42.30f,.046f,0x505a5a,M_PAINT);
        cube(b,0,.37f,z+dir*.71f,30.1f,.74f,.23f,.046f,0x596163,M_PAINT);
        strut(b,v3(x+dir*.60f,.94f,-20.8f),v3(x+dir*.60f,.94f,20.8f),.044f,0xb1a99b);
        strut(b,v3(-14.9f,.94f,z+dir*.71f),v3(14.9f,.94f,z+dir*.71f),.044f,0xb1a99b);
        for (int i=-6;i<=6;++i) {
            cube(b,x+dir*.6f,.81f,i*3.09f,.14f,.32f,.13f,.021f,0x6a6e6b,M_STEEL);
            if (i%2==0) cube(b,x+dir*.51f,.785f,i*3.09f,.15f,.04f,.16f,.008f,0xfae5b3,M_LAMP);
        }
        for (int pad=-2;pad<=2;++pad) markers(b,4.f*pad,dir*18.84f,1.49f,dir,dir>0?0x61bcbf:0xe9a66f);
        for (int j=-1;j<=1;j+=2) {
            float tx=j*10.8f;
            cube(b,tx,.30f,z,.79f,.56f,.79f,.055f,0x6f6b5f,M_PAINT);
            strut(b,v3(tx,0,z),v3(tx,5.3f,z),.13f,0x6c7477);
            strut(b,v3(tx,3.9f,z),v3(tx-j*.99f,5.2f,z),.05f,0x717879);
            cube(b,tx-j*1.13f,5.18f,z,.64f,.13f,.34f,.032f,0x464f52,M_STEEL);
            cube(b,tx-j*1.13f,5.098f,z,.52f,.036f,.26f,.013f,0xffe0a9,M_LAMP);
        }
    }
    for (unsigned i=0;i<relay_cover_count;++i) cover(b,relay_cover[i]);
    strut(b,v3(-.45f,3.62f,.22f),v3(-.45f,11.0f,.22f),.21f,0x677879);
    for (int i=-1;i<=1;i+=2) {
        strut(b,v3(-.45f+i*2.1f,3.69f,.22f),v3(-.45f,7.7f,.22f),.082f,0x6e7e81);
        strut(b,v3(-.45f+i*2.4f,7.62f,.22f),v3(-.45f+i*2.4f,8.43f,.22f),.043f,0xb3c3c0);
    }
    strut(b,v3(-3.68f,7.64f,.22f),v3(2.77f,7.64f,.22f),.096f,0x697781);
    strut(b,v3(-.45f,6.13f,-1.63f),v3(-.45f,7.41f,-1.63f),.087f,0x51676f);
    capsule(b,pose(-.45f,7.9f,-1.57f,.16f,STATIC_PART),1.05f,1.03f,.23f,0xc5c4ac,M_STEEL,24);
    cube(b,-.45f,10.96f,.22f,.23f,.17f,.24f,.039f,0xf49d65,M_LAMP);
    /* Ocean-side service cranes, piers and a low offshore silhouette. */
    for (int i=0;i<7;++i) {
        float x=26.f+i*6.1f,z=-35.f+i*7.6f;
        strut(b,v3(x,-1.9f,z),v3(x,2.5f+i%3,z),.29f,0x606b75);
        cube(b,x,2.4f+i%3,z,.97f,.19f,.97f,.041f,0x849197,M_STEEL);
    }
    for (int i=0;i<3;++i) {
        float x=-30.f-i*14.f,z=-25.f+i*5.f;
        cube(b,x,-.96f,z,9.4f,1.35f,5.5f,.42f,0x465765,M_STEEL);
        strut(b,v3(x,-.33f,z),v3(x,7.4f,z),.19f,0x646a72);
        strut(b,v3(x,7.38f,z),v3(x+5.6f,6.2f,z+2.4f),.135f,0x9e7b59);
        strut(b,v3(x+5.6f,6.2f,z+2.4f),v3(x+5.6f,3.08f,z+2.4f),.026f,0x394a55);
    }
}
static void robot(Builder *b) {
    const unsigned steel=0x788890, armor=0x909b9d, joint=0x34414b, glass=0xb8f4fa;
    surface(b,0,.020f,0,1.49f,1.42f,0xffffff,M_SHADOW);
    smooth_shell(b,pose(0,1.04f,.037f,0,CORE),.47f,.47f,.35f,.102f,armor,M_PAINT);
    smooth_shell(b,pose(0,1.24f,-.064f,0,CORE),.54f,.23f,.37f,.070f,armor,M_PAINT);
    shell(b,pose(0,.81f,.032f,0,CORE),.4f,.21f,.25f,.064f,joint,M_RUBBER);
    smooth_shell(b,pose(0,1.07f,.214f,0,CORE),.32f,.38f,.145f,.057f,steel,M_STEEL);
    shell(b,pose(0,1.085f,-.177f,0,CORE),.28f,.138f,.075f,.024f,joint,M_RUBBER);
    shell(b,pose(0,1.088f,-.228f,0,CORE),.154f,.027f,.014f,.006f,glass,M_LAMP);
    capsule(b,pose(0,1.481f,.008f,0,HEAD),.174f,.176f,.177f,armor,M_PAINT,24);
    smooth_shell(b,pose(0,1.46f,-.125f,0,HEAD),.306f,.133f,.145f,.046f,0x253640,M_STEEL);
    shell(b,pose(0,1.473f,-.197f,0,HEAD),.241f,.029f,.018f,.008f,glass,M_LAMP);
    for (int s=-1;s<=1;s+=2) {
        const int arm=s<0 ? ARM_L:ARM_R, leg=s<0 ? LEG_L:LEG_R;
        smooth_shell(b,pose(.286f*s,1.25f,.005f,0,arm),.211f,.173f,.252f,.062f,armor,M_PAINT);
        tube(b,pose(0,0,0,0,arm),v3(.303f*s,1.18f,.045f),v3(.33f*s,.98f,.021f),.069f,.056f,steel,M_STEEL,12);
        shell(b,pose(.345f*s,.929f,-.062f,0,arm),.134f,.142f,.22f,.038f,joint,M_RUBBER);
        shell(b,pose(.342f*s,.912f,-.183f,0,arm),.127f,.124f,.14f,.03f,armor,M_PAINT);
        smooth_shell(b,pose(.133f*s,.685f,.014f,0,leg),.191f,.331f,.209f,.070f,armor,M_PAINT);
        tube(b,pose(0,0,0,0,leg),v3(.135f*s,.55f,.015f),v3(.135f*s,.14f,.02f),.065f,.058f,steel,M_STEEL,12);
        shell(b,pose(.134f*s,.28f,-.026f,0,leg),.136f,.21f,.075f,.026f,armor,M_PAINT);
        shell(b,pose(.129f*s,.485f,-.075f,0,leg),.17f,.167f,.114f,.05f,joint,M_RUBBER);
        shell(b,pose(.134f*s,.099f,-.045f,0,leg),.208f,.142f,.328f,.047f,joint,M_RUBBER);
    }
}
static void equipment(Builder *b) {
    smooth_shell(b,pose(.009f,-.027f,-.052f,0,TOOL),.181f,.144f,.345f,.041f,0x586c79,M_PAINT);
    smooth_shell(b,pose(.009f,.039f,-.058f,0,TOOL),.162f,.043f,.267f,.019f,0x8c9fa5,M_STEEL);
    shell(b,pose(.009f,-.085f,.047f,0,TOOL),.114f,.15f,.123f,.029f,0x232e33,M_RUBBER);
    shell(b,pose(.009f,.065f,-.045f,0,TOOL),.095f,.014f,.121f,.005f,0x243647,M_RUBBER);
    for (int k=0;k<4;++k)
        shell(b,pose(-.018f+k*.018f,.074f,-.045f,0,TOOL),.012f,.006f,.071f,.002f,0x56e3cd,M_LAMP);
    Pose p=pose(0,0,0,0,TOOL);
    tube(b,p,v3(.009f,.006f,-.17f),v3(.009f,.006f,-.287f),.068f,.052f,0x354750,M_STEEL,16);
    tube(b,p,v3(.009f,.006f,-.283f),v3(.009f,.006f,-.290f),.043f,.043f,0x83e6dc,M_LAMP,12);
    for (int sign=-1;sign<=1;sign+=2) {
        shell(b,pose(.103f*sign,-.013f,-.058f,0,TOOL),.016f,.076f,.177f,.007f,0x293c45,M_RUBBER);
        shell(b,pose(.112f*sign,.008f,-.058f,0,TOOL),.009f,.014f,.127f,.003f,0x6de7d3,M_LAMP);
        for (int x=0;x<5;++x)
            shell(b,pose(.114f*sign,-.016f,-.119f+.025f*x,0,TOOL),.009f,.039f,.009f,.003f,0x768487,M_STEEL);
    }
    /* Fingerless-looking rigid chassis glove and the arm disappear below
       the viewport, grounding the first-person prop instead of floating. */
    smooth_shell(b,pose(.039f,-.136f,.065f,.19f,TOOL),.153f,.129f,.199f,.038f,0x394751,M_RUBBER);
    tube(b,p,v3(.12f,-.24f,.38f),v3(.039f,-.128f,.137f),.104f,.077f,0x3b4d56,M_RUBBER,14);
    shell(b,pose(.054f,-.112f,.179f,.21f,TOOL),.151f,.039f,.073f,.014f,0x747b80,M_PAINT);
}
RelayMeshes relay_make_meshes(RelayVertex *storage,unsigned capacity) {
    Builder b={storage,0,capacity,0};
    RelayMeshes m={0};
    landscape(&b);m.environment.count=b.n;
    m.robot.first=b.n;robot(&b);m.robot.count=b.n-m.robot.first;
    m.tool.first=b.n;equipment(&b);m.tool.count=b.n-m.tool.first;
    m.effect.first=b.n;
    Pose p=pose(0,0,0,0,EFFECT);V3 n=v3(0,1,0);
    quad(&b,p,v3(-1,0,0),v3(-1,0,1),v3(1,0,1),v3(1,0,0),n,0xffffff,M_FX);
    quad(&b,p,v3(0,-1,0),v3(0,-1,1),v3(0,1,1),v3(0,1,0),n,0xffffff,M_FX);
    m.effect.count=b.n-m.effect.first;
    if (b.failed) return (RelayMeshes){0};
    return m;
}
