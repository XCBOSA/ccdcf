#ifndef RELAY_MOTION_H
#define RELAY_MOTION_H
#include "arena.h"
float relay_step_length(float pace);
float relay_angle_delta(float from,float to);
typedef struct { float thigh_l,shin_l,thigh_r,shin_r,hip; } RelayLegs;
RelayLegs relay_legs(float gait,float pace);
#endif
