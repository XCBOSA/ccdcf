#ifndef RELAY_ARENA_H
#define RELAY_ARENA_H
#include <stdint.h>

enum { TEAM_MAX=99, UNIT_MAX=198, PULSE_MAX=36, SECONDS=240, SCORE_DEFAULT=35, GRID_X=30, GRID_Z=42 };
#define RESPAWN_SECONDS 2.25f
#define ELIMINATION_SECONDS 1.16f
#define ARENA_X 15.f
#define ARENA_Z 21.f
#define UNIT_R .27f
#define EYE_Y 1.43f
#define PI_F 3.14159265358979323846f

typedef struct { float x,y,z; } V3;
typedef struct { float x0,z0,x1,z1,h; unsigned finish; } Cover;
typedef enum { TRAINING, STANDARD, VETERAN, MODE_COUNT } Difficulty;
typedef struct {
    float x,z,yaw,hp,energy,shot,spawn,shield,flash,decision,visibility;
    float gait,pace,recoil,walk_yaw,vx,vz,display_hp;
    int team,mark,serial,seeing;
} Unit;
typedef struct { V3 origin,end; float life; int team,hit,elimination; } Pulse;
typedef struct {
    Unit units[UNIT_MAX];
    Pulse pulses[PULSE_MAX];
    unsigned rng, pulse_cursor, player_shots, player_hits, player_points, downs, bot_shots, bot_hits;
    int per_team, score_goal, teams[2], finished, winner, last_hit;
    float left, feedback, confirmed, damage, finish_age;
    Difficulty mode;
} Arena;
typedef struct { float side,ahead,yaw,pitch; int fire; } Pilot;

extern const Cover relay_cover[];
extern const unsigned relay_cover_count;
float relay_clamp(float lo,float n,float hi);
void arena_prepare(void);
void arena_begin(Arena *a,int per_team,int score_goal,Difficulty mode,uint32_t seed);
void arena_tick(Arena *a,Pilot u,float dt);
V3 pulse_direction(float yaw,float pitch);
float arena_trace_wall(V3 begin,V3 ray,float limit);
int arena_walkable(float x,float z,float radius);
int arena_count_alive(const Arena *a,int team);
#endif
