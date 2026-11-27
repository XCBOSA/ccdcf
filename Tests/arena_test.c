#include "../Contents/arena.h"
#include "../Contents/art.h"
#include "../Contents/mesh.h"
#include "../Contents/motion.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr,"FAILED line %d: %s\n",__LINE__,#test); exit(1); } } while (0)
static void advance(Arena *a,Pilot p,int steps) {
    for (int i=0;i<steps;++i) arena_tick(a,p,1.f/60.f);
}
static void practice_corner(Arena *a) {
    arena_begin(a,1,TRAINING,42);
    a->units[0].z=15.f; a->units[0].x=0.f; a->units[0].shield=0.f;
    Unit *target=&a->units[TEAM_MAX];
    target->x=0.f;target->z=10.f;target->shield=0.f;target->shot=200.f;
}
static void art_asset(const char *path,unsigned width,unsigned height) {
    uint8_t *pixels=malloc((size_t)width*(height+1)*4);
    CHECK(pixels);
    CHECK(relay_read_rgb(path,pixels,width,height));
    for (size_t i=0;i<(size_t)width*height;++i) CHECK(pixels[i*4+3]==255);
    FILE *raw=fopen(path,"rb");
    CHECK(raw);
    for (int i=0;i<3;++i) CHECK(fgetc(raw)==pixels[i]);
    CHECK(fclose(raw)==0);
    CHECK(!relay_read_rgb(path,pixels,width,height-1)); /* extra bytes */
    CHECK(!relay_read_rgb(path,pixels,width,height+1)); /* truncated */
    CHECK(!relay_read_rgb(path,pixels,4096,height));    /* invalid format */
    CHECK(!relay_read_rgb("Contents/Assets/missing.rgb",pixels,width,height));
    free(pixels);
}
static void test_gait(void) {
    RelayLegs still=relay_legs(2.f,0.f);
    CHECK(still.hip==0.f && still.thigh_l==0.f && still.shin_r==0.f);
    for (int i=1;i<=100;++i) {
        const float pace=i*.01f;
        for (int j=0;j<120;++j) {
            RelayLegs motion=relay_legs(j*(2.f*PI_F/120.f),pace);
            CHECK(isfinite(motion.thigh_l) && isfinite(motion.thigh_r));
            CHECK(isfinite(motion.shin_l) && isfinite(motion.shin_r));
        }
    }
    float pace=.85f,meters=relay_step_length(pace);
    const float gait0=2.f*PI_F*.19f,gait1=2.f*PI_F*.39f;
    RelayLegs a=relay_legs(gait0,pace),b=relay_legs(gait1,pace);
    float ankle_a=.015f-.32379f*sinf(.1052f+a.thigh_l)-.39881f*sinf(-.0952f+a.thigh_l+a.shin_l);
    float ankle_b=.015f-.32379f*sinf(.1052f+b.thigh_l)-.39881f*sinf(-.0952f+b.thigh_l+b.shin_l);
    CHECK(fabsf(ankle_b-ankle_a-.20f*meters)<.009f);
}
int main(void) {
    test_gait();
    art_asset("Contents/" RELAY_SKY_ASSET,RELAY_SKY_W,RELAY_SKY_H);
    art_asset("Contents/" RELAY_ATLAS_ASSET,RELAY_ATLAS_W,RELAY_ATLAS_H);
    RelayVertex *storage=malloc(MESH_CAPACITY*sizeof *storage);
    CHECK(storage);
    RelayMeshes vertices=relay_make_meshes(storage,MESH_CAPACITY);
    unsigned end=vertices.damage.first+vertices.damage.count;
    CHECK(vertices.environment.count>10000 && vertices.robot.count>1200 && vertices.tool.count>300);
    CHECK(vertices.environment.count==vertices.robot.first && vertices.effect.count==12 && end<=MESH_CAPACITY);
    CHECK(vertices.shadow_casters.first==9 &&
          vertices.shadow_casters.first+vertices.shadow_casters.count==vertices.environment.count);
    CHECK(vertices.health.first==vertices.effect.first+vertices.effect.count && vertices.health.count==6);
    CHECK(vertices.damage.first==vertices.health.first+vertices.health.count && vertices.damage.count==6);
    for (unsigned i=0;i<end;++i) {
        RelayVertex p=storage[i];
        CHECK(isfinite(p.pos[0]) && isfinite(p.pos[1]) && isfinite(p.pos[2]));
        CHECK(isfinite(p.oct[0]) && isfinite(p.oct[1]) && fabsf(p.oct[0])<=1.f && fabsf(p.oct[1])<=1.f);
    }
    CHECK(relay_make_meshes(storage,20).environment.count==0);
    printf("static geometry vertices=%u; world=%u; robot=%u\n",end,vertices.environment.count,vertices.robot.count);
    free(storage);
    Arena a;
    for (int count=1;count<=10;++count) {
        arena_begin(&a,count,STANDARD,24);
        CHECK(arena_count_alive(&a,0)==count && arena_count_alive(&a,1)==count);
        for (int side=0;side<=1;++side) for (int n=0;n<count;++n) {
            const Unit *u=&a.units[side*TEAM_MAX+n];
            CHECK(arena_walkable(u->x,u->z,UNIT_R));
            for (int j=0;j<n;++j) {
                const Unit *v=&a.units[side*TEAM_MAX+j];
                CHECK(hypotf(u->x-v->x,u->z-v->z)>.60f);
            }
        }
    }
    arena_begin(&a,40,(Difficulty)99,0);
    CHECK(a.per_team==10 && a.mode==STANDARD);
    CHECK(!arena_walkable(0.f,0.f,UNIT_R) && !arena_walkable(15.f,0.f,UNIT_R));
    CHECK(fabsf(arena_trace_wall((V3){0,1.4f,7},(V3){0,0,-1},20)-3.6f)<.001f);
    CHECK(arena_trace_wall((V3){14.3f,2.0f,3},(V3){0,0,-1},20)>19.9f);
    practice_corner(&a);
    float z=a.units[0].z;
    advance(&a,(Pilot){.ahead=1},16);
    CHECK(a.units[0].z<z-.75f);
    practice_corner(&a);
    advance(&a,(Pilot){.fire=1},1);
    CHECK(a.player_shots==1 && a.player_hits==1 && a.units[TEAM_MAX].hp==71.f);
    CHECK(a.pulses[0].team==0 && a.pulses[0].hit && a.pulses[0].end.z<11.f);
    CHECK(a.units[0].energy<81.f);
    advance(&a,(Pilot){0},26);
    CHECK(a.player_shots==1 && a.units[0].energy>98.f);
    practice_corner(&a);
    a.units[0].z=7.f;
    a.units[TEAM_MAX].z=-7.f;
    advance(&a,(Pilot){.fire=1},1);
    CHECK(a.player_shots==1 && a.player_hits==0 && a.units[TEAM_MAX].hp==100.f);
    practice_corner(&a);
    a.units[TEAM_MAX].shield=1.f;
    advance(&a,(Pilot){.fire=1},1);
    CHECK(a.player_shots==1 && a.player_hits==0);
    arena_begin(&a,2,TRAINING,13);
    a.units[1].x=0.f;a.units[1].z=13.f;a.units[1].spawn=0;
    a.units[10].x=0.f;a.units[10].z=10.f;a.units[10].shield=0;
    advance(&a,(Pilot){.fire=1},1);
    CHECK(a.units[1].hp==100.f && a.units[10].hp==100.f && a.player_hits==0);
    practice_corner(&a);
    a.teams[0]=34;
    a.units[TEAM_MAX].hp=20.f;
    advance(&a,(Pilot){.fire=1},1);
    CHECK(a.finished && a.winner==0 && a.teams[0]==35 && a.player_points==1 && !arena_count_alive(&a,1));
    CHECK(a.confirmed>1.f && a.pulses[0].elimination && a.pulses[0].hit);
    advance(&a,(Pilot){.fire=1},45);
    CHECK(a.finish_age>.7f && a.teams[0]==35 && a.player_shots==1 && a.confirmed>.8f);
    practice_corner(&a);
    a.units[TEAM_MAX].hp=20.f;
    advance(&a,(Pilot){.fire=1},1);
    CHECK(!arena_count_alive(&a,1) && a.units[TEAM_MAX].spawn>2.f);
    advance(&a,(Pilot){0},156);
    CHECK(arena_count_alive(&a,1)==1 && a.units[TEAM_MAX].serial==2 && a.units[TEAM_MAX].shield>0.f);
    practice_corner(&a);
    a.left=.001f;
    advance(&a,(Pilot){0},1);
    CHECK(a.finished && a.winner==-1);
    for (int d=0;d<MODE_COUNT;++d) {
        arena_begin(&a,10,(Difficulty)d,2026);
        int frames=0;
        while (!a.finished && frames++<=14500) {
            arena_tick(&a,(Pilot){0},1.f/60.f);
            if (frames%61==0) for (int i=0;i<UNIT_MAX;++i)
                CHECK(arena_walkable(a.units[i].x,a.units[i].z,UNIT_R));
        }
        CHECK(a.finished && a.bot_shots>20 && a.bot_hits>10 && a.teams[0]+a.teams[1]>4 && a.left>=0.f);
        printf("10v10 difficulty=%d frames=%d score=%d:%d bot_shots=%u hits=%u\n",
            d,frames,a.teams[0],a.teams[1],a.bot_shots,a.bot_hits);
    }
    puts("Relay arena tests passed");
}
