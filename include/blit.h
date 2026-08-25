#ifndef BLIT_H
#define BLIT_H

typedef struct {
    void *base;
    int stride;
    int width;
    int height;
    int pixelFormat;
} BlitSurface;

int blit_string(const BlitSurface *surface, int sx, int sy, const char *msg, int fg_col, int bg_col);

#endif
