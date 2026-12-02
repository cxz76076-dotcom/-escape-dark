#include <pspkernel.h>
#include <pspdebug.h>
#include <pspctrl.h>
#include <pspdisplay.h>
#include <psppower.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

PSP_MODULE_INFO("EscapeDark", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER);

#define SCR_W 480
#define SCR_H 272

static int exit_request = 0;

static int exit_callback(int arg1, int arg2, void *common) {
    exit_request = 1;
    return 0;
}

static int callback_thread(SceSize args, void *argp) {
    int cbid = sceKernelCreateCallback("ExitCallback", exit_callback, NULL);
    sceKernelRegisterExitCallback(cbid);
    sceKernelSleepThreadCB();
    return 0;
}

static void setup_callbacks(void) {
    int thid = sceKernelCreateThread("update_thread", callback_thread, 0x11, 0xFA0, 0, 0);
    if (thid >= 0) {
        sceKernelStartThread(thid, 0, 0);
    }
}

int main(void) {
    setup_callbacks();
    pspDebugScreenInit();
    pspDebugScreenClear();

    SceCtrlData pad;
    int px = 10;
    int py = 5;
    int keys_collected = 0;

    while (!exit_request) {
        pspDebugScreenSetXY(0, 0);
        pspDebugScreenPrintf("Escape Dark - Keys: %d/6\n", keys_collected);
        pspDebugScreenPrintf("Move with D-Pad, Press X to collect, START to exit\n\n");

        sceCtrlReadBufferPositive(&pad, 1);

        if ((pad.Buttons & PSP_CTRL_UP) && py > 3) py--;
        if ((pad.Buttons & PSP_CTRL_DOWN) && py < 25) py++;
        if ((pad.Buttons & PSP_CTRL_LEFT) && px > 0) px--;
        if ((pad.Buttons & PSP_CTRL_RIGHT) && px < 55) px++;

        if (pad.Buttons & PSP_CTRL_CROSS) {
            if (keys_collected < 6) {
                keys_collected++;
            }
        }

        if (pad.Buttons & PSP_CTRL_START) {
            break;
        }

        pspDebugScreenSetXY(px, py);
        pspDebugScreenPrintf("@");

        sceDisplayWaitVblankStart();
    }

    sceKernelExitGame();
    return 0;
}
