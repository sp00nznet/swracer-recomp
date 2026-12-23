/*
 * wide.c - true widescreen (Hor+) for Episode I Racer.
 *
 * The game keeps its 640x480 screen, in which gpu3d draws the 3D at the
 * window's own pixels. Its camera clips and culls everything (models, the
 * track's pieces, faces) by one frustum, which sub_0048FD90 works out from the
 * screen and the field of view at the start of every frame. Here that
 * frustum's sides are moved out by as much as the window is wider than 4:3,
 * and gpu3d shows what the game then draws left of 0 and right of 640. The
 * vertical view is as it was; the HUD, the menus and the movies are placed by
 * the 640x480 screen, so they stay in its middle, unstretched.
 *
 * run_lift.py's HOOKS name the lifted function lifted_0048FD90 for this.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include "recomp_types.h"
#include "gpu3d/gpu3d.h"
#include "gpu3d/d3d6.h"

int g_wide_on = 1;                  /* the F10 menu's Widescreen; [swracer] widescreen */
void lifted_0048FD90(void);

#define F(va) (*(float*)(uintptr_t)(va))

/* rdCamera: +0 1 for a perspective, +0x3C the focal length, +0x48 its frustum:
 * +0x24 and +0x28 the left and right slopes, +0x30 the left one a pixel in,
 * +0x34 and +0x40 the left and right planes' normals. */
void sub_0048FD90(void) {
    uint32_t cam = MEM32(g_esp + 4), c;
    float w = g_wide_on ? gpu3d_wide_max() : 1;
    lifted_0048FD90();
    g_d3d6.wide = w = w < 1 ? 1 : w > 2.7f ? 2.7f : w;      /* 32:9 is 2.67 */
    if (w == 1 || !g_eax || MEM32(cam) != 1 || !(c = MEM32(cam + 0x48))) return;
    F(c + 0x24) *= w;
    F(c + 0x28) *= w;
    F(c + 0x30) *= w;
    float f = F(cam + 0x3C), half = F(c + 0x28) * f, len = sqrtf(f * f + half * half);
    F(c + 0x34) = -f / len; F(c + 0x38) = -half / len;
    F(c + 0x40) = f / len;  F(c + 0x44) = -half / len;
}
