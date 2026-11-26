#ifndef RELAY_RENDER_H
#define RELAY_RENDER_H
#include "arena.h"
int relay_video_open(int w,int h);
int relay_video_resize(int w,int h);
int relay_video_frame(const Arena *a,float yaw,float pitch,int match);
const char *relay_video_error(void);
void relay_video_close(void);
#endif
