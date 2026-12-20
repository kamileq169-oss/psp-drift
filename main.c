#include <pspkernel.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <psppower.h>
#include <pspfpu.h>
#include "common.h"
#include "render.h"
#include "game.h"

PSP_MODULE_INFO("SEATFREERIDE", PSP_MODULE_USER, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);
PSP_HEAP_SIZE_KB(16384);

static volatile int g_running = 1;

static int exit_callback(int arg1, int arg2, void *common) { (void)arg1; (void)arg2; (void)common; g_running = 0; return 0; }
static int callback_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    int cbid = sceKernelCreateCallback("exit_cb", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}
static void setup_callbacks(void) {
    int thid = sceKernelCreateThread("cb_thread", callback_thread, 0x11, 0xFA0, PSP_THREAD_ATTR_USER, NULL);
    if (thid >= 0) sceKernelStartThread(thid, 0, NULL);
}

int main(int argc, char *argv[]) {
    (void)argc;
    pspFpuSetFCR31(pspFpuGetFCR31() & ~0x0F80u);   /* bez pulapek FPU */
    setup_callbacks();
    scePowerSetClockFrequency(333, 333, 166);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);
    r_init();
    game_init(argc > 0 ? argv[0] : NULL);

    static const unsigned map[][2] = {
        { PSP_CTRL_CROSS, B_CROSS }, { PSP_CTRL_CIRCLE, B_CIRCLE }, { PSP_CTRL_SQUARE, B_SQUARE }, { PSP_CTRL_TRIANGLE, B_TRIANGLE },
        { PSP_CTRL_LTRIGGER, B_L }, { PSP_CTRL_RTRIGGER, B_R }, { PSP_CTRL_START, B_START }, { PSP_CTRL_SELECT, B_SELECT },
        { PSP_CTRL_UP, B_UP }, { PSP_CTRL_DOWN, B_DOWN }, { PSP_CTRL_LEFT, B_LEFT }, { PSP_CTRL_RIGHT, B_RIGHT } };
    unsigned prev = 0;
    long long last = sceKernelGetSystemTimeWide();
    while (g_running) {
        SceCtrlData pad;
        sceCtrlPeekBufferPositive(&pad, 1);
        unsigned held = 0;
        for (unsigned i = 0; i < sizeof map / sizeof map[0]; i++) if (pad.Buttons & map[i][0]) held |= map[i][1];
        Pad p;
        p.held = held; p.pressed = held & ~prev; prev = held;
        p.stickX = ((float)pad.Lx - 128.f) / 127.f; p.stickY = ((float)pad.Ly - 128.f) / 127.f;
        long long now = sceKernelGetSystemTimeWide();
        float dt = (float)(now - last) / 1000000.0f; last = now;
        if (!game_frame(&p, dt)) break;
    }
    game_shutdown();
    r_shutdown();
    sceKernelExitGame();
    return 0;
}
