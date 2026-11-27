#ifndef RELAY_ART_H
#define RELAY_ART_H

#include <stdint.h>

/* Packed, row-major sRGB8. Alpha is supplied at upload. Fixed dimensions
   keep guest asset loading bounded, including on corrupted project copies. */
enum {
    RELAY_SKY_W=2048, RELAY_SKY_H=680,
    RELAY_ATLAS_W=1024, RELAY_ATLAS_H=1024
};
#define RELAY_SKY_ASSET "Assets/sky.rgb"
#define RELAY_ATLAS_ASSET "Assets/surfaces.rgb"
int relay_read_rgb(const char *name, uint8_t *rgba, unsigned w, unsigned h);

#endif
