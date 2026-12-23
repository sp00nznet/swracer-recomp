/*
 * input.c - the pad as the game's joystick, and the test driver.
 *
 * The game reads a joystick through DirectInput and maps it itself (its
 * Controls menu, control.map). native32's host joystick gives it the pad in
 * the layout its own defaults expect: X steers, Y pitches, the triggers are
 * the Z axis (throttle and brake), the right stick rolls, and the buttons are
 * controller.ini's JOY1.. (1 thrust, 2 brake, 3 boost, 4 repair). JOY13 to
 * JOY16 are its hat: camera, roll left, roll right, look back.
 *
 * --autopilot drives the player's pod by that same joystick: it reads where
 * the pod is and which way the track goes, and pushes the stick. Nothing in
 * the game is written, so a race it finishes was finished by input alone.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include "native32.h"
#include "present/present.h"

void wd_print(const char* fmt, ...);
int g_autopilot;

static const char k_controller[] =
    "; Episode I Racer's pad. The left stick steers and pitches, the right one rolls, RT and LT are\r\n"
    "; the analog throttle and brake. The rest are the game's joystick buttons (JOY1 to JOY12, and\r\n"
    "; JOY13 to JOY16 for its hat's up, left, right and down), which its own Joystick Settings map,\r\n"
    "; or keys (ENTER, ESCAPE, a letter...). NONE for nothing.\r\n"
    "a = JOY1            ; thrust, and select in the menus\r\n"
    "b = JOY2            ; brake, and back in the menus\r\n"
    "x = JOY3            ; boost\r\n"
    "y = JOY4            ; repair\r\n"
    "lb = JOY14          ; roll left (the hat)\r\n"
    "rb = JOY15          ; roll right (the hat)\r\n"
    "back = JOY16        ; look back (the hat)\r\n"
    "left_stick = SPACE  ; slide (press the stick)\r\n"
    "right_stick = JOY13 ; the next camera (the hat)\r\n"
    "start = ESCAPE      ; pause\r\n"
    "dpad_up = UPARROW\r\n"
    "dpad_down = DOWNARROW\r\n"
    "dpad_left = LEFTARROW\r\n"
    "dpad_right = RIGHTARROW\r\n";

static void pad(const present_pad* p, unsigned buttons) {
    if (g_autopilot) return;
    float ax[6] = { p->lx, p->ly, p->lt - p->rt, 0, 0, -p->rx };
    /* JOY13..16: the hat, in hundredths of a degree */
    int hat = buttons & 0x1000 ? 0 : buttons & 0x4000 ? 9000 : buttons & 0x8000 ? 18000 : buttons & 0x2000 ? 27000 : -1;
    native32_input_joy(ax, buttons & 0xFFF, hat);
}

/* ---- --autopilot ------------------------------------------------------------ */

static int rd(uint32_t va, void* out, SIZE_T n) {   /* the pod comes and goes on the game's thread */
    SIZE_T got = 0;
    return va > 0xFFFF && ReadProcessMemory(GetCurrentProcess(), (void*)(uintptr_t)va, out, n, &got) && got == n;
}
static float dot(const float* a, const float* b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

/* The player's pod: the game keeps its objects in pools (0x4BFEA8, a list of
 * them; +0 the kind, +8 how many, +0xC the size, +0x10 the first), and of the
 * pods ('Test') it is the one whose flags (+0x60) say a player drives it. */
static uint32_t player_pod(void) {
    uint32_t list = 0, pool, p[5], flags, rec;
    if (!rd(0x4BFEA8u, &list, 4)) return 0;
    for (; rd(list, &pool, 4) && pool; list += 4)
        if (rd(pool, p, sizeof p) && p[0] == 0x54657374u)
            for (uint32_t i = 0, pod = p[4]; i < p[2] && i < 64; i++, pod += p[3])
                if (rd(pod + 0x60, &flags, 4) && (flags & 0x20) && rd(pod + 0x1E70, &rec, 4) && rec) return pod;
    return 0;
}

/* The point `ahead` units along the track from the pod, by the spline the
 * game keeps the pod's place on (pod +0xAC: the spline, +0x14 its point): the
 * points are 0x54 bytes, +4 the next one's index, +0x10 its position. */
static int track_ahead(uint32_t pod, const float* pos, float ahead, float* out) {
    uint32_t mark[8], pts;
    float p[16][3], best = 1e30f, at = 0;
    int n = 0, seg = 0;
    if (!rd(pod + 0xAC, mark, sizeof mark) || !rd(mark[0] + 0xC, &pts, 4)) return 0;
    for (int i = (int)mark[4]; n < 16; n++) {
        short link[4];
        if (i < 0 || i > 4096 || !rd(pts + 0x54u * i, link, sizeof link) || !rd(pts + 0x54u * i + 0x10, p[n], 12)) return 0;
        if (!link[0]) { n++; break; }
        i = link[2];
    }
    for (int i = 0; i + 1 < n && i < 5; i++) {     /* the nearest place on the first segments */
        float d[3], w[3], t, e[3];
        for (int k = 0; k < 3; k++) d[k] = p[i + 1][k] - p[i][k], w[k] = pos[k] - p[i][k];
        t = dot(w, d) / (dot(d, d) + 1e-6f);
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        for (int k = 0; k < 3; k++) e[k] = w[k] - t * d[k];
        if (dot(e, e) < best) best = dot(e, e), seg = i, at = t;
    }
    for (int i = seg; i + 1 < n; i++) {
        float d[3], len;
        for (int k = 0; k < 3; k++) d[k] = p[i + 1][k] - p[i][k];
        len = sqrtf(dot(d, d)) + 1e-6f;
        float left = len * (1 - at);
        if (ahead <= left || i + 2 >= n) {
            float t = at + ahead / len;
            if (t > 1) t = 1;
            for (int k = 0; k < 3; k++) out[k] = p[i][k] + t * d[k];
            return 1;
        }
        ahead -= left; at = 0;
    }
    return 0;
}

static DWORD WINAPI autopilot(LPVOID unused) {
    DWORD t0 = GetTickCount(), said = 0;
    int laps = -1;
    (void)unused;
    for (;; Sleep(10)) {
        uint32_t rec = 0, pod = player_pod();
        float f[16], up[3], speed, to[3], ax[6] = { 0 }, cross[3], angle = 0;
        int lap = 0, ok;
        unsigned btn = 0;
        ok = pod && rd(pod + 0x20, f, 64) && rd(pod + 0x194, up, 12) && rd(pod + 0x1A0, &speed, 4);
        if (!ok) { native32_input_joy(ax, 0, -1); continue; }
        rd(pod + 0x1E70, &rec, 4);      /* the player's race record */
        rd(rec + 0x78, &lap, 4);
        /* the pod's matrix */
        const float *fwd = f + 4, *pos = f + 12;
        if (track_ahead(pod, pos, 150 + speed * 0.5f, to)) {
            for (int k = 0; k < 3; k++) to[k] -= pos[k];
            cross[0] = fwd[1] * to[2] - fwd[2] * to[1];
            cross[1] = fwd[2] * to[0] - fwd[0] * to[2];
            cross[2] = fwd[0] * to[1] - fwd[1] * to[0];
            angle = atan2f(dot(cross, up), dot(fwd, to));   /* > 0: the track goes right */
            ax[0] = (angle > 0 ? 1 : -1) * sqrtf(fminf(1, fabsf(angle) / 0.5f));   /* the game squares the stick */
            btn = fabsf(angle) > 0.8f && speed > 200 ? 2 : 1;                    /* brake into a hairpin, else thrust */
        }
        native32_input_joy(ax, btn, -1);
        DWORD now = GetTickCount() - t0;
        if (lap != laps || now - said > 2000) {
            wd_print("[autopilot] %.1f s: lap %d, speed %.0f, at %.0f,%.0f,%.0f, track %+.2f rad, stick %+.2f\n",
                     now / 1000.0, lap, speed, pos[0], pos[1], pos[2], angle, ax[0]);
            laps = lap; said = now;
        }
    }
}

/* Before the game starts DirectInput. */
void input_start(int plain) {
    if (plain && !g_autopilot) return;
    native32_input_joystick("Xbox controller");
    if (g_autopilot) CloseHandle(CreateThread(NULL, 0, autopilot, NULL, 0, NULL));
    if (plain) return;
    present_pad_joystick = pad;
    present_pad_sendinput = 1;
    present_pad_keys(k_controller);
}
