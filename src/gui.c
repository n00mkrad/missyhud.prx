#include <stdio.h>
#include <string.h>

#include <pspdisplay.h>
#include <pspdisplay_kernel.h>
#include <pspkernel.h>
#include <pspthreadman.h>

#include "include/blit.h"
#include "include/hook.h"

#include "gui.h"
#include "utils.h"
#include "globals.h"

#define HUD_SCREEN_WIDTH 480
#define HUD_SCREEN_HEIGHT 272
#define HUD_TEXT_SLOTS 3
#define HUD_FALLBACK_VBLANKS 30

typedef struct {
    char cpu[38];
    char power[40];
    char memory[16];
    char fps[9];
    u8 readers;
    u8 writing;
} HudText;

int (*_sceDisplaySetFrameBufferInternal)(int pri, void* topaddr,
    int bufferwidth, int pixelformat, int sync);

static HudText hudText[HUD_TEXT_SLOTS];
static volatile u8 publishedHudText = 0;
static volatile u32 presentationSequence = 0;

static void drawHud(const BlitSurface *surface);
static int makeBlitSurface(BlitSurface *surface, void *base, int stride, int pixelFormat);
static int isSupportedPixelFormat(int pixelFormat);
static int surfacesMatch(const BlitSurface *first, const BlitSurface *second);
static void drawFallbackSurfaces(void);
static HudText *acquireHudText(void);
static void releaseHudText(HudText *text);
static HudText *reserveHudText(void);
static void publishHudText(HudText *text);
static int getHorizontalPosition(int alignment, int columns, const char *message);
static void setPositions(const BlitSurface *surface, const HudText *text, GuiComponent *cpu, GuiComponent *power, GuiComponent *memory,
    GuiComponent *fps);

int sceDisplaySetFrameBufferInternalHook(int pri, void* topaddr,
    int bufferwidth, int pixelformat, int sync) {
    BlitSurface surface;

    globals.fpsCounter++;
    presentationSequence++;

    if (globals.show && makeBlitSurface(&surface, topaddr, bufferwidth, pixelformat)) {
        // Render before the display system starts using this buffer.
        drawHud(&surface);
    }

    return _sceDisplaySetFrameBufferInternal(pri, topaddr, bufferwidth,
        pixelformat, sync);
}

void updateHudText(void) {
    const char *batteryLevel;
    HudText *text = reserveHudText();

    if (text == NULL) {
        return;
    }

    // Build all HUD messages outside the presentation hook.
    snprintf(text->cpu, sizeof(text->cpu), "CPU: %u%% (%lu/%lu MHz)", globals.cpuUsage,
        globals.cpuClockFrequency, globals.busClockFrequency);
    if (!(globals.isBatteryExist)) {
        snprintf(text->power, sizeof(text->power), "Power: No battery");
    }
    else if (isPSPGo()) {
        if (globals.batteryLifePercent >= 60) {
            batteryLevel = "High";
        }
        else if (globals.batteryLifePercent >= 30) {
            batteryLevel = "Medium";
        }
        else {
            batteryLevel = "Low";
        }

        snprintf(text->power, sizeof(text->power), "Power: %s%s", batteryLevel,
            globals.isBatteryCharging ? " (charging...)" : "");
    }
    else {
        snprintf(text->power, sizeof(text->power), "Power: %u%% (%u mins)%s",
            globals.batteryLifePercent, globals.batteryLifeTime,
            globals.isBatteryCharging ? " (charging...)" : "");
    }

    snprintf(text->memory, sizeof(text->memory), "RAM: %u/%u MB", globals.usedMemory,
        globals.totalMemory);
    snprintf(text->fps, sizeof(text->fps), "FPS: %u", globals.fps);
    publishHudText(text);
}

static int makeBlitSurface(BlitSurface *surface, void *base, int stride, int pixelFormat) {
    if (surface == NULL || base == NULL || stride < HUD_SCREEN_WIDTH || !isSupportedPixelFormat(pixelFormat)) {
        return 0;
    }

    surface->base = base;
    surface->stride = stride;
    surface->width = HUD_SCREEN_WIDTH;
    surface->height = HUD_SCREEN_HEIGHT;
    surface->pixelFormat = pixelFormat;
    return 1;
}

static int isSupportedPixelFormat(int pixelFormat) {
    return pixelFormat == PSP_DISPLAY_PIXEL_FORMAT_565 || pixelFormat == PSP_DISPLAY_PIXEL_FORMAT_5551
        || pixelFormat == PSP_DISPLAY_PIXEL_FORMAT_4444 || pixelFormat == PSP_DISPLAY_PIXEL_FORMAT_8888;
}

static int surfacesMatch(const BlitSurface *first, const BlitSurface *second) {
    return first->base == second->base && first->stride == second->stride && first->pixelFormat == second->pixelFormat;
}

static void drawFallbackSurfaces(void) {
    void *currentBase;
    void *nextBase;
    int currentStride;
    int nextStride;
    int currentPixelFormat;
    int nextPixelFormat;
    BlitSurface current;
    BlitSurface next;
    int haveCurrent = 0;

    if (sceDisplayGetFrameBuf(&currentBase, &currentStride, &currentPixelFormat, PSP_DISPLAY_SETBUF_IMMEDIATE) >= 0
        && makeBlitSurface(&current, currentBase, currentStride, currentPixelFormat)) {
        drawHud(&current);
        haveCurrent = 1;
    }

    if (sceDisplayGetFrameBuf(&nextBase, &nextStride, &nextPixelFormat, PSP_DISPLAY_SETBUF_NEXTFRAME) >= 0
        && makeBlitSurface(&next, nextBase, nextStride, nextPixelFormat) && (!haveCurrent || !surfacesMatch(&current, &next))) {
        drawHud(&next);
    }
}

static HudText *acquireHudText(void) {
    int intr = sceKernelCpuSuspendIntr();
    HudText *text = &hudText[publishedHudText];

    text->readers++;
    sceKernelCpuResumeIntr(intr);
    return text;
}

static void releaseHudText(HudText *text) {
    int intr;

    if (text == NULL) {
        return;
    }

    intr = sceKernelCpuSuspendIntr();
    if (text->readers > 0) {
        text->readers--;
    }
    sceKernelCpuResumeIntr(intr);
}

static HudText *reserveHudText(void) {
    int index;
    int intr = sceKernelCpuSuspendIntr();
    HudText *text = NULL;

    for (index = 0; index < HUD_TEXT_SLOTS; index++) {
        if (index != publishedHudText && hudText[index].readers == 0 && hudText[index].writing == 0) {
            hudText[index].writing = 1;
            text = &hudText[index];
            break;
        }
    }
    sceKernelCpuResumeIntr(intr);
    return text;
}

static void publishHudText(HudText *text) {
    int index;
    int intr;

    if (text == NULL) {
        return;
    }

    index = text - hudText;
    if (index < 0 || index >= HUD_TEXT_SLOTS) {
        return;
    }

    intr = sceKernelCpuSuspendIntr();
    publishedHudText = (u8)index;
    text->writing = 0;
    sceKernelCpuResumeIntr(intr);
}

static int getHorizontalPosition(int alignment, int columns, const char *message) {
    int length = strlen(message);

    if (length >= columns) {
        return 0;
    }
    if (alignment == 2) {
        return columns - length;
    }
    if (alignment == 1) {
        return (columns - length) / 2;
    }
    return 0;
}

static void setPositions(const BlitSurface *surface, const HudText *text, GuiComponent *cpu, GuiComponent *power, GuiComponent *memory,
    GuiComponent *fps) {
    int alignment = 0;
    int firstRow = 0;
    int lastRow = surface->height / 8 - 1;
    int columns = (surface->width - 1) / 7;

    switch (globals.guiPosition) {
        case TOP_RIGHT:
            alignment = 2;
            break;
        case BOTTOM_LEFT:
            firstRow = lastRow - 3;
            break;
        case BOTTOM_RIGHT:
            alignment = 2;
            firstRow = lastRow - 3;
            break;
        case MID_LEFT:
            firstRow = lastRow / 2 - 3;
            break;
        case MID_RIGHT:
            alignment = 2;
            firstRow = lastRow / 2 - 3;
            break;
        case MID_TOP:
            alignment = 1;
            break;
        case MID_BOTTOM:
            alignment = 1;
            firstRow = lastRow - 3;
            break;
        case CENTER:
            alignment = 1;
            firstRow = lastRow / 2 - 3;
            break;
        case TOP_LEFT:
        default:
            break;
    }

    cpu->x = getHorizontalPosition(alignment, columns, text->cpu);
    power->x = getHorizontalPosition(alignment, columns, text->power);
    memory->x = getHorizontalPosition(alignment, columns, text->memory);
    fps->x = getHorizontalPosition(alignment, columns, text->fps);
    cpu->y = firstRow;
    power->y = firstRow + 1;
    memory->y = firstRow + 2;
    fps->y = firstRow + 3;
}

static void drawHud(const BlitSurface *surface) {
    GuiComponent cpu;
    GuiComponent power;
    GuiComponent memory;
    GuiComponent fps;
    HudText *text;

    if (surface == NULL || surface->width < HUD_SCREEN_WIDTH || surface->height < HUD_SCREEN_HEIGHT) {
        return;
    }

    text = acquireHudText();
    setPositions(surface, text, &cpu, &power, &memory, &fps);
    blit_string(surface, cpu.x, cpu.y, text->cpu, FG_COLOR, BG_COLOR);
    blit_string(surface, power.x, power.y, text->power, FG_COLOR, BG_COLOR);
    blit_string(surface, memory.x, memory.y, text->memory, FG_COLOR, BG_COLOR);
    blit_string(surface, fps.x, fps.y, text->fps, FG_COLOR, BG_COLOR);
    releaseHudText(text);
}

int guiThread(unsigned int args, void* argp) {
    u32 lastPresentation;
    u32 inactiveVblanks = 0;

    lastPresentation = presentationSequence;

    while (globals.active) {
        sceDisplayWaitVblankStart();

        if (!globals.show) {
            lastPresentation = presentationSequence;
            inactiveVblanks = 0;
            continue;
        }

        if (presentationSequence != lastPresentation) {
            lastPresentation = presentationSequence;
            inactiveVblanks = 0;
            continue;
        }

        if (inactiveVblanks < HUD_FALLBACK_VBLANKS) {
            inactiveVblanks++;
        }
        if (inactiveVblanks >= HUD_FALLBACK_VBLANKS) {
            drawFallbackSurfaces();
        }
    }

    sceKernelExitDeleteThread(0);
    return 0;
}

void executeGuiThread(SceSize args, void* argp) {
    hook_function((unsigned int*)sceDisplaySetFrameBufferInternal,
        sceDisplaySetFrameBufferInternalHook,
        (unsigned int*)&_sceDisplaySetFrameBufferInternal);

    int thid = sceKernelCreateThread("missyhud_gui_thread", guiThread, 0x10,
        0x800, 0, NULL);

    if (thid >= 0) {
        sceKernelStartThread(thid, args, argp);
    }
}
