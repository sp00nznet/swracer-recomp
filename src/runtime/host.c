/*
 * Star Wars Episode I: Racer - static recompilation host.
 *
 * A 32-bit host on pcrecomp's runtime/native32 (the native bridge, callbacks
 * and the machine lock; see its header). The lifted SWEP1RCR.EXE calls the
 * real DirectDraw, DirectInput and DirectSound through the bridge, and its
 * Direct3D goes to pcrecomp's gpu3d/d3d6 on Direct3D 11. What is here is only
 * what is specific to this game: the guest image, its folders, the settings
 * its installer wrote, scripted input, frame grabs and the fault report. It
 * started as the Recoil host.
 *
 * game\ is the disc: game\gnome holds SWEP1RCR.EXE and data\, and "CD Path"
 * is game\ itself, so the game finds its movies and its CD where it looks.
 *
 * Linked at /BASE:0x60000000 (CMakeLists.txt) so 0x00400000-0x00ED0000 is
 * free when main() maps the image, which has no relocations.
 */
#define WIN32_LEAN_AND_MEAN
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <stdio.h>
#include <tlhelp32.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <io.h>

#include "native32.h"
#include "recomp_trace.h"
#include "gpu3d/gpu3d.h"
#include "gpu3d/d3d6.h"
#include "present/present.h"

#define RACER_BASE 0x00400000u
#define A3D_BASE   0x22000000u

/* The game's modules, each rebased and lifted (tools/catalog.py's MODULES). */
static native32_module_t g_mods[] = {
    { "SWEP1RCR.EXE", RACER_BASE },
    { "Smush.dll",    0x20000000u },        /* the movies (LucasArts) */
    { "IFORCE2.dll",  0x21000000u },        /* force feedback effects (Immersion) */
    { "a3dapi.dll",   A3D_BASE },           /* the sound (Aureal A3D 2.0) */
};
static const uint32_t g_span[] = { 0xAD0000, 0x54000, 0x17000, 0x4A000 };   /* each SizeOfImage */
#define NMODS ((int)(sizeof g_mods / sizeof g_mods[0]))

extern int g_autopilot;            /* input.c */
void input_start(int classic);

static DWORD g_watchdog_s;
static uint32_t g_peek[16];        /* --peek VA: guest words the watchdog prints */
static int g_peek_n;
static HANDLE g_wd_err;            /* stderr's handle, for the watchdog */

/* Log lines go straight to the handle, not through the CRT's
 * stderr: the stuck thread may hold its lock. */
void wd_print(const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    int n = _vsnprintf(buf, sizeof buf - 1, fmt, ap);
    va_end(ap);
    DWORD w;
    if (n < 0) n = sizeof buf - 1;
    WriteFile(g_wd_err, buf, (DWORD)n, &w, NULL);
}

static int   g_headless;                    /* the --headless child: on a desktop of its own */
static char  g_disc[MAX_PATH];              /* the disc folder (it holds gnome\), no trailing '\' */
static char  g_game[MAX_PATH];              /* its gnome\, with a trailing '\' */
static char  g_guest_exe[MAX_PATH], g_guest_cmdline[MAX_PATH + 3];

#define ARG(n) MEM32(g_esp + 4 + 4 * (n))
#define RET(v, nargs) do { g_eax = (uint32_t)(v); g_esp += 4 + 4 * (nargs); } while (0)

/* ------------------------------------------------------------- the guest */

static void shim_GetCommandLineA(void) { RET((uintptr_t)g_guest_cmdline, 0); }

static void shim_ExitProcess(void) {
    fprintf(stderr, "[exit] ExitProcess(%u)\n", ARG(0));
    fflush(stderr);
    ExitProcess(ARG(0));
}

/* The CD check: "CD Path" (HKLM, written by the installer) must be a CD-ROM
 * drive labelled racer100_0 that holds Gnome\Data\Anims\PlanetG.znm at its
 * right size. The path is the player's own disc folder (tools/gamefiles.py),
 * which answers as the disc it came from; the files are checked for real. */
static void shim_GetDriveTypeA(void) {
    const char* root = (const char*)(uintptr_t)ARG(0);
    RET(root && !_stricmp(root, g_disc) ? DRIVE_CDROM : GetDriveTypeA(root), 1);
}
static void shim_GetVolumeInformationA(void) {
    const char* root = (const char*)(uintptr_t)ARG(0);
    char* label = (char*)(uintptr_t)ARG(1);
    if (root && !_stricmp(root, g_disc)) {
        if (label && ARG(2)) lstrcpynA(label, "racer100_0", (int)ARG(2));
        RET(TRUE, 8);
        return;
    }
    RET(GetVolumeInformationA(root, label, ARG(2), (DWORD*)(uintptr_t)ARG(3), (DWORD*)(uintptr_t)ARG(4),
                              (DWORD*)(uintptr_t)ARG(5), (char*)(uintptr_t)ARG(6), ARG(7)), 8);
}

/* Modal boxes are logged (nobody answers one on a hidden desktop) and take
 * their safe button: Cancel where there is one. */
static void shim_MessageBoxA(void) {
    const char *t = (const char*)(uintptr_t)ARG(1), *c = (const char*)(uintptr_t)ARG(2);
    uint32_t type = ARG(3);
    fprintf(stderr, "[box] %s: %s (type 0x%X) from sub_%08X\n", c ? c : "", t ? t : "", type, g_cur_func);
    if (!g_headless) { RET(MessageBoxA((HWND)(uintptr_t)ARG(0), t, c, type), 4); return; }
    RET((type & 15) == MB_OK ? IDOK : (type & 15) == MB_YESNO ? IDNO : IDCANCEL, 4);
}

/* The disc is read-only, and the CD check counts on it (it opens a file there
 * for writing): so is the disc folder, by its full path. The installed copy's
 * own files (.\data\...) are opened relative and stay writable. Failed opens
 * are logged: missing game data shows up as a null deref much later. */
static void shim_CreateFileA(void) {
    const char* n = (const char*)(uintptr_t)ARG(0);
    size_t d = strlen(g_disc);
    if (n && !_strnicmp(n, g_disc, d) && n[d] == '\\' && (ARG(1) & GENERIC_WRITE)) {
        SetLastError(ERROR_WRITE_PROTECT);
        RET((uintptr_t)INVALID_HANDLE_VALUE, 7);
        return;
    }
    HANDLE h = CreateFileA(n, ARG(1), ARG(2), (void*)(uintptr_t)ARG(3), ARG(4), ARG(5), (HANDLE)(uintptr_t)ARG(6));
    /* The game hides its save (tgfd.dat), then writes it anew. Windows 98 let it;
     * NT refuses to make a hidden file again unless asked for a hidden one. */
    DWORD at;
    if (h == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED && ARG(4) == CREATE_ALWAYS &&
        (at = GetFileAttributesA(n)) != INVALID_FILE_ATTRIBUTES && at & FILE_ATTRIBUTE_HIDDEN)
        h = CreateFileA(n, ARG(1), ARG(2), (void*)(uintptr_t)ARG(3), ARG(4), ARG(5) | (at & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)),
                        (HANDLE)(uintptr_t)ARG(6));
    if (h == INVALID_HANDLE_VALUE) fprintf(stderr, "[open-miss] CreateFileA %s (%lu)\n", n, GetLastError());
    RET((uintptr_t)h, 7);
}

/* DirectDrawCreate through native32's own (which fixes up the objects), then
 * pcrecomp's d3d6: the engine's IDirectDraw4 and IDirect3D3 are drawn by
 * gpu3d on Direct3D 11, its 640x480x16 full screen kept in the window. */
static void shim_DirectDrawCreate(void) {
    uint32_t out = ARG(1);
    native32_shim("DirectDrawCreate")();
    if (!g_eax && out && MEM32(out)) d3d6_attach((void*)(uintptr_t)MEM32(out));
}

/* ---- the window: pcrecomp's presenter ------------------------------------
 * d3d6 keeps the game's full screen in its own window (d3d6_window, from its
 * SetCooperativeLevel). At the game's next PeekMessage, on its thread, the
 * window goes to present_attach: resizable, F10's menu, F11 and Alt+Enter,
 * its place and size in swracer.ini. gpu3d draws into it at its size, and
 * ours, under the presenter's procedure, tells d3d6 when the size changed.
 * --ddraw leaves the window as the game made it (MechWarrior 3's host). */
extern int g_wide_on;               /* wide.c */
static int g_size_w, g_size_h;      /* --size */
enum { ID_WIDE = 1 };
static void menu(void* m) { AppendMenuA((HMENU)m, MF_STRING | (g_wide_on ? MF_CHECKED : 0), ID_WIDE, "Widescreen (a wider view)"); }
static void command(int id) {
    if (id == ID_WIDE) present_ini_set_int(present_title.section, "widescreen", g_wide_on ^= 1);
}
present_hooks present_title = { .name = "Star Wars Episode I: Racer", .section = "swracer", .menu = menu, .command = command };
static WNDPROC g_game_proc;
static int g_classic, g_ddraw;      /* --classic, --ddraw */
static LRESULT CALLBACK host_wndproc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    if ((m == WM_SIZE && wp != SIZE_MINIMIZED) ||
        (m == WM_WINDOWPOSCHANGED && !(((WINDOWPOS*)lp)->flags & SWP_NOSIZE) && !IsIconic(h)))
        d3d6_resized();
    if (m == WM_ERASEBKGND) return 1;   /* the swap chain covers it */
    return CallWindowProcA(g_game_proc, h, m, wp, lp);
}
static void attach_window(void) {
    static int done;
    HWND w = (HWND)d3d6_window();
    if (done || !w || g_ddraw) return;
    done = 1;
    RECT wa, r;   /* the first size: 16:9 at 80% of the work area's width (then the ini's) */
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &wa, 0);
    int cw = min((wa.right - wa.left) * 80 / 100, (wa.bottom - wa.top) * 85 / 100 * 16 / 9);
    if (g_classic) SetRect(&r, 0, 0, 640, 480);
    else SetRect(&r, 0, 0, cw, cw * 9 / 16);
    SetWindowPos(w, HWND_NOTOPMOST, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE);
    g_game_proc = (WNDPROC)SetWindowLongPtrA(w, GWLP_WNDPROC, (LONG_PTR)host_wndproc);
    present_attach(w);
    if (g_size_w) present_resize(g_size_w, g_size_h);
    g_gpu3d.vsync = g_present.vsync;
    GetClientRect(w, &r);
    fprintf(stderr, "[host] the window: %dx%d (F10 settings, F11 fullscreen)\n", (int)r.right, (int)r.bottom);
}
static void shim_PeekMessageA(void) {
    attach_window();
    BOOL got = PeekMessageA((LPMSG)(uintptr_t)ARG(0), (HWND)(uintptr_t)ARG(1), ARG(2), ARG(3), ARG(4));
    /* Behind another window the game pauses (its frame function becomes an
     * empty one), and this loop would keep a core busy. */
    if (!got && MEM32(0x4B7A20) == 0x423CB0) Sleep(10);
    RET(got, 5);
}

/* A movie's frame, shown by Smush's callback: the game reads no messages while
 * one plays, and today's Windows calls such a window "Not Responding" and
 * covers it. They are read here, so F10, F11 and moving the window work. */
void lifted_00425070(void);
void sub_00425070(void) {
    MSG m;
    for (int i = 0; i < 64 && PeekMessageA(&m, NULL, 0, 0, PM_NOREMOVE) && m.message != WM_QUIT; i++) {
        PeekMessageA(&m, NULL, 0, 0, PM_REMOVE);
        TranslateMessage(&m);
        DispatchMessageA(&m);
    }
    lifted_00425070();
}

/* The menus' cursor is the screen's cursor, which on a 640x480 screen was the
 * game's own place: here it goes through the 4:3 picture in the window. */
static POINT g_cursor;                  /* behind other windows and headless: where the game or --click put it */
static int picture(RECT* r) {
    HWND w = (HWND)d3d6_window();
    if (g_ddraw || !w || !GetClientRect(w, r) || r->right <= 0 || r->bottom <= 0) return 0;
    int cw = r->right, ch = r->bottom, pw = min(cw, ch * 4 / 3), ph = min(ch, cw * 3 / 4);
    SetRect(r, (cw - pw) / 2, (ch - ph) / 2, (cw + pw) / 2, (ch + ph) / 2);
    MapWindowPoints(w, NULL, (POINT*)r, 2);
    return r->right > r->left && r->bottom > r->top;
}
static int in_front(void) { return !g_headless && GetForegroundWindow() == (HWND)d3d6_window(); }
static BOOL cursor_get(POINT* p) {
    RECT r;
    if (!picture(&r)) return GetCursorPos(p);
    if (in_front() && GetCursorPos(p)) {
        g_cursor.x = max(0, min(639, (p->x - r.left) * 640 / (r.right - r.left)));
        g_cursor.y = max(0, min(479, (p->y - r.top) * 480 / (r.bottom - r.top)));
    }
    *p = g_cursor;
    return TRUE;
}
static BOOL cursor_set(int x, int y) {
    RECT r;
    if (!picture(&r)) return SetCursorPos(x, y);
    g_cursor.x = x, g_cursor.y = y;
    if (in_front())                     /* else the cursor on the screen is the user's */
        SetCursorPos(r.left + (x * 2 + 1) * (r.right - r.left) / 1280, r.top + (y * 2 + 1) * (r.bottom - r.top) / 960);
    return TRUE;
}
static void shim_GetCursorPos(void) { RET(cursor_get((POINT*)(uintptr_t)ARG(0)), 1); }
static void shim_SetCursorPos(void) { RET(cursor_set((int)ARG(0), (int)ARG(1)), 2); }

void shim_DirectSoundCreate(void);   /* sound.c: --wav */
void sound_tap(const char* path);
void sound_ds(void* ds);

/* The game's sound is all Aureal A3D 2.0, whose a3dapi.dll (on the disc, with
 * its own DirectSound mixing for other cards) the installer registered as a
 * COM server. Nothing is registered here: its class comes straight from the
 * lifted DLL. */
static HRESULT WINAPI tap_CoCreateInstance(const CLSID* c, LPUNKNOWN outer, DWORD ctx, const IID* iid, void** out) {
    static const GUID clsid_ds = { 0x47D4D946, 0x62E8, 0x11CF, { 0x93, 0xBC, 0x44, 0x45, 0x53, 0x54, 0x00, 0x00 } };
    HRESULT hr = CoCreateInstance(c, outer, ctx, iid, out);
    if (hr == S_OK && !memcmp(c, &clsid_ds, sizeof(GUID))) sound_ds(*out);
    return hr;
}
static HRESULT a3d_create(const CLSID* c, LPUNKNOWN outer, const IID* iid, void** out) {
    IClassFactory* f = NULL;
    if (!native32_attach(A3D_BASE)) return REGDB_E_CLASSNOTREG;
    /* A guest address called as native code: native32's callback trampoline runs its lift. */
    HRESULT (WINAPI *get)(const CLSID*, const IID*, void**) =
        (HRESULT (WINAPI*)(const CLSID*, const IID*, void**))(uintptr_t)native32_export(A3D_BASE, "DllGetClassObject");
    HRESULT hr = get(c, &IID_IClassFactory, (void**)&f);
    if (hr == S_OK) {
        hr = IClassFactory_CreateInstance(f, outer, iid, out);
        IClassFactory_Release(f);
    }
    fprintf(stderr, "[a3d] a3dapi.dll's class object: %08lX\n", hr);
    return hr;
}
/* A3D starts its splash screen program; it is not on the disc. */
static void shim_WinExec(void) {
    fprintf(stderr, "[a3d] WinExec(%s) not run\n", (const char*)(uintptr_t)ARG(0));
    RET(ERROR_FILE_NOT_FOUND, 2);
}
static void shim_CoCreateInstance(void) {
    static const GUID clsid_a3d = { 0x92FA2C24, 0x253C, 0x11D2, { 0x90, 0xFB, 0x00, 0x60, 0x08, 0xA1, 0xF4, 0x41 } };
    const CLSID* c = (const CLSID*)(uintptr_t)ARG(0);
    LPUNKNOWN outer = (LPUNKNOWN)(uintptr_t)ARG(1);
    const IID* iid = (const IID*)(uintptr_t)ARG(3);
    void** out = (void**)(uintptr_t)ARG(4);
    RET(!memcmp(c, &clsid_a3d, sizeof(GUID)) ? a3d_create(c, outer, iid, out) : tap_CoCreateInstance(c, outer, ARG(2), iid, out), 5);
}

/* The settings live in HKLM\Software\LucasArts Entertainment Company LLC\
 * Star Wars: Episode I Racer\v1.0, which the installer writes. native32's
 * private registry (reg32) holds that key in swracer.reg beside the program,
 * written here on the first run with the installer's values; "CD Path"
 * follows --game on every run. Nothing of the user's registry is touched. */
#define RACER_KEY "HKEY_LOCAL_MACHINE\\Software\\LucasArts Entertainment Company LLC\\Star Wars: Episode I Racer\\v1.0"
static char g_set[16][96];
static int g_nset;
static void esc(FILE* f, const char* s) { for (; *s; s++) { if (*s == '\\' || *s == '"') fputc('\\', f); fputc(*s, f); } }
static int registry(const char* file) {
    static char keep[256][512];
    int n = 0;
    FILE* f = fopen(file, "r");
    if (f) {        /* the game's own values, less the paths and what --set names */
        for (int ours = 0; n < 256 && fgets(keep[n], sizeof keep[n], f); ) {
            if (keep[n][0] == '[') ours = strstr(keep[n], "v1.0]") != NULL;
            if (!ours) continue;
            int drop = keep[n][0] != '"' || !strncmp(keep[n], "\"CD Path\"", 9) || !strncmp(keep[n], "\"Install Path\"", 14);
            for (int i = 0; i < g_nset; i++) {
                size_t k = strcspn(g_set[i], "=");
                if (keep[n][0] == '"' && !_strnicmp(keep[n] + 1, g_set[i], k) && keep[n][k + 1] == '"') drop = 1;
            }
            if (!drop) n++;
        }
        fclose(f);
    }
    if (!(f = fopen(file, "w"))) return 0;
    fprintf(f, "REGEDIT4\n\n[" RACER_KEY "]\n");
    fprintf(f, "\"CD Path\"=\""); esc(f, g_disc); fprintf(f, "\"\n");
    fprintf(f, "\"Install Path\"=\""); esc(f, g_disc); fprintf(f, "\\\\gnome\"\n");
    for (int i = 0; i < n; i++) fputs(keep[i], f);
    for (int i = 0; i < g_nset; i++) {
        char* eq = strchr(g_set[i], '=');
        if (eq) fprintf(f, "\"%.*s\"=dword:%08lx\n", (int)(eq - g_set[i]), g_set[i], strtoul(eq + 1, NULL, 0));
    }
    /* A3D's settings: private too, and empty (its defaults). */
    fprintf(f, "\n[HKEY_LOCAL_MACHINE\\Software\\Aureal]\n\n[HKEY_CURRENT_USER\\Software\\Aureal]\n");
    fclose(f);
    return native32_registry(file);
}

static native32_shim_t g_shims[] = {
    { "PeekMessageA", shim_PeekMessageA },
    { "GetCursorPos", shim_GetCursorPos },
    { "SetCursorPos", shim_SetCursorPos },
    { "CoCreateInstance", shim_CoCreateInstance },
    { "DSOUND.dll#1", shim_DirectSoundCreate },
    { "WinExec", shim_WinExec },
    { "DirectDrawCreate", shim_DirectDrawCreate },
    { "GetDriveTypeA", shim_GetDriveTypeA },
    { "GetVolumeInformationA", shim_GetVolumeInformationA },
    { "MessageBoxA", shim_MessageBoxA },
    { "CreateFileA", shim_CreateFileA },
    { "GetCommandLineA", shim_GetCommandLineA },
    { "ExitProcess", shim_ExitProcess },
};

/* ---- --shot S FILE: the frames the game presents --------------------------
 * Taken from the surface the game flips or blits to the primary
 * (native32_on_present): on the private desktop of --headless a GDI copy of
 * the window is black. The Earth Siege 2 host's grab. */
static DWORD g_shot_s[32];
static char g_shot_file[32][MAX_PATH];
static int g_shots;
static volatile LONG g_shot_due = -1;

static void write_bmp(const char* file, int w, int h, const uint8_t* bgr, DWORD stride) {
    BITMAPINFOHEADER bh = { sizeof bh, w, h, 1, 24, BI_RGB };
    BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof bh + stride * h, 0, 0, sizeof fh + sizeof bh };
    FILE* f = fopen(file, "wb");
    if (!f) return;
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&bh, sizeof bh, 1, f);
    fwrite(bgr, stride * h, 1, f);
    fclose(f);
    wd_print("[shot] %dx%d -> %s\n", w, h, file);
}

static void on_present(void* surf, int version) {
    static unsigned frames;
    if (++frames == 1 || (frames & 1023) == 0) wd_print("[present] frame %u (v%d)\n", frames, version);
    LONG due = g_shot_due;
    if (due < 0) return;
    typedef HRESULT (WINAPI *lock_t)(void*, RECT*, void*, DWORD, HANDLE);
    typedef HRESULT (WINAPI *unlock_t)(void*, void*);
    void** vt = *(void***)surf;
    uint8_t d[0x7C] = { 0 };                    /* DDSURFACEDESC (0x6C) or DDSURFACEDESC2 (0x7C) */
    *(DWORD*)d = version == 1 ? 0x6C : 0x7C;
    if (((lock_t)vt[25])(surf, NULL, d, 1 /* DDLOCK_WAIT */, NULL)) return;
    int w = *(int*)(d + 0x0C), h = *(int*)(d + 0x08), pitch = *(int*)(d + 0x10);
    int bits = (int)*(uint32_t*)(d + 0x54);
    uint32_t rmask = *(uint32_t*)(d + 0x58);
    const uint8_t* src = *(const uint8_t**)(d + 0x24);
    DWORD stride = (w * 3 + 3) & ~3u;
    uint8_t* out = (uint8_t*)calloc(stride, h);
    for (int y = 0; out && y < h; y++)
        for (int x = 0; x < w; x++) {
            uint8_t* o = out + (h - 1 - y) * stride + x * 3;
            if (bits == 16) {
                uint16_t p = ((const uint16_t*)(src + y * pitch))[x];
                int r5 = rmask == 0x7C00 ? (p >> 10) & 31 : p >> 11;
                int g = rmask == 0x7C00 ? ((p >> 5) & 31) << 3 : ((p >> 5) & 63) << 2;
                o[0] = (uint8_t)((p & 31) << 3); o[1] = (uint8_t)g; o[2] = (uint8_t)(r5 << 3);
            } else if (bits == 32) {
                memcpy(o, src + y * pitch + x * 4, 3);
            }
        }
    ((unlock_t)vt[32])(surf, NULL);
    if (out) write_bmp(g_shot_file[due], w, h, out, stride);
    free(out);
    InterlockedExchange(&g_shot_due, -1);
}

static DWORD WINAPI shot_thread(LPVOID unused) {
    (void)unused;
    DWORD t0 = GetTickCount();
    wd_print("[shot] thread up, %d due\n", g_shots);
    for (int i = 0; i < g_shots; i++) {
        DWORD at = t0 + g_shot_s[i], now = GetTickCount();
        if (at > now) Sleep(at - now);
        if (gpu3d_ready() && d3d6_frames()) {      /* the frame gpu3d drew */
            wd_print("[shot] %s (%ld frames)\n", g_shot_file[i], d3d6_frames());
            gpu3d_shot(g_shot_file[i]);
            continue;
        }
        InterlockedExchange(&g_shot_due, i);
        for (int k = 0; k < 150 && g_shot_due >= 0; k++) Sleep(20);
        if (InterlockedExchange(&g_shot_due, -1) >= 0) {
            /* Never a GDI copy: under --headless that reads the user's real screen. */
            wd_print("[shot] %s: no frame presented in 3 s\n", g_shot_file[i]);
        }
    }
    return 0;
}

/* ---- scripted input: --key DIK@S[+MS], --click X,Y@S, --activate S --------
 * Keys go to native32's synthetic DirectInput keyboard (the game polls it)
 * and as WM_KEYDOWN/UP to its window. Posted, never SendInput: under
 * --headless the window is on a desktop of its own. Each key runs on a thread
 * of its own, so a turn can be held over the throttle. Times count from
 * entering the game. */
enum { IN_KEY, IN_CLICK, IN_ACTIVATE };
static struct { DWORD at, hold; int kind, dik, x, y; } g_input[128];
static int g_ninput;

static BOOL CALLBACK find_window(HWND w, LPARAM out) {
    DWORD pid;
    GetWindowThreadProcessId(w, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(w)) { *(HWND*)out = w; return FALSE; }
    return TRUE;
}

static HWND game_window(void) {
    HWND w = FindWindowA("wKernelJones3D", NULL);
    if (!w) EnumWindows(find_window, (LPARAM)&w);
    return w;
}

static DWORD WINAPI input_thread(LPVOID which) {
    int i = (int)(intptr_t)which;
    DWORD t0 = GetTickCount();
    Sleep(g_input[i].at);
    HWND w = game_window();
    if (g_input[i].kind == IN_KEY) {
        int dik = g_input[i].dik;
        UINT vk = MapVirtualKeyA(dik & 0x7F, MAPVK_VSC_TO_VK);
        LPARAM lp = 1 | ((LPARAM)(dik & 0x7F) << 16) | (dik & 0x80 ? 1 << 24 : 0);
        if (dik == 0xC8) vk = VK_UP; else if (dik == 0xD0) vk = VK_DOWN;
        else if (dik == 0xCB) vk = VK_LEFT; else if (dik == 0xCD) vk = VK_RIGHT;
        native32_input_key(dik, 1);
        if (w) PostMessageA(w, WM_KEYDOWN, vk, lp);
        Sleep(g_input[i].hold);
        native32_input_key(dik, 0);
        if (w) PostMessageA(w, WM_KEYUP, vk, lp | 0xC0000000);
        wd_print("[key] DIK 0x%02X held %lu ms at %lu ms\n", dik, g_input[i].hold, g_input[i].at);
    } else if (!w) {
        wd_print("[input] no window at %lu ms\n", GetTickCount() - t0);
    } else if (g_input[i].kind == IN_ACTIVATE) {
        ShowWindow(w, SW_RESTORE);
        SetForegroundWindow(w);
        PostMessageA(w, WM_ACTIVATEAPP, TRUE, 0);
        PostMessageA(w, WM_ACTIVATE, WA_ACTIVE, 0);
        wd_print("[activate] %p at %lu ms\n", (void*)w, GetTickCount() - t0);
    } else {
        LPARAM xy = MAKELPARAM(g_input[i].x, g_input[i].y);
        cursor_set(g_input[i].x, g_input[i].y);
        Sleep(200);
        PostMessageA(w, WM_MOUSEMOVE, 0, xy);
        Sleep(100);
        native32_input_button(0, 1);
        PostMessageA(w, WM_LBUTTONDOWN, MK_LBUTTON, xy);
        Sleep(100);
        native32_input_button(0, 0);
        PostMessageA(w, WM_LBUTTONUP, 0, xy);
        wd_print("[click] %d,%d at %lu ms\n", g_input[i].x, g_input[i].y, GetTickCount() - t0);
    }
    return 0;
}

/* "DIK@S[+MS]" or "X,Y@S": seconds may be fractional. */
static int add_input(const char* s, int kind) {
    if (g_ninput >= 128) return 0;
    double at = 0;
    unsigned hold = 120;
    const char* a = strchr(s, '@');
    if (!a) return 0;
    sscanf(a + 1, "%lf+%u", &at, &hold);
    g_input[g_ninput].at = (DWORD)(at * 1000);
    g_input[g_ninput].hold = hold;
    g_input[g_ninput].kind = kind;
    if (kind == IN_CLICK) { if (sscanf(s, "%d,%d", &g_input[g_ninput].x, &g_input[g_ninput].y) != 2) return 0; }
    else g_input[g_ninput].dik = (int)strtoul(s, NULL, 0);
    g_ninput++;
    return 1;
}

/* ------------------------------------------------------------ reports */

recomp_func_t recomp_lookup_manual(uint32_t va) { (void)va; return NULL; }

/* Added after native32's own handler, so callbacks are resolved first and
 * only real faults get here. */
static LONG CALLBACK crash(EXCEPTION_POINTERS* ep) {
    EXCEPTION_RECORD* r = ep->ExceptionRecord;
    if ((r->ExceptionCode & 0xF0000000u) != 0xC0000000u) {
        fprintf(stderr, "[exception] 0x%08lX at 0x%p, in sub_%08X, last native call %s\n",
                r->ExceptionCode, r->ExceptionAddress, g_cur_func, g_cur_import);
        return EXCEPTION_CONTINUE_SEARCH;
    }
    HMODULE in = NULL;
    char mod[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)r->ExceptionAddress, &in))
        GetModuleFileNameA(in, mod, sizeof mod);
    fprintf(stderr, "\n=== fault 0x%08lX at 0x%p (%s+0x%X) ===\n", r->ExceptionCode, r->ExceptionAddress,
            mod, (unsigned)((uintptr_t)r->ExceptionAddress - (uintptr_t)in));
    if (r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2) {
        ULONG_PTR op = r->ExceptionInformation[0];
        uint32_t at = (uint32_t)r->ExceptionInformation[1];
        fprintf(stderr, "  %s of 0x%08X%s\n", op == 0 ? "read" : op == 1 ? "write" : "execute", at,
                native32_in_guest(at) ? " (inside the guest image)" : at < 0x10000 ? " (null/low)" : "");
    }
    recomp_trace_flush();
    fprintf(stderr, "  in lifted sub_%08X, last native call %s\n", g_cur_func, g_cur_import);
    fprintf(stderr, "  eax=%08X ecx=%08X edx=%08X ebx=%08X esp=%08X ebp=%08X esi=%08X edi=%08X\n",
            g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi);
    native32_dump_icalls(12);
    recomp_dump_trace("fault");
    fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 3);
    return EXCEPTION_CONTINUE_SEARCH;
}

static HANDLE g_main_thread;

/* The watchdog's list of this process's top-level windows. */
static BOOL CALLBACK list_window(HWND w, LPARAM unused) {
    (void)unused;
    DWORD pid;
    GetWindowThreadProcessId(w, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    char cls[64] = "", title[128] = "";
    RECT r = { 0 };
    GetClassNameA(w, cls, sizeof cls);
    GetWindowTextA(w, title, sizeof title);
    GetWindowRect(w, &r);
    wd_print("[window] %p %s \"%s\" %ldx%ld at %ld,%ld%s%s\n", (void*)w, cls, title, r.right - r.left,
             r.bottom - r.top, r.left, r.top, IsWindowVisible(w) ? " visible" : "",
             GetForegroundWindow() == w ? " foreground" : "");
    return TRUE;
}

/* One thread's place: its eip and the return-address candidates on its stack. */
static void wd_thread(DWORD tid) {
    HANDLE t = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, tid);
    CONTEXT c = { 0 };
    c.ContextFlags = CONTEXT_CONTROL;
    static uint32_t stk[200];
    SIZE_T got = 0;
    if (!t || SuspendThread(t) == (DWORD)-1) return;
    if (GetThreadContext(t, &c))
        ReadProcessMemory(GetCurrentProcess(), (void*)(uintptr_t)c.Esp, stk, sizeof stk, &got);
    ResumeThread(t);                         /* before anything that may want a lock it holds */
    HMODULE in;
    char mod[MAX_PATH], *name;
    int shown = 0;
    for (int i = -1; i < 200 && shown < 14; i++) {
        uint32_t v = i < 0 ? c.Eip : (SIZE_T)i < got / 4 ? stk[i] : 0;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                (LPCSTR)(uintptr_t)v, &in) || !GetModuleFileNameA(in, mod, sizeof mod)) continue;
        name = strrchr(mod, '\\') + 1;
        if (i < 0) wd_print("[watchdog] thread %lu%s at %s+0x%X, stack:", tid,
                            tid == GetThreadId(g_main_thread) ? " (main)" : "", name, (unsigned)(v - (uintptr_t)in));
        else wd_print(" %s+%X", name, (unsigned)(v - (uintptr_t)in));
        shown++;
    }
    wd_print("\n");
}

static DWORD WINAPI watchdog(LPVOID unused) {
    (void)unused;
    for (DWORD s = 0, was = 0; s < g_watchdog_s; s += 10) {   /* and the frame rate on the way */
        Sleep(min(10, g_watchdog_s - s) * 1000);
        wd_print("[fps] %lu s: %.1f\n", s + 10, (d3d6_frames() - was) / 10.0);
        was = d3d6_frames();
    }
    /* Where every thread is now: a hang inside a native call shows here. */
    wd_print("\n[watchdog] %lu s: in sub_%08X, last native call %s, %u indirect calls\n",
             g_watchdog_s, g_cur_func, g_cur_import, g_icall_count);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    THREADENTRY32 te = { sizeof te };
    for (BOOL ok = Thread32First(snap, &te); ok; ok = Thread32Next(snap, &te))
        if (te.th32OwnerProcessID == GetCurrentProcessId() && te.th32ThreadID != GetCurrentThreadId())
            wd_thread(te.th32ThreadID);
    for (int i = 0; i < g_peek_n; i++) wd_print("[watchdog] [%08X] = %08X\n", g_peek[i], MEM32(g_peek[i]));
    EnumWindows(list_window, 0);
    native32_dump_icalls(8);
    recomp_dump_trace("watchdog");
    fflush(stderr);
    TerminateProcess(GetCurrentProcess(), 4);
    return 0;
}

static int host_main(int argc, char** argv) {
    const char *game = "game", *mods = "work\\rebased";
    const char* guest_args = "";
    int run = 0;
    /* Redirected stderr is block-buffered, and the guest can end the process
     * natively (TerminateProcess, MSVCRT's exit): keep every line. */
    setvbuf(stderr, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    /* --headless: run again on a desktop of its own that is never shown (safe
     * over RDP and on a test VM); this process waits and passes on the code. */
    for (int i = 1; i < argc; i++) {
        int rc;
        if (!strcmp(argv[i], "--headless") && (rc = native32_headless()) >= 0) return rc;
    }
    g_headless = GetEnvironmentVariableA("NATIVE32_HEADLESS", NULL, 0) != 0;
    /* A console this host was started in stays out of the way: in front, it
     * takes the active app away from the game, which then pauses. */
    if (GetConsoleWindow()) ShowWindow(GetConsoleWindow(), SW_MINIMIZE);
    /* A handle of its own for the log: the run loses stderr's (wd_print). */
    DuplicateHandle(GetCurrentProcess(), GetStdHandle(STD_ERROR_HANDLE), GetCurrentProcess(), &g_wd_err, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--classic")) {   /* as the cards of 1999 drew it: 640x480, 4:3, their filters, no smoothing */
            g_classic = 1, present_title.section = "classic";   /* a window of its own */
            g_gpu3d.filter = GPU3D_FILTER_GAME, g_gpu3d.msaa = 1, g_gpu3d.scale = GPU3D_NEAREST;
        }
    present_load_settings();   /* swracer.ini beside the program; the command line wins */
    g_wide_on = !g_classic && present_ini_int("swracer", "widescreen", 1);
    for (int i = 1; i < argc; i++) {
        int n = recomp_trace_arg(argc, argv, i);
        if (n) { i += n - 1; continue; }
        if (!strcmp(argv[i], "--run")) run = 1;
        else if (!strcmp(argv[i], "--headless")) ;
        else if (!strcmp(argv[i], "--game") && i + 1 < argc) game = argv[++i];
        else if (!strcmp(argv[i], "--rebased") && i + 1 < argc) mods = argv[++i];
        else if (!strcmp(argv[i], "--peek") && i + 1 < argc && g_peek_n < 16) g_peek[g_peek_n++] = strtoul(argv[++i], NULL, 16);
        else if (!strcmp(argv[i], "--watchdog") && i + 1 < argc) g_watchdog_s = strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--shot") && i + 2 < argc && g_shots < 32) {
            g_shot_s[g_shots] = (DWORD)(atof(argv[++i]) * 1000);
            GetFullPathNameA(argv[++i], MAX_PATH, g_shot_file[g_shots++], NULL);
        }
        else if (!strcmp(argv[i], "--key") && i + 1 < argc && add_input(argv[++i], IN_KEY)) ;
        else if (!strcmp(argv[i], "--click") && i + 1 < argc && add_input(argv[++i], IN_CLICK)) ;
        else if (!strcmp(argv[i], "--size") && i + 1 < argc && sscanf(argv[i + 1], "%dx%d", &g_size_w, &g_size_h) == 2) i++;
        else if (!strcmp(argv[i], "--4:3")) g_wide_on = 0;
        else if (!strcmp(argv[i], "--autopilot")) g_autopilot = 1;
        else if (!strcmp(argv[i], "--native-trace")) native32_trace_native = 1;
        else if (!strcmp(argv[i], "--d3d6-log")) g_d3d6.log = 1;
        else if (!strcmp(argv[i], "--classic")) continue;
        else if (!strcmp(argv[i], "--ddraw")) g_d3d6.gpu = 0, g_ddraw = 1, g_wide_on = 0;   /* Windows' own DirectDraw and Direct3D */
        else if (!strcmp(argv[i], "--wav") && i + 1 < argc) sound_tap(argv[++i]);
        else if (present_arg(argc, argv, &i)) continue;   /* --fullscreen, --windowed, --vsync 0|1, --no-pad */
        else if (!strcmp(argv[i], "--set") && i + 1 < argc && g_nset < 16) lstrcpynA(g_set[g_nset++], argv[++i], sizeof g_set[0]);
        else if (!strcmp(argv[i], "--") && i + 1 < argc) guest_args = argv[++i];
        else if (!strcmp(argv[i], "--activate") && i + 1 < argc) {
            char s[32];
            _snprintf(s, sizeof s - 1, "0@%s", argv[++i]);
            s[sizeof s - 1] = 0;
            add_input(s, IN_ACTIVATE);
        }
        else if (!strcmp(argv[i], "--callbacks")) native32_trace_callbacks = 1;
        else {
            printf("usage: swracer [--run] [--headless] [--game DIR] [--rebased DIR] [--watchdog S] [--peek VA] [--shot S FILE.bmp]\n"
                   "              [--key DIK@S[+MS]] [--click X,Y@S] [--activate S] [--autopilot] [--set NAME=N]\n"
                   "              [--d3d6-log] [--wav FILE] [--classic] [--ddraw] [--4:3] [--size WxH] [--fullscreen] [--native-trace] [--callbacks] [-- \"GUEST ARGS\"]\n"
                   "  without --run: map and bind SWEP1RCR.EXE, then stop (no window)\n");
            recomp_trace_help();
            return argv[i][1] == 'h' || argv[i][2] == 'h' ? 0 : 1;
        }
    }
    GetFullPathNameA(game, MAX_PATH - 8, g_disc, NULL);
    if (g_disc[strlen(g_disc) - 1] == '\\') g_disc[strlen(g_disc) - 1] = 0;
    _snprintf(g_game, sizeof g_game - 1, "%s\\gnome\\", g_disc);
    _snprintf(g_guest_exe, sizeof g_guest_exe - 1, "%sSWEP1RCR.EXE", g_game);
    _snprintf(g_guest_cmdline, sizeof g_guest_cmdline - 1, "\"%s\" %s", g_guest_exe, guest_args);

    char dir[MAX_PATH], exe[MAX_PATH], gnome[MAX_PATH];
    GetFullPathNameA(mods, sizeof dir - 16, dir, NULL);
    _snprintf(exe, sizeof exe - 1, "%s\\SWEP1RCR.EXE", dir);
    _snprintf(gnome, sizeof gnome - 1, "%s\\gnome", g_disc);
    for (int i = 1; i < NMODS; i++) native32_hold_range(g_mods[i].base, g_span[i]);
    native32_hold_image(exe, RACER_BASE);
    native32_init();
    if (!g_ddraw) present_dpi_aware();
    DisableProcessWindowsGhosting();   /* a track takes longer to load than Windows waits */
    native32_on_present(on_present);
    AddVectoredExceptionHandler(0, crash);
    printf("Episode I Racer recomp host%s\n  lifted functions in dispatch: %u\n",
           g_headless ? " (headless)" : "", recomp_dispatch_count);
    if (!native32_modules_map(dir, gnome, g_mods, NMODS)) return 1;
    char reg[MAX_PATH];
    GetModuleFileNameA(NULL, reg, sizeof reg);
    strcpy(strrchr(reg, '\\') + 1, "swracer.reg");
    if (!registry(reg)) { fprintf(stderr, "cannot write %s\n", reg); return 1; }   /* never the real one */
    int unresolved = native32_modules_bind(g_shims, (int)(sizeof g_shims / sizeof g_shims[0]));
    printf("  imports bound, %d unresolved\n", unresolved);
    if (unresolved) return 1;
    IMAGE_NT_HEADERS32* nt = (IMAGE_NT_HEADERS32*)(uintptr_t)(RACER_BASE + MEM32(RACER_BASE + 0x3C));
    uint32_t entry = RACER_BASE + nt->OptionalHeader.AddressOfEntryPoint;
    if (!run) {
        printf("\n(dry run: image mapped and bound; --run enters 0x%08X)\n", entry);
        return 0;
    }
    /* The game opens .\data\ relative to its own folder. */
    if (!SetCurrentDirectoryA(g_game)) { fprintf(stderr, "cannot enter %s\n", g_game); return 1; }
    CreateDirectoryA("data\\config\\current", NULL);        /* the installer's empty folder */
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_main_thread, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    if (g_watchdog_s) CloseHandle(CreateThread(NULL, 0, watchdog, NULL, 0, NULL));
    if (g_shots) CloseHandle(CreateThread(NULL, 0, shot_thread, NULL, 0, NULL));
    for (int i = 0; i < g_ninput; i++) CloseHandle(CreateThread(NULL, 0x10000, input_thread, (void*)(intptr_t)i, 0, NULL));
    if (g_ninput) native32_input_synthetic(1);   /* the scripted keys reach DirectInput */
    printf("  entering 0x%08X (%d shots, %d inputs)\n\n", entry, g_shots, g_ninput);
    input_start(g_ddraw);
    if (!native32_attach_imports(RACER_BASE)) return 1;
    native32_call_guest(entry, 0, NULL);
    printf("\nentry returned eax=%08X\n", g_eax);
    return (int)g_eax;
}

/* Lifted code runs on the host's C stack and nests deeply, so it gets 16 MB on
 * a thread of its own; the first thread is linked with 256 KB (CMakeLists.txt)
 * so its stack fits below the image (native32_hold_image). */
static int g_argc;
static char** g_argv;
static DWORD WINAPI host_thread(LPVOID unused) { (void)unused; return (DWORD)host_main(g_argc, g_argv); }

int main(int argc, char** argv) {
    DWORD code = 1;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);   /* no error box */
    g_argc = argc;
    g_argv = argv;
    HANDLE t = CreateThread(NULL, 16u << 20, host_thread, NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!t) return 1;
    WaitForSingleObject(t, INFINITE);
    GetExitCodeThread(t, &code);
    return (int)code;
}
