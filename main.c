// Escape The Dark - PSP homebrew (original game idea, 2D top-down)
// Collect 5 keys, open the golden door, escape the monster.
// Build with PSPDEV / pspsdk:  make   -> produces EBOOT.PBP

#include <pspkernel.h>
#include <pspdisplay.h>
#include <pspctrl.h>
#include <pspge.h>
#include <pspdebug.h>
#include <psppower.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

PSP_MODULE_INFO("EscapeDark", 0, 1, 0);
PSP_MAIN_THREAD_ATTR(THREAD_ATTR_USER | THREAD_ATTR_VFPU);

#define SCR_W 480
#define SCR_H 272
#define BUF_W 512
#define T 20            // tile size
#define MW 20
#define MH 12
#define OX 40           // map offset on screen
#define OY 16

typedef unsigned int u32;
#define RGB(r,g,b) (0xFF000000u | ((b)<<16) | ((g)<<8) | (r))

static const char *MAP[MH] = {
 "####################",
 "#..................#",
 "#.###.####.####.##.#",
 "#..................#",
 "#.##.###.##.###.##.#",
 "#..................#",
 "#.###.##.####.###..#",
 "#..................#",
 "#.##.####.##.####..#",
 "#..................#",
 "#.####.###.###.###.#",
 "####################"
};

static int running = 1;
static u32 *vram;
static u32 *draw_buf;
static int frame = 0;

typedef struct { float x, y; int got; } Obj;
static Obj player, mon, keys[5];
static int gotKeys, state, grace, tick;
static int stepX, stepY, haveStep;
static float tcount = 0;

/* ---------- exit callback ---------- */
static int exit_cb(int a, int b, void *c) { running = 0; return 0; }
static int cb_thread(SceSize args, void *argp) {
    int id = sceKernelCreateCallback("exit", exit_cb, NULL);
    sceKernelRegisterExitCallback(id);
    sceKernelSleepThreadCB();
    return 0;
}
static void setup_callbacks(void) {
    int t = sceKernelCreateThread("cb", cb_thread, 0x11, 0xFA0, 0, NULL);
    if (t >= 0) sceKernelStartThread(t, 0, NULL);
}

/* ---------- drawing ---------- */
static void rect(int x, int y, int w, int h, u32 c) {
    for (int j = y; j < y + h; j++) {
        if (j < 0 || j >= SCR_H) continue;
        for (int i = x; i < x + w; i++)
            if (i >= 0 && i < SCR_W) draw_buf[j * BUF_W + i] = c;
    }
}
static void circle(int cx, int cy, int r, u32 c) {
    for (int j = -r; j <= r; j++)
        for (int i = -r; i <= r; i++)
            if (i * i + j * j <= r * r) {
                int x = cx + i, y = cy + j;
                if (x >= 0 && x < SCR_W && y >= 0 && y < SCR_H)
                    draw_buf[y * BUF_W + x] = c;
            }
}

/* ---------- map helpers ---------- */
static int solid(float x, float y) {
    int c = (int)(x / T), r = (int)(y / T);
    if (x < 0 || y < 0 || c >= MW || r >= MH) return 1;
    return MAP[r][c] != '.';
}
static int is_free(float x, float y, float r) {
    return !solid(x - r, y - r) && !solid(x + r, y - r) &&
           !solid(x - r, y + r) && !solid(x + r, y + r);
}

// BFS from monster tile to player tile; stores first step tile
static void find_step(void) {
    int sx = (int)(mon.x / T), sy = (int)(mon.y / T);
    int ex = (int)(player.x / T), ey = (int)(player.y / T);
    int prev[MH][MW];
    int q[MW * MH], qh = 0, qt = 0;
    memset(prev, -1, sizeof(prev));
    prev[sy][sx] = sy * MW + sx;
    q[qt++] = sy * MW + sx;
    static const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
    while (qh < qt) {
        int c = q[qh++], cx = c % MW, cy = c / MW;
        if (cx == ex && cy == ey) break;
        for (int d = 0; d < 4; d++) {
            int nx = cx + dx[d], ny = cy + dy[d];
            if (nx < 0 || ny < 0 || nx >= MW || ny >= MH) continue;
            if (MAP[ny][nx] != '.' || prev[ny][nx] != -1) continue;
            prev[ny][nx] = c;
            q[qt++] = ny * MW + nx;
        }
    }
    if (prev[ey][ex] == -1) { haveStep = 0; return; }
    int cx = ex, cy = ey;
    while (1) {
        int p = prev[cy][cx], px = p % MW, py = p / MW;
        if (px == sx && py == sy) break;
        cx = px; cy = py;
    }
    stepX = cx; stepY = cy; haveStep = 1;
}

/* ---------- game ---------- */
static void reset_game(void) {
    player.x = 30; player.y = 30;
    mon.x = 18 * T + 10; mon.y = 9 * T + 10;
    static const int kp[5][2] = {{9,1},{1,5},{10,7},{5,9},{14,3}};
    for (int i = 0; i < 5; i++) {
        keys[i].x = kp[i][0] * T + 10; keys[i].y = kp[i][1] * T + 10; keys[i].got = 0;
    }
    gotKeys = 0; grace = 180; tick = 0; haveStep = 0; state = 1;
}

static void update(SceCtrlData *pad) {
    float dx = 0, dy = 0;
    float ax = (pad->Lx - 128) / 128.0f, ay = (pad->Ly - 128) / 128.0f;
    if (fabsf(ax) > 0.2f) dx = ax;
    if (fabsf(ay) > 0.2f) dy = ay;
    if (pad->Buttons & PSP_CTRL_LEFT)  dx = -1;
    if (pad->Buttons & PSP_CTRL_RIGHT) dx = 1;
    if (pad->Buttons & PSP_CTRL_UP)    dy = -1;
    if (pad->Buttons & PSP_CTRL_DOWN)  dy = 1;
    float l = sqrtf(dx * dx + dy * dy);
    if (l > 1) { dx /= l; dy /= l; }

    float sp = 1.9f;
    if (is_free(player.x + dx * sp, player.y, 5)) player.x += dx * sp;
    if (is_free(player.x, player.y + dy * sp, 5)) player.y += dy * sp;

    for (int i = 0; i < 5; i++) {
        if (keys[i].got) continue;
        float ddx = keys[i].x - player.x, ddy = keys[i].y - player.y;
        if (ddx * ddx + ddy * ddy < 100) { keys[i].got = 1; gotKeys++; }
    }

    if (grace > 0) { grace--; return; }

    if (--tick <= 0) { find_step(); tick = 12; }
    if (haveStep) {
        float tx = stepX * T + 10, ty = stepY * T + 10;
        float ddx = tx - mon.x, ddy = ty - mon.y, d = sqrtf(ddx * ddx + ddy * ddy);
        float v = 1.0f + gotKeys * 0.22f;
        if (d > 0.5f) {
            float m = v < d ? v : d;
            mon.x += ddx / d * m; mon.y += ddy / d * m;
        }
    }

    float mx = mon.x - player.x, my = mon.y - player.y;
    if (mx * mx + my * my < 144) state = 3;           // caught
    float ex = 18 * T + 10 - player.x, ey = 1 * T + 10 - player.y;
    if (gotKeys == 5 && ex * ex + ey * ey < 121) state = 2; // escaped
}

static void darken(void) {
    int px = (int)player.x + OX, py = (int)player.y + OY;
    const int R2 = 88 * 88, r2 = 18 * 18;
    for (int y = OY; y < OY + MH * T; y++) {
        for (int x = OX; x < OX + MW * T; x++) {
            int dx = x - px, dy = y - py, d2 = dx * dx + dy * dy;
            u32 *p = &draw_buf[y * BUF_W + x];
            if (d2 >= R2) { *p = 0xFF000000u; continue; }
            if (d2 <= r2) continue;
            int f = (R2 - d2) * 256 / (R2 - r2);
            u32 c = *p;
            u32 r = ((c & 0xFF) * f) >> 8;
            u32 g = (((c >> 8) & 0xFF) * f) >> 8;
            u32 b = (((c >> 16) & 0xFF) * f) >> 8;
            *p = RGB(r, g, b);
        }
    }
}

static void draw_game(void) {
    rect(0, 0, SCR_W, SCR_H, RGB(8, 8, 14));
    for (int r = 0; r < MH; r++)
        for (int c = 0; c < MW; c++) {
            if (MAP[r][c] == '#') {
                rect(OX + c * T, OY + r * T, T, T, RGB(20, 16, 28));
                rect(OX + c * T + 2, OY + r * T + 2, T - 4, T - 4, RGB(34, 28, 56));
            } else {
                rect(OX + c * T, OY + r * T, T, T, RGB(52, 44, 72));
            }
        }
    // exit door
    u32 door = gotKeys == 5 ? RGB(245, 197, 66) : RGB(107, 90, 42);
    rect(OX + 18 * T + 3, OY + 1 * T + 2, 14, 16, door);
    // keys
    for (int i = 0; i < 5; i++)
        if (!keys[i].got) {
            int bob = (int)(sinf(tcount * 0.07f + i) * 2);
            circle(OX + (int)keys[i].x, OY + (int)keys[i].y + bob, 4, RGB(245, 197, 66));
            rect(OX + (int)keys[i].x - 1, OY + (int)keys[i].y + bob, 2, 6, RGB(245, 197, 66));
        }
    // player
    circle(OX + (int)player.x, OY + (int)player.y, 5, RGB(62, 201, 176));
    // monster body
    circle(OX + (int)mon.x, OY + (int)mon.y, 8 + (int)(sinf(tcount * 0.1f)), RGB(90, 15, 26));
    darken();
    // monster eyes glow in the dark
    circle(OX + (int)mon.x - 3, OY + (int)mon.y - 2, 2, RGB(255, 42, 42));
    circle(OX + (int)mon.x + 3, OY + (int)mon.y - 2, 2, RGB(255, 42, 42));
}

static void text(int col, int row, const char *s, u32 color) {
    pspDebugScreenSetBase(draw_buf);
    pspDebugScreenSetTextColor(color);
    pspDebugScreenSetXY(col, row);
    pspDebugScreenPrintf("%s", s);
}

int main(void) {
    setup_callbacks();
    scePowerSetClockFrequency(333, 333, 166);
    vram = (u32 *)((u32)sceGeEdramGetAddr() | 0x40000000);
    sceDisplaySetMode(0, SCR_W, SCR_H);
    pspDebugScreenInit();
    pspDebugScreenEnableBackColor(0);
    sceCtrlSetSamplingCycle(0);
    sceCtrlSetSamplingMode(PSP_CTRL_MODE_ANALOG);

    state = 0;
    SceCtrlData pad;
    u32 prevButtons = 0;

    while (running) {
        sceCtrlPeekBufferPositive(&pad, 1);
        u32 pressed = pad.Buttons & ~prevButtons;
        prevButtons = pad.Buttons;
        tcount += 1.0f;

        draw_buf = vram + (frame & 1) * 0x22000;   // 0x88000 bytes / 4

        if (state == 0) {
            rect(0, 0, SCR_W, SCR_H, RGB(8, 8, 14));
            text(18, 8, "ESCAPE THE DARK", RGB(245, 197, 66));
            text(8, 12, "Collect 5 keys, open the golden door, escape!", RGB(240, 240, 240));
            text(8, 14, "The monster gets faster with every key.", RGB(240, 240, 240));
            text(14, 18, "Press X or START to play", RGB(62, 201, 176));
            if (pressed & (PSP_CTRL_CROSS | PSP_CTRL_START)) reset_game();
        } else if (state == 1) {
            update(&pad);
            draw_game();
            char buf[48];
            sprintf(buf, "KEYS: %d / 5", gotKeys);
            text(1, 0, buf, RGB(245, 197, 66));
            if (grace > 0) text(14, 1, "RUN! The monster wakes up...", RGB(255, 255, 255));
            else if (gotKeys == 5) text(14, 1, "Go to the door!", RGB(245, 197, 66));
        } else {
            draw_game();
            if (state == 2) {
                rect(100, 100, 280, 60, RGB(10, 60, 30));
                text(17, 14, "YOU ESCAPED!", RGB(120, 255, 160));
            } else {
                rect(100, 100, 280, 60, RGB(70, 10, 15));
                text(15, 14, "THE MONSTER GOT YOU!", RGB(255, 90, 90));
            }
            text(14, 16, "Press X to try again", RGB(255, 255, 255));
            if (pressed & PSP_CTRL_CROSS) reset_game();
        }

        sceDisplayWaitVblankStart();
        sceDisplaySetFrameBuf((void *)((u32)draw_buf & 0x0FFFFFFF), BUF_W,
                              PSP_DISPLAY_PIXEL_FORMAT_8888, PSP_DISPLAY_SETBUF_NEXTFRAME);
        frame++;
    }
    sceKernelExitGame();
    return 0;
}
