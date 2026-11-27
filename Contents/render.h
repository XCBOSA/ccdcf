#ifndef RELAY_RENDER_H
#define RELAY_RENDER_H
#include "arena.h"
enum { RELAY_FRAME_ERROR, RELAY_FRAME_READY, RELAY_FRAME_SKIPPED };
int relay_video_open(int w,int h);
int relay_video_resize(int w,int h);
int relay_video_frame(const Arena *a,const Unit previous[UNIT_MAX],float alpha,float yaw,float pitch,int match);
const char *relay_video_error(void);
void relay_video_close(void);
#endif
