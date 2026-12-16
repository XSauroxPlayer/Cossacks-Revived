/* Cossacks Revived: dplayx.dll next to the game. On Windows 10/11 DirectPlay is an optional feature: loading the
   system dplayx.dll makes Windows offer to install it. This stub reports DirectPlay unavailable (single
   player games need none; the multiplayer menu then finds no connection). With [network] directplay=1 in CossacksRevived.ini it forwards to the system DirectPlay
   instead, for LAN games (Windows may then ask to install the DirectPlay feature). */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string.h>

#define DPERR_UNAVAILABLE ((HRESULT)0x887703E8)

static HMODULE g_sys;
static BOOL g_tried;

static FARPROC system_fn(const char *name)
{
    if (!g_tried) {
        g_tried = TRUE;
        char ini[MAX_PATH], path[MAX_PATH];
        HMODULE self = NULL;
        GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCSTR)system_fn, &self);
        GetModuleFileNameA(self, ini, MAX_PATH);
        char *slash = strrchr(ini, '\\');
        if (slash) strcpy(slash + 1, "CossacksRevived.ini");
        if (GetPrivateProfileIntA("network", "directplay", 0, ini) && GetSystemDirectoryA(path, MAX_PATH)) {
            strcat(path, "\\dplayx.dll");
            g_sys = LoadLibraryA(path);
        }
    }
    return g_sys ? GetProcAddress(g_sys, name) : NULL;
}

HRESULT WINAPI DirectPlayCreate(GUID *sp, void **out, void *outer)
{
    FARPROC f = system_fn("DirectPlayCreate");
    if (f) return ((HRESULT(WINAPI *)(GUID *, void **, void *))f)(sp, out, outer);
    if (out) *out = NULL;
    return DPERR_UNAVAILABLE;
}

HRESULT WINAPI DirectPlayEnumerateA(void *cb, void *ctx)
{
    FARPROC f = system_fn("DirectPlayEnumerateA");
    if (f) return ((HRESULT(WINAPI *)(void *, void *))f)(cb, ctx);
    return S_OK;
}

HRESULT WINAPI DirectPlayEnumerateW(void *cb, void *ctx)
{
    FARPROC f = system_fn("DirectPlayEnumerateW");
    if (f) return ((HRESULT(WINAPI *)(void *, void *))f)(cb, ctx);
    return S_OK;
}

HRESULT WINAPI DirectPlayLobbyCreateA(GUID *g, void **out, void *outer, void *data, DWORD size)
{
    FARPROC f = system_fn("DirectPlayLobbyCreateA");
    if (f) return ((HRESULT(WINAPI *)(GUID *, void **, void *, void *, DWORD))f)(g, out, outer, data, size);
    if (out) *out = NULL;
    return DPERR_UNAVAILABLE;
}

HRESULT WINAPI DirectPlayLobbyCreateW(GUID *g, void **out, void *outer, void *data, DWORD size)
{
    FARPROC f = system_fn("DirectPlayLobbyCreateW");
    if (f) return ((HRESULT(WINAPI *)(GUID *, void **, void *, void *, DWORD))f)(g, out, outer, data, size);
    if (out) *out = NULL;
    return DPERR_UNAVAILABLE;
}
