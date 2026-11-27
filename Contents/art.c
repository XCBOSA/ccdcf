#include "art.h"
#include <stdio.h>

int relay_read_rgb(const char *name, uint8_t *rgba, unsigned w, unsigned h) {
    if (!name || !rgba || !w || !h || w>2048u || h>2048u) return 0;
    FILE *stream=fopen(name,"rb");
    if (!stream) return 0;
    uint8_t row[2048u*3u];
    int ok=1;
    for (unsigned y=0;y<h;++y) {
        if (fread(row,3u,w,stream)!=w) { ok=0;break; }
        for (unsigned x=0;x<w;++x) {
            *rgba++=row[3u*x];*rgba++=row[3u*x+1u];*rgba++=row[3u*x+2u];*rgba++=255u;
        }
    }
    if (ok && (fgetc(stream)!=EOF || ferror(stream))) ok=0;
    fclose(stream);
    return ok;
}
