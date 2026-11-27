#include "arena.h"
#include "motion.h"
#include <math.h>
#include <stddef.h>
#include <string.h>

/* Tide Relay is a station, not a vessel. A bent inner route and broad open
   aprons flank a asymmetric relay core; the end docks have equal area. */
const Cover relay_cover[] = {
    {-3.0f,-3.5f,2.0f,3.4f,3.6f,0},       /* communications core */
    {6.0f,-7.7f,10.0f,-1.2f,2.8f,1},    {-10.0f,1.2f,-6.0f,7.7f,2.8f,1},
    {-9.5f,-7.5f,-4.9f,-6.4f,1.15f,2},   {4.9f,6.4f,9.5f,7.5f,1.15f,2},
    {-13.7f,-1.7f,-10.9f,-.4f,1.5f,3},  {10.9f,.4f,13.7f,1.7f,1.5f,3},
    {-6.0f,-13.0f,-2.7f,-10.6f,1.85f,3},{2.7f,10.6f,6.0f,13.0f,1.85f,3},
    {2.0f,-15.5f,4.6f,-11.8f,2.25f,2},  {-4.6f,11.8f,-2.0f,15.5f,2.25f,2},
    {-14.6f,-12.0f,-12.1f,-8.8f,1.4f,2},{12.1f,8.8f,14.6f,12.0f,1.4f,2},
    {10.5f,-15.0f,13.3f,-12.7f,2.3f,3}, {-13.3f,12.7f,-10.5f,15.0f,2.3f,3}
};
const unsigned relay_cover_count=sizeof relay_cover/sizeof *relay_cover;
typedef struct { float speed,interval,spread,damage,range; } Skill;
static const Skill skills[MODE_COUNT]={
    {1.96f,.88f,.115f,10.f,15.f}, {2.39f,.52f,.057f,16.f,19.f}, {2.92f,.33f,.028f,21.f,23.f}
};
float relay_clamp(float lo,float n,float hi) { return n<lo ? lo : n>hi ? hi : n; }
static unsigned random_u(Arena *a) {
    unsigned x=a->rng;
    x^=x<<13; x^=x>>17; x^=x<<5;
    return a->rng=x;
}
static float jitter(Arena *a) { return (float)(random_u(a)&65535u)/32767.5f-1.f; }
static V3 along(V3 b,V3 d,float f) { return (V3){b.x+d.x*f,b.y+d.y*f,b.z+d.z*f}; }
V3 pulse_direction(float yaw,float pitch) {
    float c=cosf(pitch);
    return (V3){sinf(yaw)*c,sinf(pitch),-cosf(yaw)*c};
}

int arena_walkable(float x,float z,float r) {
    if (!(fabsf(x)<=ARENA_X-r && fabsf(z)<=ARENA_Z-r)) return 0;
    for (unsigned i=0;i<relay_cover_count;++i) {
        Cover b=relay_cover[i];
        if (x+r>b.x0 && x-r<b.x1 && z+r>b.z0 && z-r<b.z1) return 0;
    }
    return 1;
}
static int slice(float o,float d,float low,float high,float *enter,float *exit) {
    if (fabsf(d)<.00001f) return o>=low && o<=high;
    float a=(low-o)/d,b=(high-o)/d;
    if (a>b) { float t=a;a=b;b=t; }
    *enter=fmaxf(*enter,a); *exit=fminf(*exit,b);
    return *enter<=*exit;
}
static float trace_box(V3 b,V3 d,V3 low,V3 high,float limit) {
    float enter=0.f,exit=limit;
    if (!slice(b.x,d.x,low.x,high.x,&enter,&exit) ||
        !slice(b.y,d.y,low.y,high.y,&enter,&exit) ||
        !slice(b.z,d.z,low.z,high.z,&enter,&exit)) return limit;
    return enter;
}
float arena_trace_wall(V3 b,V3 d,float limit) {
    if (d.y<-.00001f) {
        float ground=-b.y/d.y;
        if (ground>=0) limit=fminf(ground,limit);
    }
    for (unsigned i=0;i<relay_cover_count;++i) {
        Cover w=relay_cover[i];
        limit=trace_box(b,d,(V3){w.x0,0,w.z0},(V3){w.x1,w.h,w.z1},limit);
    }
    /* The deck rim is low enough to see the surrounding water. */
    limit=trace_box(b,d,(V3){-15.28f,0,-21.28f},(V3){-15.f,.75f,21.28f},limit);
    limit=trace_box(b,d,(V3){15.f,0,-21.28f},(V3){15.28f,.75f,21.28f},limit);
    limit=trace_box(b,d,(V3){-15.f,0,-21.28f},(V3){15.f,.75f,-21.f},limit);
    return trace_box(b,d,(V3){-15.f,0,21.f},(V3){15.f,.75f,21.28f},limit);
}
static float dist2(const Unit *a,const Unit *b) {
    float x=b->x-a->x,z=b->z-a->z;
    return x*x+z*z;
}
static int grid(float x,float z) {
    int ix=(int)floorf(x+ARENA_X),iz=(int)floorf(z+ARENA_Z);
    return (unsigned)ix<GRID_X && (unsigned)iz<GRID_Z ? iz*GRID_X+ix : -1;
}
static V3 centre(int i) {
    return (V3){i%GRID_X+.5f-ARENA_X,0.f,i/GRID_X+.5f-ARENA_Z};
}
/* Lifetime is the game process. The level is immutable and all simulation runs
   on one game event loop, so pressing Start does not rebuild either BFS. */
static unsigned char paths[2][GRID_X*GRID_Z];
static int paths_ready;
static void make_flow(int team) {
    unsigned char *flow=paths[team];
    memset(flow,255,GRID_X*GRID_Z);
    short queue[GRID_X*GRID_Z];
    int head=0,tail=0;
    for (int x=-8;x<=8;x+=4) {
        int node=grid((float)x,team==0 ? -16.5f : 16.5f);
        flow[node]=0;
        queue[tail++]=(short)node;
    }
    while (head<tail) {
        int i=queue[head++],x=i%GRID_X,z=i/GRID_X;
        if (flow[i]>=253) continue;
        const int next[]={x>0 ? i-1 : -1,x+1<GRID_X ? i+1 : -1,z>0 ? i-GRID_X : -1,
            z+1<GRID_Z ? i+GRID_X : -1};
        for (int d=0;d<4;++d) if (next[d]>=0 && flow[next[d]]==255) {
            V3 p=centre(next[d]);
            if (!arena_walkable(p.x,p.z,UNIT_R+.12f)) continue;
            flow[next[d]]=(unsigned char)(flow[i]+1);
            queue[tail++]=(short)next[d];
        }
    }
}
void arena_prepare(void) {
    if (paths_ready) return;
    make_flow(0); make_flow(1);
    paths_ready=1;
}
static void reset_unit(Arena *a,int i,int first) {
    Unit *u=&a->units[i];
    int team=i/TEAM_MAX, slot=i%TEAM_MAX;
    /* Spread up to 99 teammates over the end deck. Keep the human at centre. */
    int pad=slot ? slot-1 : 0;
    int column=slot ? pad%15 : 7;
    int row=slot ? pad/15 : 0;
    float x=slot ? -13.3f+(float)column*(26.6f/14.f) : 0.f;
    float z=(slot ? 16.25f+(float)row*.66f : 17.f)*(team ? -1.f : 1.f);
    int serial=u->serial+1;
    *u=(Unit){.x=x,.z=z,.yaw=team ? PI_F : 0.f,.walk_yaw=team ? PI_F : 0.f,
        .hp=100.f,.display_hp=100.f,.energy=100.f,
        .shot=(float)slot*.034f,.shield=first ? .55f : 1.35f,.decision=(float)slot*.025f,
        .team=team,.mark=-1,.serial=serial};
}
void arena_begin(Arena *a,int per_team,int score_goal,Difficulty mode,uint32_t seed) {
    memset(a,0,sizeof *a);
    a->per_team=per_team<1 ? 1 : per_team>TEAM_MAX ? TEAM_MAX : per_team;
    a->score_goal=score_goal<1 ? 1 : score_goal>999 ? 999 : score_goal;
    a->mode=(unsigned)mode<MODE_COUNT ? mode : STANDARD;
    a->rng=seed ? seed : 1u;
    a->left=SECONDS;
    a->winner=-1;
    arena_prepare();
    for (int team=0;team<2;++team) for (int n=0;n<a->per_team;++n) reset_unit(a,team*TEAM_MAX+n,1);
}
static void move(Unit *u,float x,float z) {
    if (arena_walkable(u->x+x,u->z,UNIT_R)) u->x+=x;
    if (arena_walkable(u->x,u->z+z,UNIT_R)) u->z+=z;
}
static int enabled(const Arena *a,int i) { return (unsigned)i<UNIT_MAX && i%TEAM_MAX<a->per_team; }
static void fire(Arena *a,int i,float yaw,float pitch) {
    Unit *u=&a->units[i];
    const Skill *s=&skills[a->mode];
    float limit=i ? s->range : 36.f;
    V3 d=pulse_direction(yaw,pitch),b={u->x,EYE_Y,u->z};
    int hit=-1;
    float travel=arena_trace_wall(b,d,limit);
    for (int j=0;j<UNIT_MAX;++j) {
        Unit *v=&a->units[j];
        if (j==i || !enabled(a,j) || v->hp<=0) continue;
        float t=trace_box(b,d,(V3){v->x-.32f,.05f,v->z-.32f},(V3){v->x+.32f,1.73f,v->z+.32f},travel);
        if (t<travel) { travel=t; hit=j; }
    }
    int valid=hit>=0 && a->units[hit].team!=u->team && a->units[hit].shield<=0.f;
    int eliminated=0;
    if (i) ++a->bot_shots; else ++a->player_shots;
    u->shot=i ? s->interval+.09f*(jitter(a)+1.f) : .205f;
    u->recoil=.14f;
    u->energy-=20.f;
    if (!i) {
        if (valid) { a->feedback=.24f;a->last_hit=1; }
        a->player_hits+=(unsigned)valid;
    }
    if (valid) {
        a->bot_hits+=(unsigned)(i!=0);
        Unit *v=&a->units[hit];
        v->hp=fmaxf(0.f,v->hp-(i ? s->damage : 29.f));
        v->flash=.16f;
        if (!hit) a->damage=.34f;
        if (!v->hp) {
            v->spawn=RESPAWN_SECONDS;
            eliminated=1;
            ++a->teams[u->team];
            a->player_points+=(unsigned)(i==0);
            a->downs+=(unsigned)(hit==0);
            if (i==0) a->confirmed=1.8f;
        }
    }
    Pulse *p=&a->pulses[a->pulse_cursor++%PULSE_MAX];
    *p=(Pulse){along(b,d,.40f),along(b,d,travel),valid ? .26f : .115f,u->team,valid,eliminated};
}
static int visible(const Unit *u,const Unit *v,float range) {
    float x=v->x-u->x,z=v->z-u->z,d2=x*x+z*z;
    if (d2>=range*range || d2<.0001f) return 0;
    float d=sqrtf(d2);
    return arena_trace_wall((V3){u->x,EYE_Y,u->z},(V3){x/d,0,z/d},d)>=d-.04f;
}
static void flow_target(const Unit *u,float *dx,float *dz) {
    int base=grid(u->x,u->z);
    if (base<0) return;
    int x=base%GRID_X,z=base/GRID_X,best=base;
    const int options[]={x>0 ? base-1 : -1,x<GRID_X-1 ? base+1 : -1,z>0 ? base-GRID_X : -1,z<GRID_Z-1 ? base+GRID_X : -1};
    for (int k=0;k<4;++k) {
        int n=options[(k+u->serial+u->mark+4)&3];
        if (n>=0 && paths[u->team][n]<paths[u->team][best]) best=n;
    }
    if (best!=base) {
        V3 p=centre(best);
        *dx=p.x-u->x; *dz=p.z-u->z;
    } else {
        *dx=-u->x; *dz=(u->team ? 15.f : -15.f)-u->z;
    }
}
static void pilot_bot(Arena *a,int i,float dt) {
    Unit *u=&a->units[i];
    const Skill *s=&skills[a->mode];
    if (u->decision<=0) {
        float best=s->range*s->range;
        int old=u->mark;
        u->mark=-1;
        int base=(1-u->team)*TEAM_MAX;
        if (old>=base && old<base+a->per_team && a->units[old].hp>0 &&
            visible(u,&a->units[old],s->range)) {
            u->mark=old;best=dist2(u,&a->units[old])*.68f;
        }
        for (int j=base;j<base+a->per_team;++j) {
            Unit *v=&a->units[j];
            float d=dist2(u,v);
            if (v->hp>0 && d<best && visible(u,v,s->range)) { best=d;u->mark=j; }
        }
        u->decision=.31f+.08f*jitter(a);
        u->visibility=0.f;
    }
    if (u->visibility<=0.f) {
        u->visibility=.08f+(float)(i%3)*.011f;
        u->seeing=u->mark>=0 && a->units[u->mark].hp>0 && visible(u,&a->units[u->mark],s->range);
    }
    int seeing=u->seeing && u->mark>=0 && a->units[u->mark].hp>0 && dist2(u,&a->units[u->mark])>.0001f;
    float dx=0.f,dz=0.f,desired=u->yaw;
    if (seeing) {
        Unit *v=&a->units[u->mark];
        float x=v->x-u->x,z=v->z-u->z;
        float d=sqrtf(x*x+z*z);
        desired=atan2f(x,-z);
        float approach=d>8.3f ? 1.f : d<4.2f ? -.51f : .12f;
        float side=(((int)(a->left*.77f)+i)&1) ? .55f : -.55f;
        dx=(x*approach+z*side)/d; dz=(z*approach-x*side)/d;
    } else {
        flow_target(u,&dx,&dz);
        if (dx*dx+dz*dz>.0225f) desired=atan2f(dx,-dz);
    }
    float mag=sqrtf(dx*dx+dz*dz);
    if (mag>1.f) { dx/=mag; dz/=mag; }
    u->yaw=remainderf(u->yaw+relay_clamp(-4.5f,relay_angle_delta(u->yaw,desired)*7.1f,4.5f)*dt,2.f*PI_F);
    float ease=fminf(1.f,dt*5.5f);
    u->vx+=(dx*s->speed-u->vx)*ease;u->vz+=(dz*s->speed-u->vz)*ease;
    move(u,u->vx*dt,u->vz*dt);
    if (seeing && u->shot<=0 && u->energy>=20.f && fabsf(relay_angle_delta(u->yaw,desired))<.19f)
        fire(a,i,u->yaw+jitter(a)*s->spread,-.024f+jitter(a)*s->spread*.73f);
}
static void separate(Arena *a) {
    for (int i=0;i<UNIT_MAX;++i) if (enabled(a,i) && a->units[i].hp>0)
        for (int j=i+1;j<UNIT_MAX;++j) if (enabled(a,j) && a->units[j].hp>0) {
            Unit *u=&a->units[i],*v=&a->units[j];
            float dx=v->x-u->x,dz=v->z-u->z,d2=dx*dx+dz*dz;
            if (d2>=.60f*.60f) continue;
            float dist=sqrtf(d2),push=fminf(.018f,(.60f-dist)*.24f);
            if (dist<.001f) { dx=(j&1) ? .001f : -.001f; dz=0; dist=.001f; }
            move(u,-dx/dist*push,-dz/dist*push);
            move(v,dx/dist*push,dz/dist*push);
        }
}
void arena_tick(Arena *a,Pilot input,float dt) {
    if (!(dt>0.f && dt<=.05f)) return;
    a->feedback=fmaxf(0.f,a->feedback-dt);
    a->confirmed=fmaxf(0.f,a->confirmed-dt);
    a->damage=fmaxf(0.f,a->damage-dt);
    for (int i=0;i<PULSE_MAX;++i) a->pulses[i].life=fmaxf(0.f,a->pulses[i].life-dt);
    if (a->finished) {
        a->finish_age+=dt;
        for (int i=0;i<UNIT_MAX;++i) if (enabled(a,i)) {
            Unit *u=&a->units[i];
            if (u->hp<=0) u->spawn=fmaxf(.01f,u->spawn-dt);
            u->flash=fmaxf(0.f,u->flash-dt);u->recoil=fmaxf(0.f,u->recoil-dt);
        }
        return;
    }
    a->left=fmaxf(0.f,a->left-dt);
    float px[UNIT_MAX],pz[UNIT_MAX];int serials[UNIT_MAX];
    for (int i=0;i<UNIT_MAX;++i) { px[i]=a->units[i].x;pz[i]=a->units[i].z;serials[i]=a->units[i].serial; }
    for (int i=0;i<UNIT_MAX;++i) if (enabled(a,i)) {
        Unit *u=&a->units[i];
        u->flash=fmaxf(0.f,u->flash-dt);
        u->recoil=fmaxf(0.f,u->recoil-dt);
        if (u->hp<=0) {
            u->spawn-=dt;
            if (u->spawn<=0) reset_unit(a,i,0);
            continue;
        }
        u->shield=fmaxf(0.f,u->shield-dt);
        u->display_hp=fmaxf(u->hp,u->display_hp-130.f*dt);
        u->shot=fmaxf(0.f,u->shot-dt);
        u->energy=fminf(100.f,u->energy+dt*(i ? 43.f : 50.f));
        u->decision-=dt;
        u->visibility-=dt;
        if (i) pilot_bot(a,i,dt);
        else {
            u->yaw=input.yaw;
            float x=relay_clamp(-1,input.side,1),z=relay_clamp(-1,input.ahead,1),m=hypotf(x,z);
            if (m>1.f) { x/=m;z/=m; }
            float s=sinf(u->yaw),c=cosf(u->yaw);
            move(u,(c*x+s*z)*dt*4.1f,(s*x-c*z)*dt*4.1f);
            if (input.fire && u->shot<=0 && u->energy>=20.f)
                fire(a,0,input.yaw,relay_clamp(-1.35f,input.pitch,1.35f));
        }
        if (a->teams[0]>=a->score_goal || a->teams[1]>=a->score_goal) break;
    }
    separate(a);
    for (int i=0;i<UNIT_MAX;++i) if (enabled(a,i)) {
        Unit *u=&a->units[i];
        if (u->hp<=0 || serials[i]!=u->serial) continue;
        float dx=u->x-px[i],dz=u->z-pz[i],distance=hypotf(dx,dz);
        u->pace+=(fminf(1.f,distance/(2.65f*dt))-u->pace)*fminf(dt*8.f,1.f);
        float direction=1.f;
        if (distance>.003f) {
            float target=atan2f(dx,-dz);
            float delta=relay_angle_delta(u->yaw,target);
            if (fabsf(delta)>PI_F*.53f) target+=PI_F;
            u->walk_yaw=remainderf(u->walk_yaw+
                relay_clamp(-5.f,relay_angle_delta(u->walk_yaw,target)*9.f,5.f)*dt,2.f*PI_F);
            if (dx*sinf(u->walk_yaw)-dz*cosf(u->walk_yaw)<0.f) direction=-1.f;
        }
        u->gait=remainderf(u->gait+direction*distance*(2.f*PI_F/relay_step_length(u->pace)),2.f*PI_F);
    }
    if (a->left<=0 || a->teams[0]>=a->score_goal || a->teams[1]>=a->score_goal) {
        a->finished=1;
        a->winner=a->teams[0]==a->teams[1] ? -1 : a->teams[0]>a->teams[1] ? 0 : 1;
    }
}
int arena_count_alive(const Arena *a,int team) {
    if ((unsigned)team>1) return 0;
    int n=0;
    for (int i=team*TEAM_MAX;i<team*TEAM_MAX+a->per_team;++i) n+=a->units[i].hp>0;
    return n;
}
