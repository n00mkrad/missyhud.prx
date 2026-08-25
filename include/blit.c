/*
 * PSP Software Development Kit - http://www.pspdev.org
 * -----------------------------------------------------------------------
 * Licensed under the BSD license, see LICENSE in PSPSDK root for details.
 *
 * The text rasterizer is derived from scr_printf.c and renders directly to a
 * caller-supplied framebuffer without maintaining shared display state.
 */
#include <string.h>

#include <pspdisplay.h>
#include <psptypes.h>

#include "blit.h"

#define FONT_WIDTH 8
#define FONT_ADVANCE 7
#define FONT_HEIGHT 8

extern u8 msx[];

static u16 convert_8888_to_565(u32 color);
static u16 convert_8888_to_5551(u32 color);
static u16 convert_8888_to_4444(u32 color);
static int isSupportedPixelFormat(int pixelFormat);
static void putChar(const BlitSurface *surface, int x, int y, u32 fgColor, u32 bgColor, u8 character);

int blit_string(const BlitSurface *surface, int sx, int sy, const char *msg, int fgColor, int bgColor) {
    int i;
    int x;
    int y;
    int length;

    if (surface == NULL || surface->base == NULL || surface->width <= 0 || surface->height <= 0 || surface->stride < surface->width
        || !isSupportedPixelFormat(surface->pixelFormat) || sx < 0 || sy < 0 || msg == NULL) {
        return 0;
    }

    x = sx * FONT_ADVANCE;
    y = sy * FONT_HEIGHT;
    if (x < 0 || y < 0 || x + FONT_WIDTH > surface->width || y + FONT_HEIGHT > surface->height) {
        return 0;
    }

    length = strlen(msg);
    for (i = 0; i < length && x + FONT_WIDTH <= surface->width; i++, x += FONT_ADVANCE) {
        putChar(surface, x, y, fgColor, bgColor, (u8)msg[i]);
    }

    return i;
}

static u16 convert_8888_to_565(u32 color) {
    int r = (color >> 3) & 0x1F;
    int g = (color >> 10) & 0x3F;
    int b = (color >> 19) & 0x1F;

    return r | (g << 5) | (b << 11);
}

static u16 convert_8888_to_5551(u32 color) {
    int r = (color >> 3) & 0x1F;
    int g = (color >> 11) & 0x1F;
    int b = (color >> 19) & 0x1F;
    int a = (color >> 24) ? 0x8000 : 0;

    return a | r | (g << 5) | (b << 10);
}

static u16 convert_8888_to_4444(u32 color) {
    int r = (color >> 4) & 0xF;
    int g = (color >> 12) & 0xF;
    int b = (color >> 20) & 0xF;
    int a = (color >> 28) & 0xF;

    return (a << 12) | r | (g << 4) | (b << 8);
}

static int isSupportedPixelFormat(int pixelFormat) {
    return pixelFormat == PSP_DISPLAY_PIXEL_FORMAT_565 || pixelFormat == PSP_DISPLAY_PIXEL_FORMAT_5551
        || pixelFormat == PSP_DISPLAY_PIXEL_FORMAT_4444 || pixelFormat == PSP_DISPLAY_PIXEL_FORMAT_8888;
}

static void putChar(const BlitSurface *surface, int x, int y, u32 fgColor, u32 bgColor, u8 character) {
    int row;
    int column;
    u8 *font = &msx[(int)character * FONT_HEIGHT];

    if (surface->pixelFormat == PSP_DISPLAY_PIXEL_FORMAT_8888) {
        u32 *pixels = (u32 *)surface->base;

        for (row = 0; row < FONT_HEIGHT; row++, font++) {
            u32 *rowPixels = pixels + (y + row) * surface->stride + x;

            for (column = 0; column < FONT_WIDTH; column++) {
                rowPixels[column] = (*font & (128 >> column)) ? fgColor : bgColor;
            }
        }
        return;
    }

    {
        u16 foreground;
        u16 background;
        u16 *pixels = (u16 *)surface->base;

        switch (surface->pixelFormat) {
            case PSP_DISPLAY_PIXEL_FORMAT_565:
                foreground = convert_8888_to_565(fgColor);
                background = convert_8888_to_565(bgColor);
                break;
            case PSP_DISPLAY_PIXEL_FORMAT_5551:
                foreground = convert_8888_to_5551(fgColor);
                background = convert_8888_to_5551(bgColor);
                break;
            default:
                foreground = convert_8888_to_4444(fgColor);
                background = convert_8888_to_4444(bgColor);
                break;
        }

        for (row = 0; row < FONT_HEIGHT; row++, font++) {
            u16 *rowPixels = pixels + (y + row) * surface->stride + x;

            for (column = 0; column < FONT_WIDTH; column++) {
                rowPixels[column] = (*font & (128 >> column)) ? foreground : background;
            }
        }
    }
}
