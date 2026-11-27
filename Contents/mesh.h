#ifndef RELAY_MESH_H
#define RELAY_MESH_H
#include "arena.h"

enum { M_PAINT, M_STEEL, M_RUBBER, M_DECK, M_STRIPE, M_LAMP, M_SEA, M_SKY, M_SHADOW, M_FX,
       M_VISOR, M_TEAM };
enum { STATIC_PART, HEAD, ARM_L, ARM_R, LEG_L, LEG_R, CORE, TOOL, EFFECT, SHIN_R, SHIN_L };
enum { MESH_CAPACITY=168000 };
typedef struct {
    float pos[3];
    unsigned char rgb[4];
    float oct[2];
} RelayVertex;
typedef struct { unsigned first,count; } RelaySpan;
typedef struct { RelaySpan environment,shadow_casters,robot,tool,effect; } RelayMeshes;
RelayMeshes relay_make_meshes(RelayVertex *storage,unsigned capacity);
#endif
