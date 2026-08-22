#include <stdio.h>

#include <pspdisplay.h>
#include <pspthreadman.h>
#include <pspdisplay_kernel.h>
#include <string.h>

#include "include/blit.h"
#include "include/hook.h"

#include "gui.h"
#include "utils.h"
#include "globals.h"

int (*_sceDisplaySetFrameBufferInternal)(int pri, void* topaddr,
    int bufferwidth, int pixelformat, int sync);

static void drawHud(const BlitSurface *surface);
static char cpuMessage[38];
static char powerMessage[40];
static char memoryMessage[16];
static char fpsMessage[9];

int sceDisplaySetFrameBufferInternalHook(int pri, void* topaddr,
    int bufferwidth, int pixelformat, int sync) {
    globals.fpsCounter++;

    if (globals.show && topaddr != NULL && bufferwidth > 0) {
        BlitSurface surface = {topaddr, bufferwidth, pixelformat};
        // Render before the display system starts using this buffer.
        drawHud(&surface);
    }

    return _sceDisplaySetFrameBufferInternal(pri, topaddr, bufferwidth,
        pixelformat, sync);
}

void updateHudText(void) {
    const char *batteryLevel;

    // Build all HUD messages outside the presentation hook.
    snprintf(cpuMessage, sizeof(cpuMessage), "CPU: %u%% (%lu/%lu MHz)", globals.cpuUsage,
        globals.cpuClockFrequency, globals.busClockFrequency);
    if (!(globals.isBatteryExist)) {
        snprintf(powerMessage, sizeof(powerMessage), "Power: No battery");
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

        snprintf(powerMessage, sizeof(powerMessage), "Power: %s%s", batteryLevel,
            globals.isBatteryCharging ? " (charging...)" : "");
    }
    else {
        snprintf(powerMessage, sizeof(powerMessage), "Power: %u%% (%u mins)%s",
            globals.batteryLifePercent, globals.batteryLifeTime,
            globals.isBatteryCharging ? " (charging...)" : "");
    }

    snprintf(memoryMessage, sizeof(memoryMessage), "RAM: %u/%u MB", globals.usedMemory,
        globals.totalMemory);
    snprintf(fpsMessage, sizeof(fpsMessage), "FPS: %u", globals.fps);
}

void printCpuIndicators(const BlitSurface *surface, GuiComponent cpu) {
    blit_string(surface, cpu.x, cpu.y, cpuMessage, FG_COLOR, BG_COLOR);
}

void printPowerIndicators(const BlitSurface *surface, GuiComponent power) {
    blit_string(surface, power.x, power.y, powerMessage, FG_COLOR, BG_COLOR);
}

void printMemoryUsage(const BlitSurface *surface, GuiComponent memory) {
    blit_string(surface, memory.x, memory.y, memoryMessage, FG_COLOR, BG_COLOR);
}

void printFps(const BlitSurface *surface, GuiComponent fps) {
    blit_string(surface, fps.x, fps.y, fpsMessage, FG_COLOR, BG_COLOR);
}

void setPositions(GuiComponent* cpu, GuiComponent* power, GuiComponent* memory,
    GuiComponent* fps) {
    switch (globals.guiPosition) {
        case TOP_RIGHT:
            cpu->x = power->x = memory->x = fps->x = W_MAX;
            cpu->y = 0;
            power->y = 1;
            memory->y = 2;
            fps->y = 3;
            break;
        case BOTTOM_LEFT:
            cpu->x = power->x = memory->x = fps->x = 0;
            cpu->y = H_MAX - 3;
            power->y = H_MAX - 2;
            memory->y = H_MAX - 1;
            fps->y = H_MAX;
            break;
        case BOTTOM_RIGHT:
            cpu->x = power->x = memory->x = fps->x = W_MAX;
            cpu->y = H_MAX - 3;
            power->y = H_MAX - 2;
            memory->y = H_MAX - 1;
            fps->y = H_MAX;
            break;
        case MID_LEFT:
            cpu->x = power->x = memory->x = fps->x = 0;
            cpu->y = H_MAX/2 - 3;
            power->y = H_MAX/2 - 2;
            memory->y = H_MAX/2 - 1;
            fps->y = H_MAX/2;
            break;
        case MID_RIGHT:
            cpu->x = power->x = memory->x = fps->x = W_MAX;
            cpu->y = H_MAX/2 - 3;
            power->y = H_MAX/2 - 2;
            memory->y = H_MAX/2 - 1;
            fps->y = H_MAX/2;
            break;
        case MID_TOP:
            cpu->x = power->x = memory->x = fps->x = W_MAX/2;
            cpu->y = 0;
            power->y = 1;
            memory->y = 2;
            fps->y = 3;
            break;
        case MID_BOTTOM:
            cpu->x = power->x = memory->x = fps->x = W_MAX/2;
            cpu->y = H_MAX - 3;
            power->y = H_MAX - 2;
            memory->y = H_MAX - 1;
            fps->y = H_MAX;
            break;
        case CENTER:
            cpu->x = power->x = memory->x = fps->x = W_MAX/2;
            cpu->y = H_MAX/2 - 3;
            power->y = H_MAX/2 - 2;
            memory->y = H_MAX/2 - 1;
            fps->y = H_MAX/2;
            break;
        case TOP_LEFT: default:
            cpu->x = power->x = memory->x = fps->x = 0;
            cpu->y = 0;
            power->y = 1;
            memory->y = 2;
            fps->y = 3;
            break;
    }
}

static void drawHud(const BlitSurface *surface) {
    GuiComponent cpu, power, memory, fps;

    setPositions(&cpu, &power, &memory, &fps);
    printCpuIndicators(surface, cpu);
    printPowerIndicators(surface, power);
    printMemoryUsage(surface, memory);
    printFps(surface, fps);
}

int guiThread(unsigned int args, void* argp) {
    sceKernelDelayThread(ONE_SECOND);

    globals.show = 1;
    globals.guiPosition = 0;

    sceKernelExitDeleteThread(0);
    return 0;
}

void executeGuiThread(SceSize args, void* argp) {
    hook_function((unsigned int*)sceDisplaySetFrameBufferInternal,
        sceDisplaySetFrameBufferInternalHook,
        (unsigned int*)&_sceDisplaySetFrameBufferInternal);

    int thid = sceKernelCreateThread("missyhud_gui_thread", guiThread, 0x10,
        0x200, 0, NULL);

    if (thid >= 0) {
        sceKernelStartThread(thid, args, argp);
    }
}
