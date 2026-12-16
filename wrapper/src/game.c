/* What the port changes around dmcr.exe (Cossacks: European Wars 1.15, PE time stamp 0x3aaca3d1), in memory only;
   the exe is never changed on disk. It keeps its name: the AI DLLs look for the module "DMCR.EXE", the mission DLLs
   import from "dmcr.exe". Windows' compatibility database then applies its shim "Cossacks" (AcSpecfc.dll: a hook
   on mciSendCommandA and a WM_ACTIVATEAPP sent to the window at start); our hooks sit on top of it.

   - The game needs no CD: its CD check (_CDGINIT_EnCD, 0x44ca01) only clears the "no CD" flag in this build. The CD
     gave the music (CD audio tracks) and the movies (Video\*.avi, looked for in the game folder too): cdaudio.c plays
     music\trackNN.ogg when they are there.
   - DirectPlay: the game asks a lobby at start (DirectPlayLobbyCreateA, FUN_0049306b) and makes its multiplayer
     sessions with CoCreateInstance(CLSID_DirectPlay) (FUN_004dd23c). On Windows 10/11 DirectPlay is an optional
     feature: touching it makes Windows offer to install it. Our dplayx.dll next to the exe answers "unavailable",
     and CoCreateInstance of DirectPlay fails, unless [network] directplay=1 (LAN games).
   - Languages: the game is the English 1.15; another language is a folder lang\<code>\ with the files it changes
     (ALL.GSC, patch0N.gs1, the encyclopedia Info\ with its own HView.exe). [game] language (the launcher writes
     it) picks it: the game's reads of a file the folder has are sent there (CreateFileA, FindFirstFileA: the
     archives are found with FindFirstFileA("patch02.gs1" / "patch01.gs1" / "A*.gsc"), then opened by name).
   - mode.dat (the game's settings: resolution of a game, speeds, music) holds a resolution our display does not
     offer when it comes from another PC: then the game would set it at the start of a game. Such a resolution
     becomes [display] game_resolution (default: the monitor's size). */
#include "dd.h"
#include "cdaudio.h"
#include "video.h"
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>

static char g_dir[MAX_PATH], g_ini[MAX_PATH]; /* g_dir without trailing backslash */
static BOOL g_directplay;
static char g_lang[8] = "en";                 /* [game] language */
static char g_lang_dir[MAX_PATH];             /* <g_dir>\lang\<g_lang>, empty for English */

/* ---- languages ---- */

/* The path of `path` in the language's folder when the game reads a file of its folder that the language changes:
   "ALL.GSC" -> "<game>\lang\it\ALL.GSC". FALSE: the path as it is. A pattern is looked for there too. */
static BOOL lang_path(const char *path, char *out)
{
    if (!g_lang_dir[0] || !path) return FALSE;
    char full[MAX_PATH];
    DWORD n = GetFullPathNameA(path, MAX_PATH, full, NULL);
    size_t dl = strlen(g_dir);
    if (!n || n >= MAX_PATH || _strnicmp(full, g_dir, dl) || full[dl] != '\\') return FALSE;
    if (_snprintf(out, MAX_PATH, "%s%s", g_lang_dir, full + dl) >= MAX_PATH) return FALSE;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(out, &fd);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    FindClose(h);
    return TRUE;
}

/* lang\<code>\hide.txt: files of the game folder the language takes away, one a line ("patch01.gs1": the Italian
   ALL.GSC holds the 1.15 patch already, in Italian; the English patch would cover its texts) */
static char g_hidden[8][MAX_PATH];
static int g_nhidden;

static void load_hidden(void)
{
    char path[MAX_PATH], line[MAX_PATH];
    _snprintf(path, MAX_PATH, "%s\\hide.txt", g_lang_dir);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (g_nhidden < ARRAYSIZE(g_hidden) && fgets(line, sizeof line, f)) {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0] || line[0] == ';') continue;
        _snprintf(g_hidden[g_nhidden++], MAX_PATH, "%s\\%s", g_dir, line);
        log_line("language %s: no %s", g_lang, line);
    }
    fclose(f);
}

static BOOL lang_hidden(const char *path)
{
    char full[MAX_PATH];
    if (!g_nhidden || !path || !GetFullPathNameA(path, MAX_PATH, full, NULL)) return FALSE;
    for (int i = 0; i < g_nhidden; i++)
        if (!lstrcmpiA(full, g_hidden[i])) return TRUE;
    return FALSE;
}

static HANDLE (WINAPI *real_CreateFileA)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static HANDLE (WINAPI *real_FindFirstFileA)(LPCSTR, LPWIN32_FIND_DATAA);

static HANDLE WINAPI my_CreateFileA(LPCSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disp,
                                    DWORD flags, HANDLE tmpl)
{
    char alt[MAX_PATH];
    if (lang_hidden(name)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    if (!(access & (GENERIC_WRITE | FILE_WRITE_DATA | FILE_APPEND_DATA)) && disp == OPEN_EXISTING && lang_path(name, alt)) {
        log_debug("language %s: %s", g_lang, alt);
        name = alt;
    }
    return real_CreateFileA(name, access, share, sa, disp, flags, tmpl);
}

static HANDLE WINAPI my_FindFirstFileA(LPCSTR pattern, LPWIN32_FIND_DATAA fd)
{
    char alt[MAX_PATH];
    if (lang_hidden(pattern)) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    if (lang_path(pattern, alt)) {
        log_debug("language %s: %s", g_lang, alt);
        pattern = alt;
    }
    return real_FindFirstFileA(pattern, fd);
}

/* ---- DirectPlay ---- */

static const GUID CLSID_DirectPlay_ = { 0xd1eb6d20, 0x8923, 0x11d0, { 0x9d, 0x97, 0x00, 0xa0, 0xc9, 0x0a, 0x43, 0xcb } };
static const GUID CLSID_DirectPlayLobby_ = { 0x2fe8f810, 0xb2a5, 0x11d0, { 0xa7, 0x87, 0x00, 0x00, 0xf8, 0x03, 0xab, 0xfc } };

static HRESULT (WINAPI *real_CoCreateInstance)(REFCLSID, LPUNKNOWN, DWORD, REFIID, LPVOID *);

static HRESULT WINAPI my_CoCreateInstance(REFCLSID clsid, LPUNKNOWN outer, DWORD ctx, REFIID iid, LPVOID *out)
{
    if (!g_directplay && (IsEqualGUID(clsid, &CLSID_DirectPlay_) || IsEqualGUID(clsid, &CLSID_DirectPlayLobby_))) {
        log_line("CoCreateInstance(DirectPlay): DirectPlay is off ([network] directplay=0)");
        if (out) *out = NULL;
        return REGDB_E_CLASSNOTREG;
    }
    return real_CoCreateInstance(clsid, outer, ctx, iid, out);
}

/* ---- mode.dat ---- */

static void check_mode_dat(void)
{
    char path[MAX_PATH], line[256];
    wsprintfA(path, "%s\\mode.dat", g_dir);
    FILE *f = fopen(path, "r");
    /* w h sound a6d794 a6d794 music speed 596ed4 59162c music-order. The game's own defaults (sound 0 = -40 dB,
       hardly audible; speed 50 = a turn every 100 ms) made a new mode.dat silent and slow: sound and music 75 as
       other installs have, speed 25 (a turn every 50 ms; the Options slider changes it, 0 = no wait). */
    int v[10] = { 1024, 768, 75, 0, 0, 75, 25, 5, 1, 2 };
    int n = 0;
    if (f) {
        n = fgets(line, sizeof line, f) ? sscanf(line, "%d %d %d %d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4],
                                                    &v[5], &v[6], &v[7], &v[8], &v[9]) : 0;
        fclose(f);
    }
    if (n >= 2 && ddraw_mode_offered(v[0], v[1])) {
        log_line("mode.dat: game resolution %dx%d", v[0], v[1]);
        return;
    }
    /* [display] game_resolution: WxH, or "auto" for the monitor's size */
    char want[32];
    int w = 0, h = 0;
    GetPrivateProfileStringA("display", "game_resolution", "auto", want, sizeof want, g_ini);
    if (sscanf(want, "%dx%d", &w, &h) != 2) ddraw_monitor_size(&w, &h);
    w &= ~31;                           /* widths are offered 32-aligned, see build_modes */
    if (!ddraw_mode_offered(w, h)) {
        ddraw_monitor_size(&w, &h);
        w &= ~31;
        if (!ddraw_mode_offered(w, h)) w = 1024, h = 768;
    }
    log_line("mode.dat: %s %dx%d, the game will use %dx%d", n ? "resolution" : "missing, default", v[0], v[1], w, h);
    v[0] = w;
    v[1] = h;
    f = fopen(path, "w");
    if (!f) return;
    fprintf(f, "%d %d %d %d %d %d %d %d %d %d\n", v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9]);
    fclose(f);
}

/* ---- tests: CS_MUTE=1 keeps the game silent (the user works on this PC while tests run) ---- */

static HRESULT WINAPI my_DirectSoundCreate(const GUID *guid, void **out, void *outer)
{
    if (out) *out = NULL;
    return 0x88780078;                  /* DSERR_NODRIVER: the game then plays no sound (FUN_004473b0) */
}

/* The encyclopedia button runs WinExec("HView.exe") (FUN_004892cd): an MFC viewer of Info\intro.htm (Internet
   Explorer control, still in Windows 11). A language with its own encyclopedia has its own HView.exe next to it. */
static UINT (WINAPI *real_WinExec)(LPCSTR, UINT);

static UINT WINAPI my_WinExec(LPCSTR cmd, UINT show)
{
    char alt[MAX_PATH];
    if (!lstrcmpiA(cmd, "HView.exe") && lang_path(cmd, alt)) cmd = alt; /* it shows <its folder>\Info\intro.htm */
    UINT r = real_WinExec(cmd, show);
    log_line("WinExec(\"%s\"): %u%s", cmd, r, r > 31 ? "" : " (failed)");
    return r;
}

/* ---- the font check ---- */

/* Once at start the game adds up the bytes of romw.gp (a font) and stores sum - 0x10d2d5 in 0x592c7c, which the sprite
   blitter (0x46ad3b) adds to every source address: a changed font quietly breaks every picture (a check against
   changed data). The translations change that font (ru -0x3634: a crash at 0x46af26 at the first menu; de -0x280,
   uk +0x4ea: wrong pixels). "sub eax, 0x10d2d5" becomes "xor eax, eax": the offset is always 0. */
static void patch_font_check(HMODULE game)
{
    static const BYTE old[] = { 0x8b, 0x85, 0x04, 0xff, 0xff, 0xff, 0x2d, 0xd5, 0xd2, 0x10, 0x00, 0xa3, 0x7c, 0x2c, 0x59, 0x00 };
    static const BYTE fix[] = { 0x31, 0xc0, 0x90, 0x90, 0x90 };
    BYTE *at = (BYTE *)game + 0x49c5e;
    DWORD prot;
    if (memcmp(at, old, sizeof old)) {
        log_line("font check: unexpected bytes at 0x449c5e, not patched");
        return;
    }
    VirtualProtect(at + 6, sizeof fix, PAGE_EXECUTE_READWRITE, &prot);
    memcpy(at + 6, fix, sizeof fix);
    VirtualProtect(at + 6, sizeof fix, prot, &prot);
    FlushInstructionCache(GetCurrentProcess(), at + 6, sizeof fix);
    log_line("font check off");
}

/* ---- start ---- */

void game_init(HMODULE game, const char *dir, const char *ini)
{
    lstrcpynA(g_dir, dir, MAX_PATH);
    lstrcpynA(g_ini, ini, MAX_PATH);
    IMAGE_NT_HEADERS *nt = (IMAGE_NT_HEADERS *)((BYTE *)game + ((IMAGE_DOS_HEADER *)game)->e_lfanew);
    DWORD stamp = nt->FileHeader.TimeDateStamp;
    log_line("game exe time stamp 0x%08lx%s", stamp, stamp == 0x3aaca3d1 ? " (Cossacks: European Wars 1.15)" :
             stamp == 0x594d0000 ? " (an expansion: no exe patches)" : ": unknown build, no exe patches");

    if (stamp == 0x3aaca3d1) patch_font_check(game);

    char v[16];
    GetPrivateProfileStringA("game", "language", "en", g_lang, sizeof g_lang, ini);
    if (GetEnvironmentVariableA("CS_LANGUAGE", v, sizeof v)) lstrcpynA(g_lang, v, sizeof g_lang);
    if (lstrcmpiA(g_lang, "en")) {
        _snprintf(g_lang_dir, MAX_PATH, "%s\\lang\\%s", dir, g_lang);
        if (GetFileAttributesA(g_lang_dir) == INVALID_FILE_ATTRIBUTES) {
            log_line("language %s: no folder %s, English", g_lang, g_lang_dir);
            g_lang_dir[0] = 0;
        }
    }
    log_line("language %s", g_lang_dir[0] ? g_lang : "en");
    if (g_lang_dir[0]) load_hidden();
    hook_iat(game, "KERNEL32.DLL", "CreateFileA", my_CreateFileA, (void **)&real_CreateFileA);
    hook_iat(game, "KERNEL32.DLL", "FindFirstFileA", my_FindFirstFileA, (void **)&real_FindFirstFileA);

    g_max_w = GetPrivateProfileIntA("display", "max_width", 0, ini);
    g_max_h = GetPrivateProfileIntA("display", "max_height", 0, ini);
    check_mode_dat();

    g_directplay = GetPrivateProfileIntA("network", "directplay", 0, ini) != 0;
    hook_iat(game, "OLE32.DLL", "CoCreateInstance", my_CoCreateInstance, (void **)&real_CoCreateInstance);
    hook_iat(game, "KERNEL32.DLL", "WinExec", my_WinExec, (void **)&real_WinExec);

    char mute[8];
    BOOL muted = GetEnvironmentVariableA("CS_MUTE", mute, sizeof mute) && atoi(mute);
    if (muted) {
        log_line("tests: sound off (CS_MUTE)");
        hook_iat(game, "DSOUND.DLL", "DirectSoundCreate", my_DirectSoundCreate, NULL);
    }
    cdaudio_install(game, dir, muted ? 0 : GetPrivateProfileIntA("audio", "music_volume", 100, ini));
    video_install(game, muted);
}
