/*
 * sound.c - --wav FILE: what the game plays through DirectSound, mixed into
 * a WAV, so a muted run (PCRECOMP_MUTE mutes the audio session, not the
 * game's buffers) can prove its sound.
 *
 * a3dapi.dll, on a card that is not Aureal's, lets DirectSound mix: each effect is a
 * secondary buffer it fills and Plays. So the tap is a mixer of its own: at
 * each Play the buffer's samples (as they are then) are mixed into a 22050 Hz mono
 * timeline at the moment of the Play, at the buffer's volume. A looping
 * buffer counts once, and what is written into it while it loops (Smush
 * streams the movies' sound so) is mixed in as it is written: enough to hear
 * which sounds played when, not a recording. The file is written again every few seconds, since the
 * run is stopped from outside.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmreg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "native32.h"

#define RATE 22050
#define SECONDS 900                      /* ponytail: a fixed timeline, longer runs are cut */
static int32_t* g_mix;
static long g_end;                       /* samples of the timeline used */
static DWORD g_t0;
static char g_path[MAX_PATH];
static long g_plays;
static CRITICAL_SECTION g_lock;

typedef HRESULT (WINAPI *create_t)(const GUID*, void**, void*);
typedef HRESULT (WINAPI *csb_t)(void*, const void*, void**, void*);
typedef HRESULT (WINAPI *play_t)(void*, DWORD, DWORD, DWORD);
typedef HRESULT (WINAPI *getfmt_t)(void*, WAVEFORMATEX*, DWORD, DWORD*);
typedef HRESULT (WINAPI *getvol_t)(void*, LONG*);
typedef HRESULT (WINAPI *lock_t)(void*, DWORD, DWORD, void**, DWORD*, void**, DWORD*, DWORD);
typedef HRESULT (WINAPI *unlock_t)(void*, void*, DWORD, void*, DWORD);
static csb_t g_csb;
static struct { void** vt; play_t real; unlock_t unlock; } g_play[4];   /* each buffer class's vtable */

static void* vt_hook(void** vt, int i, void* fn) {
    DWORD old;
    void* was = vt[i];
    VirtualProtect(&vt[i], sizeof(void*), PAGE_READWRITE, &old);
    vt[i] = fn;
    VirtualProtect(&vt[i], sizeof(void*), old, &old);
    return was;
}
#define VT(b, i) ((*(void***)(b))[i])

/* `bytes` of buffer b's samples, at this moment of the timeline. */
static void mix(void* b, const void* data, DWORD bytes) {
    WAVEFORMATEX f;
    DWORD got;
    LONG vol = 0;
    if (((getfmt_t)VT(b, 5))(b, &f, sizeof f, &got) != S_OK || f.wFormatTag != WAVE_FORMAT_PCM ||
        (f.wBitsPerSample != 8 && f.wBitsPerSample != 16) || !f.nChannels || !f.nSamplesPerSec) return;
    ((getvol_t)VT(b, 6))(b, &vol);           /* hundredths of a dB, 0 loudest */
    double gain = pow(10.0, vol / 2000.0);
    int frame = f.nChannels * f.wBitsPerSample / 8;
    long frames = (long)(bytes / frame), at = (long)((GetTickCount() - g_t0) * (RATE / 1000.0));
    long out = (long)((double)frames * RATE / f.nSamplesPerSec);
    EnterCriticalSection(&g_lock);
    for (long i = 0; i < out && at + i < (long)RATE * SECONDS; i++) {
        const uint8_t* s = (const uint8_t*)data + (long)((double)i * f.nSamplesPerSec / RATE) * frame;
        int v = f.wBitsPerSample == 16 ? *(const int16_t*)s : (s[0] - 128) * 256;   /* the first channel */
        g_mix[at + i] += (int32_t)(v * gain);
    }
    if (at + out > g_end) g_end = at + out < (long)RATE * SECONDS ? at + out : (long)RATE * SECONDS;
    g_plays++;
    LeaveCriticalSection(&g_lock);
}

static int class_of(void* b) {
    for (int i = 0; i < 4; i++) if (g_play[i].vt == *(void***)b) return i;
    return 0;                                /* not reached: only hooked classes call */
}

static HRESULT WINAPI hook_Unlock(void* b, void* p1, DWORD n1, void* p2, DWORD n2) {
    DWORD st = 0;
    if (((HRESULT (WINAPI*)(void*, DWORD*))VT(b, 9))(b, &st) == S_OK && (st & 4 /* DSBSTATUS_LOOPING */)) {
        if (n1) mix(b, p1, n1);
        if (p2 && n2) mix(b, p2, n2);        /* ponytail: on top of p1's start, not after it */
    }
    return g_play[class_of(b)].unlock(b, p1, n1, p2, n2);
}

static HRESULT WINAPI hook_Play(void* b, DWORD r1, DWORD prio, DWORD flags) {
    int k = class_of(b);
    void *p1 = NULL, *p2 = NULL;
    DWORD n1 = 0, n2 = 0;
    if (((lock_t)VT(b, 11))(b, 0, 0, &p1, &n1, &p2, &n2, 2 /* DSBLOCK_ENTIREBUFFER */) == S_OK) {
        mix(b, p1, n1);
        g_play[k].unlock(b, p1, n1, p2, n2);
    }
    return g_play[k].real(b, r1, prio, flags);
}

static void hook_buffer(void* b) {
    for (int i = 0; i < 4; i++) {
        if (g_play[i].vt == *(void***)b) return;
        if (!g_play[i].vt) {
            g_play[i].vt = *(void***)b;
            g_play[i].real = (play_t)vt_hook(g_play[i].vt, 12, (void*)hook_Play);
            g_play[i].unlock = (unlock_t)vt_hook(g_play[i].vt, 19, (void*)hook_Unlock);
            return;
        }
    }
}

static HRESULT WINAPI hook_CreateSoundBuffer(void* ds, const void* desc, void** out, void* outer) {
    HRESULT r = g_csb(ds, desc, out, outer);
    if (r == S_OK && *out) hook_buffer(*out);
    return r;
}

static void write_wav(void) {
    FILE* f = fopen(g_path, "wb");
    if (!f) return;
    EnterCriticalSection(&g_lock);
    DWORD data = (DWORD)g_end * 2, riff = 36 + data, fsize = 16;
    WAVEFORMATEX w = { WAVE_FORMAT_PCM, 1, RATE, RATE * 2, 2, 16, 0 };
    fwrite("RIFF", 1, 4, f), fwrite(&riff, 4, 1, f), fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fsize, 4, 1, f), fwrite(&w, 16, 1, f), fwrite("data", 1, 4, f), fwrite(&data, 4, 1, f);
    for (long i = 0; i < g_end; i++) {
        int32_t v = g_mix[i];
        int16_t s = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        fwrite(&s, 2, 1, f);
    }
    LeaveCriticalSection(&g_lock);
    fclose(f);
}

static DWORD WINAPI writer(LPVOID unused) {
    long said = -1;
    (void)unused;
    for (;;) {
        Sleep(5000);
        if (g_plays != said) write_wav(), said = g_plays;
    }
}

void sound_ds(void* ds);
/* Smush.dll's DirectSoundCreate (DSOUND.dll #1), for the movies' sound. */
void shim_DirectSoundCreate(void) {
    static create_t real;
    uint32_t a0 = MEM32(g_esp + 4), a1 = MEM32(g_esp + 8), a2 = MEM32(g_esp + 12);
    void** out = (void**)(uintptr_t)a1;
    if (!real) real = (create_t)GetProcAddress(LoadLibraryA("dsound.dll"), "DirectSoundCreate");
    g_eax = (uint32_t)real((const GUID*)(uintptr_t)a0, out, (void*)(uintptr_t)a2);
    if (g_eax == S_OK) sound_ds(*out);
    g_esp += 4 + 12;
}

/* An IDirectSound however it was made: a3dapi.dll makes its own with
 * CoCreateInstance(CLSID_DirectSound) and Initialize (host.c). */
void sound_ds(void* ds) {
    if (g_mix && ds && !g_csb) g_csb = (csb_t)vt_hook(*(void***)ds, 3, (void*)hook_CreateSoundBuffer);
}

/* --wav FILE */
void sound_tap(const char* path) {
    GetFullPathNameA(path, MAX_PATH, g_path, NULL);
    g_mix = (int32_t*)calloc((size_t)RATE * SECONDS, sizeof *g_mix);
    InitializeCriticalSection(&g_lock);
    g_t0 = GetTickCount();
    CloseHandle(CreateThread(NULL, 0, writer, NULL, 0, NULL));
    fprintf(stderr, "[sound] the tap: %s\n", g_path);
}
