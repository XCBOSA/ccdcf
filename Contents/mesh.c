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
typedef struct { float y,rx,rz,z; } Section;
/* Loft cross sections rather than stacking spheres and beveled cuboids. A
   partial angular range is used for the formed visor and overlapping plates. */
static void contour(Builder *b,Pose p,const Section *s,unsigned count,float from,float to,
                    int sides,unsigned tint,int mat) {
    const unsigned order[]={0,1,2,0,2,3};
    for (unsigned i=0;i+1<count;++i) for (int j=0;j<sides;++j) {
        V3 points[4],normals[4];
        for (unsigned k=0;k<4;++k) {
            const unsigned r=i+(k>=2);
            const Section self=s[r],lo=s[r>0?r-1:r],hi=s[r+1<count?r+1:r];
            const float a=from+(to-from)*(j+(k==1 || k==2))/sides;
            float x=sinf(a),z=-cosf(a),dy=hi.y-lo.y;
            points[k]=v3(x*self.rx,self.y,self.z+z*self.rz);
            const V3 tangent=v3(cosf(a)*self.rx,0,sinf(a)*self.rz);
            const V3 slope=v3(x*(hi.rx-lo.rx),dy,(hi.z-lo.z)+z*(hi.rz-lo.rz));
            normals[k]=norm(cross(slope,tangent));
        }
        for (unsigned j=0;j<6;++j) emit(b,p,points[order[j]],normals[order[j]],tint,mat);
    }
}
#define PROFILE(b,p,s,from,to,sides,tint,mat) \
    contour(b,p,s,sizeof(s)/sizeof((s)[0]),from,to,sides,tint,mat)
static void strut(Builder *b,V3 from,V3 to,float r,unsigned tint) {
    tube(b,pose(0,0,0,0,STATIC_PART),from,to,r,r,tint,M_STEEL,8);
}
static void wall_line(Builder *b,float x,float y,float z,float dx,float dy,float thick,int face,unsigned col,int mat) {
    const float d=sqrtf(dx*dx+dy*dy);
    if (d<.001f) return;
    const V3 n=v3(0,0,(float)face);
    const V3 ortho=v3(-dy*thick/(2*d),dx*thick/(2*d),0);
    const V3 station=v3(x,y,z),finish=v3(x+dx,y+dy,z);
    quad(b,pose(0,0,0,0,STATIC_PART),add(station,ortho),sub(station,ortho),
        sub(finish,ortho),add(finish,ortho),n,col,mat);
}
static void numbers(Builder *b,float x,float y,float z,float size,int face,int a,int c,unsigned color) {
    static const float seg[][4]={
        {0,.72f,.42f,.72f},{.42f,.72f,.42f,.36f},{.42f,.36f,.42f,0},
        {0,0,.42f,0},{0,0,0,.36f},{0,.36f,0,.72f},{0,.36f,.42f,.36f}
    };
    static const unsigned digit[]={63,6,91,79,102,109,125,7,127,111};
    const float sign=(float)face;
    const int d[]={a,c};
    for (int j=0;j<2;++j) for (int k=0;k<7;++k) if (digit[d[j]%10]&(1u<<k)) {
        float start=seg[k][0]+.60f*j,end=seg[k][2]+.60f*j;
        wall_line(b,x+sign*start*size,y+seg[k][1]*size,z,
            sign*(end-start)*size,(seg[k][3]-seg[k][1])*size,.055f*size,face,color,M_PAINT);
    }
}
static void cargo(Builder *b,Cover c,int serial) {
    float w=c.x1-c.x0,d=c.z1-c.z0,h=c.h,x=(c.x0+c.x1)*.5f,z=(c.z0+c.z1)*.5f;
    static const unsigned palettes[]={0x304851,0x365c66,0xa94b2e,0x9d792e};
    unsigned coat=palettes[c.finish];
    if (c.finish==1 && serial%2==0) coat=0x3e6768;
    if (c.finish==3 && h>2.f) coat=0x6b6158;
    cube(b,x,.512f*h,z,w-.09f,.962f*h,d-.10f,.046f,coat,M_PAINT);
    for (int side=-1;side<=1;side+=2) {
        const float ex=x+side*(w*.5f-.049f),ez=z+side*(d*.5f-.045f);
        cube(b,ex,h-.069f,z,.104f,.128f,d,.019f,0x26343a,M_STEEL);
        cube(b,ex,.082f,z,.118f,.164f,d,.021f,0x293235,M_STEEL);
        cube(b,x,h-.073f,ez,w,.145f,.098f,.012f,0x344045,M_STEEL);
        cube(b,x,.084f,ez,w,.167f,.108f,.012f,0x2c3437,M_STEEL);
        for (int end=-1;end<=1;end+=2) {
            float q=z+end*(d*.5f-.075f);
            cube(b,ex,h*.5f,q,.157f,h,.157f,.019f,coat,M_PAINT);
            for (int top=0;top<2;++top) {
                float y=top?h-.112f:.117f;
                cube(b,ex,y,q,.181f,.154f,.184f,.019f,0x50575b,M_STEEL);
                cube(b,ex+side*.092f,y,q,.010f,.061f,.089f,.005f,0x1d262c,M_RUBBER);
            }
        }
        for (float reach=c.z0+.23f;reach<c.z1-.20f;reach+=.268f) {
            float xi=x+side*(w*.5f-.041f);
            const V3 n=v3((float)side,0,0);
            Pose origin=pose(0,0,0,0,STATIC_PART);
            V3 a=v3(xi,.21f,reach),v=v3(xi+side*.038f,.21f,reach+.042f);
            V3 e=v3(xi+side*.038f,h-.17f,reach+.042f),f=v3(xi,h-.17f,reach);
            quad(b,origin,a,v,e,f,norm(v3((float)side,0,-.89f)),coat,M_PAINT);
            V3 r=v3(xi+side*.038f,.21f,reach+.112f),s=v3(xi+side*.038f,h-.17f,reach+.112f);
            quad(b,origin,v,r,s,e,n,coat,M_PAINT);
            quad(b,origin,r,v3(xi,.21f,reach+.16f),v3(xi,h-.17f,reach+.16f),s,
                norm(v3((float)side,0,.89f)),coat,M_PAINT);
        }
        /* Each end face is a pair of doors with hinge straps, locking rods,
           weather seals, service numbers and a raised inspection plate. */
        cube(b,x,h*.50f,ez+side*.049f,.044f,h-.29f,.018f,.003f,0x242b2c,M_RUBBER);
        for (int j=-1;j<=1;j+=2) {
            const float door=x+j*(w*.205f);
            strut(b,v3(door,.17f,ez+side*.072f),v3(door,h-.16f,ez+side*.072f),.019f,0x687275);
            for (int row=0;row<3;++row) {
                const float py=.24f+row*(h-.46f)*.50f;
                cube(b,x+j*(w*.5f-.20f),py,ez+side*.058f,.223f,.086f,.071f,.010f,0x5d6767,M_STEEL);
            }
            cube(b,door,h*.398f,ez+side*.103f,.27f,.032f,.041f,.009f,0x727e81,M_STEEL);
        }
        float placard=x-side*w*.34f;
        cube(b,placard,h*.38f,ez+side*.056f,.27f,.178f,.017f,.006f,0xb8aaa0,M_PAINT);
        for (int j=0;j<3;++j) {
            wall_line(b,placard-.087f,h*.38f+.046f-j*.041f,ez+side*.068f,.18f,0,.011f,side,0x343e45,M_PAINT);
        }
        numbers(b,x+side*w*.24f,h*.64f,ez+side*.011f,fminf(.47f,h*.23f),side,
            (serial/10)%10,serial%10,0xd1c6a8);
    }
}
static void plant(Builder *b,Cover c) {
    const float w=c.x1-c.x0,d=c.z1-c.z0,x=(c.x0+c.x1)*.5f,z=(c.z0+c.z1)*.5f,h=c.h;
    cube(b,x,.47f*h,z,w-.12f,.925f*h,d-.10f,.059f,0x626e70,M_PAINT);
    cube(b,x,.15f,z,w,.28f,d,.056f,0x344247,M_STEEL);
    cube(b,x,h-.12f,z,w,.24f,d,.053f,0x233f48,M_PAINT);
    for (int side=-1;side<=1;side+=2) {
        float ex=x+side*(w*.5f-.1f),ez=z+side*(d*.5f-.013f);
        for (int j=0;j<3;++j)
            cube(b,ex,.5f*h,z+(j-1)*d*.403f,.17f,h-.12f,.202f,.019f,0x3b5056,M_STEEL);
        for (float zoff=c.z0+.37f;zoff<c.z1-.58f;zoff+=.43f)
            cube(b,ex+side*.076f,1.52f,zoff,.053f,1.78f,.059f,0.f,0x637d81,M_PAINT);
        cube(b,x-.72f*side,1.300f,ez,.97f,2.28f,.084f,.029f,0x31434a,M_STEEL);
        cube(b,x-.72f*side,1.300f,ez+side*.044f,.78f,2.10f,.06f,.024f,0x87928c,M_PAINT);
        cube(b,x-.72f*side,1.93f,ez+side*.077f,.58f,.28f,.032f,.011f,0x28454e,M_STEEL);
        cube(b,x-.72f*side,1.94f,ez+side*.095f,.47f,.182f,.01f,.004f,0x496c72,M_LAMP);
        cube(b,x-.72f*side-.20f*side,1.11f,ez+side*.109f,.12f,.035f,.08f,.008f,0x89978e,M_STEEL);
        const float air=x+1.22f*side;
        cube(b,air,1.72f,ez+side*.049f,1.22f,1.34f,.126f,.028f,0x28373d,M_STEEL);
        for (int k=0;k<10;++k) {
            Pose louvers=pose(air,1.13f+k*.129f,ez+side*.119f,0,STATIC_PART);
            shell(b,louvers,1.12f,.035f,.116f,.006f,0x666f72,M_STEEL);
        }
        cube(b,x,2.84f,ez+side*.104f,w-.28f,.11f,.33f,.026f,0x1c3038,M_STEEL);
        cube(b,x,2.786f,ez+side*.229f,w-.40f,.023f,.055f,.008f,0xfcd198,M_LAMP);
        numbers(b,x+side*.92f,.50f,ez+side*.016f,.73f,side,0,7,0xe2cea5);
    }
    for (int i=0;i<3;++i) {
        float lane=c.z0+.8f+i*2.3f;
        cube(b,x,h+.04f,lane,w-.45f,.105f,1.14f,.025f,0x4d6265,M_STEEL);
        for (int k=0;k<7;++k) cube(b,x-1.42f+k*.46f,h+.107f,lane,.11f,.033f,.93f,.005f,0x76948f,M_STEEL);
    }
}
static void tower(Builder *b,float x,float z) {
    const float mid=8.9f,base=3.63f;
    for (int a=-1;a<=1;a+=2) for (int c=-1;c<=1;c+=2) {
        V3 low=v3(x+a*1.17f,base,z+c*1.37f),high=v3(x+a*.42f,mid,z+c*.50f);
        strut(b,low,high,.078f,0x646e70);
        for (int k=0;k<4;++k) {
            float t=(float)k*.25f,t2=t+.25f;
            V3 here=add(low,scale(sub(high,low),t)),there=add(low,scale(sub(high,low),t2));
            V3 across=v3(2*x-there.x,there.y,there.z);
            V3 other=v3(there.x,there.y,2*z-there.z);
            strut(b,here,across,.036f,0x778487);strut(b,here,other,.036f,0x778487);
        }
    }
    cube(b,x,mid,z,1.30f,.16f,1.42f,.019f,0x4c6166,M_STEEL);
    strut(b,v3(x,mid,z),v3(x,12.38f,z),.121f,0x687778);
    cube(b,x,12.30f,z,.31f,.16f,.30f,.037f,0xc65f3a,M_PAINT);
    cube(b,x,12.41f,z,.21f,.08f,.20f,.032f,0xff6337,M_LAMP);
    /* Curved parabolic reflector with structural ribs and a forward feed. */
    const Pose deck=pose(x-.12f,8.6f,z+1.18f,-.29f,STATIC_PART);
    const int steps=32,bands=6;
    for (int j=0;j<bands;++j) for (int i=0;i<steps;++i) {
        V3 pts[4],ns[4];const int r[]={0,0,1,1},angle[]={0,1,1,0},order[]={0,1,2,0,2,3};
        for (int k=0;k<4;++k) {
            float t=(float)(j+r[k])/(float)bands;
            float a=2.f*PI_F*(float)(i+angle[k])/(float)steps;
            pts[k]=v3(t*cosf(a)*1.26f,t*sinf(a)*1.26f,.47f*t*t);
            ns[k]=norm(v3(-cosf(a)*t*.56f,-sinf(a)*t*.56f,1.f));
        }
        for (int k=0;k<6;++k) emit(b,deck,pts[order[k]],ns[order[k]],0xa2a7a2,M_PAINT);
    }
    tube(b,deck,v3(0,0,0),v3(0,0,1.32f),.061f,.032f,0x607076,M_STEEL,12);
    tube(b,deck,v3(0,0,1.27f),v3(0,0,1.49f),.15f,.12f,0x7e8a8c,M_STEEL,16);
}
static unsigned landscape(Builder *b) {
    Pose p=pose(0,0,0,0,STATIC_PART);
    corner_tri(b,p,v3(-1,-1,0),v3(3,-1,0),v3(-1,3,0),v3(0,1,0),0xffffff,M_SKY);
    surface(b,0,-1.7f,0,490,490,0x2a5262,M_SEA);
    const unsigned first=b->n;
    cube(b,0,-.68f,0,30.56f,1.31f,42.56f,.12f,0x39464a,M_STEEL);
    surface(b,0,0,0,30.0f,42.0f,0xb1ada0,M_DECK);
    for (int seam=-5;seam<=5;++seam) {
        surface(b,0,.004f,seam*3.63f,29.94f,.031f,0x616869,M_STRIPE);
        surface(b,0,.005f,seam*3.63f+.017f,29.94f,.012f,0x8d9090,M_STRIPE);
    }
    for (int lane=-3;lane<=3;++lane)
        surface(b,lane*4.13f,.007f,0,.027f,41.98f,0x555d5c,M_STRIPE);
    for (int i=-6;i<=6;++i) {
        surface(b,-.07f,.009f,i*2.96f,.062f,1.67f,0xdec16a,M_STRIPE);
        surface(b,.07f,.009f,i*2.96f,.062f,1.67f,0xdec16a,M_STRIPE);
    }
    for (int dir=-1;dir<=1;dir+=2) {
        float x=dir*14.45f,z=dir*20.43f;
        surface(b,x,.008f,0,.104f,41.4f,0xf4b647,M_STRIPE);
        cube(b,x+dir*.6f,.31f,0,.24f,.62f,42.30f,.041f,0x4e6267,M_PAINT);
        cube(b,0,.31f,z+dir*.71f,30.1f,.62f,.23f,.047f,0x4e6267,M_PAINT);
        for (int n=0;n<2;++n) {
            const float yy=.77f+.29f*n;
            strut(b,v3(x+dir*.60f,yy,-20.8f),v3(x+dir*.60f,yy,20.8f),.033f,0x93a4a4);
            strut(b,v3(-14.9f,yy,z+dir*.71f),v3(14.9f,yy,z+dir*.71f),.034f,0x93a4a4);
        }
        for (int i=-6;i<=6;++i) {
            cube(b,x+dir*.6f,.83f,i*3.09f,.083f,.49f,.102f,.011f,0x768183,M_STEEL);
            cube(b,i*2.24f,.83f,z+dir*.71f,.105f,.49f,.082f,.009f,0x768183,M_STEEL);
            if (i%2==0) {
                cube(b,x-dir*.37f,.030f,i*3.09f,.19f,.061f,.34f,.012f,0x273137,M_RUBBER);
                cube(b,x-dir*.37f,.065f,i*3.09f,.117f,.021f,.24f,.008f,0xffce71,M_LAMP);
            }
            strut(b,v3(x+dir*.77f,-1.57f,i*3.09f),v3(x+dir*.77f,-.47f,i*3.09f),.092f,0x5a5e4f);
        }
        for (int pad=-2;pad<=2;++pad) {
            float px=4.f*pad,pz=dir*17.08f;
            unsigned tone=dir>0?0x85b3b7:0xcf9254;
            surface(b,px-.81f,.007f,pz,.071f,1.58f,tone,M_STRIPE);
            surface(b,px+.81f,.007f,pz,.071f,1.58f,tone,M_STRIPE);
            surface(b,px,.008f,pz+dir*.82f,1.68f,.074f,tone,M_STRIPE);
        }
        for (int j=-1;j<=1;j+=2) {
            float tx=j*12.8f,zz=dir*19.52f;
            cube(b,tx,.20f,zz,.58f,.39f,.64f,.038f,0x71664d,M_PAINT);
            strut(b,v3(tx,0,zz),v3(tx,5.31f,zz),.108f,0x677b7c);
            strut(b,v3(tx,4.12f,zz),v3(tx-j*1.05f,5.17f,zz-dir*.56f),.046f,0x718789);
            cube(b,tx-j*1.16f,5.19f,zz-dir*.61f,.73f,.15f,.36f,.032f,0x3d4e54,M_STEEL);
            cube(b,tx-j*1.16f,5.10f,zz-dir*.61f,.63f,.031f,.27f,.009f,0xffd49a,M_LAMP);
        }
    }
    for (unsigned i=0;i<relay_cover_count;++i) {
        if (relay_cover[i].finish==0) plant(b,relay_cover[i]);
        else cargo(b,relay_cover[i],21+(int)i);
    }
    tower(b,-.51f,-.32f);
    for (int i=0;i<2;++i) {
        const float x=i?-28.f:25.f,z=i?5.f:-17.f;
        cube(b,x,-.23f,z,8.4f,1.08f,5.5f,.27f,0x4c5c61,M_STEEL);
        for (int leg=-1;leg<=1;leg+=2) {
            strut(b,v3(x+leg*2.62f,-1.61f,z+leg*1.71f),v3(x+leg*2.62f,1.37f,z+leg*1.71f),.50f,0x52666c);
            strut(b,v3(x+leg*.76f,0,z),v3(x+leg*.33f,12.10f,z),.175f,0xa8894c);
        }
        const V3 p0=v3(x,11.68f,z),p1=v3(x+(i?8.8f:-8.8f),8.86f,z-3.06f);
        strut(b,p0,p1,.123f,0xb58e4e);
        strut(b,v3(x,12.23f,z),p1,.070f,0x746e58);
        for (int k=1;k<7;++k) {
            V3 p=add(p0,scale(sub(p1,p0),k*.13f));
            V3 s=add(p0,scale(sub(p1,p0),(k+1)*.13f));s.y+=.232f;
            strut(b,p,s,.042f,0xa1894e);
        }
        strut(b,p1,v3(p1.x,2.50f,p1.z),.020f,0x33404b);
        cube(b,p1.x,2.42f,p1.z,.37f,.26f,.30f,.032f,0x5b7375,M_STEEL);
    }
    return first;
}
static void salvage_crew(Builder *b) {
    const unsigned suit=0x665d4f, plate=0x626358, trim=0x39403b, stitch=0x8c8b79;
    const Pose torso=pose(0,0,0,0,CORE),helmet=pose(0,0,0,0,HEAD);
    static const Section flight_suit[]={
        {.723f,.073f,.069f,.013f},{.785f,.176f,.122f,.019f},{.900f,.184f,.135f,.021f},
        {1.014f,.157f,.124f,.024f},{1.161f,.198f,.145f,.014f},{1.278f,.231f,.137f,.003f},
        {1.357f,.162f,.107f,.008f},{1.394f,.073f,.073f,.010f},{1.438f,.072f,.067f,.010f}
    }, vest[]={
        {.976f,.151f,.129f,.012f},{1.003f,.182f,.158f,.009f},{1.143f,.213f,.169f,.008f},
        {1.238f,.223f,.160f,.000f},{1.327f,.198f,.143f,.005f},{1.352f,.116f,.094f,.007f}
    }, head[]={
        {1.398f,.054f,.053f,.006f},{1.438f,.059f,.065f,-.010f},
        {1.463f,.057f,.076f,-.017f},{1.486f,.081f,.085f,-.005f},
        {1.520f,.096f,.102f,.010f},{1.550f,.099f,.101f,.013f},
        {1.582f,.094f,.092f,.015f},{1.618f,.091f,.102f,.020f},
        {1.654f,.080f,.092f,.022f},{1.686f,.055f,.074f,.026f},{1.709f,.002f,.002f,.024f}
    }, cap[]={
        {1.586f,.097f,.109f,.015f},{1.612f,.109f,.117f,.013f},
        {1.649f,.107f,.114f,.020f},{1.681f,.094f,.096f,.028f},
        {1.712f,.065f,.072f,.029f},{1.728f,.002f,.002f,.031f}
    };
    PROFILE(b,torso,flight_suit,-PI_F,PI_F,14,suit,M_RUBBER);
    PROFILE(b,torso,vest,-PI_F,PI_F,14,plate,M_PAINT);
    PROFILE(b,helmet,head,-PI_F,PI_F,26,0xd49a79,M_SKIN);
    PROFILE(b,helmet,cap,-PI_F,PI_F,20,0x53554a,M_RUBBER);
    shell(b,pose(0,1.601f,-.105f,0,HEAD),.172f,.017f,.071f,.006f,0x414438,M_RUBBER);
    const Section nose[]={
        {1.509f,.011f,.005f,-.093f},{1.520f,.015f,.018f,-.100f},
        {1.531f,.011f,.017f,-.104f},{1.551f,.009f,.011f,-.096f},
        {1.568f,.008f,.004f,-.092f}
    };
    PROFILE(b,helmet,nose,-1.58f,1.58f,10,0xd4a083,M_SKIN);
    smooth_shell(b,pose(0,1.492f,-.089f,0,HEAD),.045f,.007f,.009f,.003f,0x916157,M_SKIN);
    smooth_shell(b,pose(0,1.158f,.147f,0,CORE),.297f,.322f,.146f,.044f,trim,M_RUBBER);
    shell(b,pose(0,1.176f,.218f,0,CORE),.225f,.220f,.039f,.014f,0x707769,M_RUBBER);
    shell(b,pose(0,1.258f,.242f,0,CORE),.154f,.038f,.011f,.004f,0xbbc4be,M_TEAM);
    shell(b,pose(0,1.211f,-.168f,0,CORE),.272f,.036f,.020f,.007f,0xb6c3bf,M_TEAM);
    for (int s=-1;s<=1;s+=2) {
        const int arm=s<0?ARM_L:ARM_R,leg=s<0?LEG_L:LEG_R,shin=s<0?SHIN_L:SHIN_R;
        const Pose limb=pose(0,0,0,0,arm);
        const unsigned grip=0x414a47;
        smooth_shell(b,pose(s*.095f,1.535f,.015f,.14f*s,HEAD),.030f,.057f,.034f,.010f,0xc28a70,M_SKIN);
        smooth_shell(b,pose(s*.036f,1.553f,-.082f,-.23f*s,HEAD),.028f,.009f,.010f,.003f,0xc5bdb0,M_EYES);
        smooth_shell(b,pose(s*.035f,1.553f,-.088f,-.18f*s,HEAD),.009f,.009f,.003f,.001f,0x343c34,M_EYES);
        shell(b,pose(s*.037f,1.565f,-.084f,-.70f*s,HEAD),.035f,.005f,.005f,.002f,0x453934,M_EYES);
        shell(b,pose(s*.086f,1.497f,-.007f,.31f*s,HEAD),.009f,.100f,.014f,.003f,0x414338,M_RUBBER);
        const Section shoulders[]={
            {1.196f,.058f,.078f,.006f},{1.226f,.089f,.106f,.009f},
            {1.298f,.092f,.106f,.010f},{1.345f,.046f,.063f,.007f}
        };
        PROFILE(b,pose(.253f*s,0,0,0,arm),shoulders,-PI_F,PI_F,10,plate,M_PAINT);
        shell(b,pose(.315f*s,1.268f,-.058f,.13f*s,arm),.038f,.060f,.072f,.010f,0xb4c6bd,M_TEAM);
        V3 shoulder=v3(s*.249f,1.283f,.015f),elbow=v3(s*.303f,1.022f,.029f);
        V3 palm=s>0?v3(.187f,1.108f,-.193f):v3(.081f,1.109f,-.336f);
        tube(b,limb,shoulder,elbow,.086f,.059f,suit,M_RUBBER,10);
        tube(b,limb,elbow,palm,.065f,.039f,suit,M_RUBBER,10);
        shell(b,pose(s*.297f,1.035f,.025f,0,arm),.118f,.105f,.117f,.024f,trim,M_PAINT);
        smooth_shell(b,pose(palm.x,palm.y,palm.z,0,arm),.072f,.084f,.093f,.024f,grip,M_RUBBER);
        shell(b,pose(s*.135f,1.092f,-.153f,.12f*s,CORE),.103f,.118f,.061f,.014f,0x6f7060,M_RUBBER);
        shell(b,pose(s*.140f,1.137f,-.184f,.12f*s,CORE),.091f,.018f,.014f,.007f,stitch,M_RUBBER);
        shell(b,pose(s*.163f,.948f,.032f,0,CORE),.136f,.088f,.215f,.019f,0x514e43,M_RUBBER);
        const Section upper[]={
            {.464f,.043f,.059f,-.013f},{.516f,.066f,.079f,-.019f},
            {.669f,.086f,.096f,.009f},{.813f,.094f,.104f,.022f},{.888f,.073f,.079f,.018f}
        }, lower[]={
            {.088f,.049f,.056f,.019f},{.187f,.050f,.060f,.019f},
            {.335f,.069f,.078f,.013f},{.476f,.063f,.066f,-.015f},{.521f,.053f,.061f,-.022f}
        };
        PROFILE(b,pose(s*.123f,0,0,0,leg),upper,-PI_F,PI_F,10,suit,M_RUBBER);
        PROFILE(b,pose(s*.123f,0,0,0,shin),lower,-PI_F,PI_F,10,suit,M_RUBBER);
        shell(b,pose(.127f*s,.491f,-.066f,0,shin),.139f,.146f,.116f,.042f,plate,M_PAINT);
        shell(b,pose(.127f*s,.328f,-.042f,0,shin),.100f,.144f,.054f,.021f,trim,M_PAINT);
        shell(b,pose(.123f*s,.081f,-.041f,.06f*s,shin),.145f,.139f,.272f,.035f,trim,M_RUBBER);
        shell(b,pose(.123f*s,.034f,-.043f,.06f*s,shin),.156f,.043f,.286f,.012f,0x292e2d,M_RUBBER);
        shell(b,pose(.123f*s,.092f,-.125f,.06f*s,shin),.131f,.055f,.103f,.021f,0x484c48,M_PAINT);
    }
    shell(b,pose(.173f,1.122f,-.294f,-.16f,ARM_R),.097f,.099f,.361f,.026f,0x4b565a,M_STEEL);
    shell(b,pose(.147f,1.135f,-.456f,-.16f,ARM_R),.104f,.097f,.092f,.020f,0x777467,M_PAINT);
    shell(b,pose(.146f,1.137f,-.502f,-.16f,ARM_R),.065f,.052f,.015f,.010f,0x6fc8bc,M_LAMP);
}
static void equipment(Builder *b) {
    const unsigned frame=0x545857,ceramic=0x969385,bare=0x63727a,polymer=0x3a4443;
    Pose p=pose(0,0,0,0,TOOL);
    smooth_shell(b,pose(.009f,-.012f,-.079f,0,TOOL),.147f,.110f,.401f,.026f,frame,M_STEEL);
    smooth_shell(b,pose(.009f,.040f,-.017f,0,TOOL),.132f,.034f,.235f,.012f,ceramic,M_PAINT);
    shell(b,pose(.009f,-.068f,.066f,0,TOOL),.119f,.099f,.139f,.022f,polymer,M_RUBBER);
    shell(b,pose(.009f,-.031f,.150f,0,TOOL),.097f,.093f,.220f,.016f,frame,M_STEEL);
    shell(b,pose(.009f,-.041f,.256f,0,TOOL),.130f,.121f,.052f,.018f,polymer,M_RUBBER);
    shell(b,pose(.009f,.061f,-.033f,0,TOOL),.092f,.016f,.152f,.005f,bare,M_STEEL);
    shell(b,pose(.009f,.081f,-.118f,0,TOOL),.083f,.031f,.077f,.009f,frame,M_STEEL);
    shell(b,pose(.009f,.102f,-.117f,0,TOOL),.067f,.021f,.065f,.008f,0x4c6865,M_VISOR);
    shell(b,pose(.009f,.065f,.040f,0,TOOL),.079f,.012f,.036f,.005f,polymer,M_PAINT);
    for (int k=0;k<3;++k)
        shell(b,pose(-.010f+k*.019f,.073f,.041f,0,TOOL),.008f,.004f,.019f,.002f,0x83c7ae,M_LAMP);
    tube(b,p,v3(.009f,.004f,-.218f),v3(.009f,.004f,-.409f),.043f,.037f,0x495556,M_STEEL,16);
    tube(b,p,v3(.009f,.004f,-.374f),v3(.009f,.004f,-.429f),.049f,.041f,0x899097,M_STEEL,16);
    tube(b,p,v3(.009f,.004f,-.429f),v3(.009f,.004f,-.433f),.031f,.030f,0x68d9c4,M_LAMP,12);
    for (int sign=-1;sign<=1;sign+=2) {
        shell(b,pose(.064f*sign+.009f,-.004f,-.183f,0,TOOL),.030f,.076f,.209f,.009f,ceramic,M_PAINT);
        shell(b,pose(.080f*sign+.009f,-.001f,-.187f,0,TOOL),.013f,.045f,.170f,.005f,polymer,M_RUBBER);
        for (int x=0;x<8;++x)
            shell(b,pose(.087f*sign+.009f,-.006f,-.251f+.018f*x,0,TOOL),.009f,.033f,.008f,.002f,bare,M_STEEL);
        shell(b,pose(.066f*sign+.009f,-.024f,.067f,0,TOOL),.016f,.052f,.127f,.004f,ceramic,M_PAINT);
        shell(b,pose(.075f*sign+.009f,-.016f,.065f,0,TOOL),.008f,.009f,.041f,.002f,0xbbb48e,M_PAINT);
    }
    shell(b,pose(.009f,-.082f,-.174f,0,TOOL),.079f,.089f,.085f,.015f,polymer,M_RUBBER);
    for (int side=-1;side<=1;side+=2) {
        const float x=side>0?.068f:-.032f,z=side>0?.052f:-.184f;
        const float y=side>0?-.108f:-.097f;
        tube(b,p,v3(side*.178f,-.292f,side>0?.383f:.235f),v3(x,y-.040f,z+.110f),.087f,.050f,0x59615b,M_RUBBER,14);
        smooth_shell(b,pose(x,y,z,.43f*side,TOOL),.102f,.084f,.146f,.032f,0x514e44,M_RUBBER);
        shell(b,pose(x+side*.042f,y+.017f,z+.016f,.43f*side,TOOL),.028f,.052f,.074f,.011f,0x5d6462,M_PAINT);
        for (int k=0;k<4;++k) {
            float fk=(float)k;
            const V3 start=v3(x-side*.025f,y-.025f,z-.044f+fk*.021f);
            const V3 tip=v3(x-side*.064f,y+.023f,z-.069f+fk*.023f);
            tube(b,p,start,tip,.013f,.010f,0x514e44,M_RUBBER,6);
        }
    }
}
RelayMeshes relay_make_meshes(RelayVertex *storage,unsigned capacity) {
    Builder b={storage,0,capacity,0};
    RelayMeshes m={0};
    m.shadow_casters.first=landscape(&b);m.environment.count=b.n;
    m.shadow_casters.count=b.n-m.shadow_casters.first;
    m.robot.first=b.n;salvage_crew(&b);m.robot.count=b.n-m.robot.first;
    m.tool.first=b.n;equipment(&b);m.tool.count=b.n-m.tool.first;
    m.effect.first=b.n;
    Pose p=pose(0,0,0,0,EFFECT);V3 n=v3(0,1,0);
    quad(&b,p,v3(-1,0,0),v3(-1,0,1),v3(1,0,1),v3(1,0,0),n,0xffffff,M_FX);
    quad(&b,p,v3(0,-1,0),v3(0,-1,1),v3(0,1,1),v3(0,1,0),n,0xffffff,M_FX);
    m.effect.count=b.n-m.effect.first;
    p=pose(0,0,0,0,STATIC_PART);
    m.health.first=b.n;
    quad(&b,p,v3(0,0,0),v3(1,0,0),v3(1,1,0),v3(0,1,0),n,0xffffff,M_HEALTH);
    m.health.count=b.n-m.health.first;
    m.damage.first=b.n;
    quad(&b,p,v3(-1,-1,0),v3(1,-1,0),v3(1,1,0),v3(-1,1,0),n,0xffffff,M_DAMAGE);
    m.damage.count=b.n-m.damage.first;
    if (b.failed) return (RelayMeshes){0};
    return m;
}
