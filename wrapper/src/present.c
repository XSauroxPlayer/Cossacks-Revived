/* Shows the game's virtual screen (the display mode it set: 1024x768 in the menus, the chosen resolution in a
   game) scaled into its window, borderless full screen or a normal window (Alt+Enter switches), with Direct3D 11
   or GDI. The game keeps believing that its window is the whole screen at the mode size: the user32 functions it
   reads the mouse and the windows with are hooked in the exe and answer in virtual coordinates.
   The game thread only notes what changed on the primary surface; a thread of ours converts and shows the latest
   picture once per refresh (the puzzle redraws several hundred times a second while a piece is dragged). */
#define COBJMACROS
#include "dd.h"
#include <mmsystem.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <d3dcompiler.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

enum { FILTER_SHARP, FILTER_SMOOTH, FILTER_NEAREST };

static struct {
    BOOL windowed;
    int filter;
    BOOL integer_scale;
    BOOL capture_mouse;         /* the cursor stays inside the picture while the game is in front (full screen) */
    BOOL gpu;
} cfg = { FALSE, FILTER_SHARP, FALSE, TRUE, TRUE };

static HWND g_hwnd;                     /* the game window (the main form), once the game set a display mode */
static HWND g_view;                     /* where the picture is shown: the game window */
static int g_vw = 640, g_vh = 480;      /* virtual screen */
static RECT g_dst;                      /* picture rect in client coordinates */
static BOOL g_placing;                  /* we are moving the window ourselves */
static WNDPROC g_game_proc;
static DWORD *g_frame;                  /* the last frame, BGRA, g_vw x g_vh */
static BYTE *g_shadow;                  /* 8-bit primary: its pixels as last converted, to find what changed */
static int g_up_top, g_up_bottom;       /* rows of g_frame changed since the last upload to the GPU */
static CRITICAL_SECTION g_lock;         /* g_frame, g_vw, g_vh, g_dst between the game and the present thread */
static HANDLE g_wake;                   /* set when there is something to show */
static volatile LONG g_dirty, g_updates, g_presents, g_pictures;
static volatile LONG g_peeks, g_idle_sleeps;   /* PeekMessageA calls, and the 1 ms sleeps of idle_if_spinning */
static volatile LONGLONG g_convert_ticks;  /* QPC ticks the present thread spent converting frames */
static Surface *g_front;                   /* the primary surface to show (under g_lock) */
static RECT g_changed;                     /* its part changed since the last conversion (under g_lock) */

static BOOL (WINAPI *real_SetWindowPos)(HWND, HWND, int, int, int, int, UINT);
static BOOL (WINAPI *real_MoveWindow)(HWND, int, int, int, int, BOOL);
static BOOL (WINAPI *real_GetCursorPos)(POINT *);
static BOOL (WINAPI *real_SetCursorPos)(int, int);
static BOOL (WINAPI *real_ClipCursor)(const RECT *);
static BOOL (WINAPI *real_ScreenToClient)(HWND, POINT *);
static BOOL (WINAPI *real_ClientToScreen)(HWND, POINT *);
static int (WINAPI *real_MapWindowPoints)(HWND, HWND, POINT *, UINT);
static BOOL (WINAPI *real_GetClientRect)(HWND, RECT *);
static BOOL (WINAPI *real_GetWindowRect)(HWND, RECT *);
static DWORD (WINAPI *real_GetMessagePos)(void);
static HWND (WINAPI *real_WindowFromPoint)(POINT);
static int (WINAPI *real_GetSystemMetrics)(int);
static BOOL (WINAPI *real_PeekMessageA)(MSG *, HWND, UINT, UINT, UINT);
static BOOL (WINAPI *real_GetMessageA)(MSG *, HWND, UINT, UINT);
static SHORT (WINAPI *real_GetAsyncKeyState)(int);
static BOOL (WINAPI *real_ShowWindow)(HWND, int);
static BOOL (WINAPI *real_SetForegroundWindow)(HWND);
static BOOL (WINAPI *real_BringWindowToTop)(HWND);

int g_fps_limit = 60;

/* Test runs (CS_TEST_INPUT=1): the mouse is what the posted mouse messages say, never the real one: the cursor
   position for GetCursorPos and the buttons for GetAsyncKeyState; other keys are up. The window never takes the
   focus or the front (the user may be playing something else meanwhile): shown without activation, behind. */
static BOOL g_test_input;
static POINT g_test_pos;
static BOOL g_test_buttons[3];

void present_config(const char *ini)
{
    InitializeCriticalSection(&g_lock);
    char buf[32];
    GetPrivateProfileStringA("display", "mode", "fullscreen", buf, sizeof buf, ini);
    cfg.windowed = !lstrcmpiA(buf, "window") || !lstrcmpiA(buf, "windowed");
    GetPrivateProfileStringA("display", "filter", "sharp", buf, sizeof buf, ini);
    cfg.filter = !lstrcmpiA(buf, "smooth") ? FILTER_SMOOTH : !lstrcmpiA(buf, "nearest") ? FILTER_NEAREST : FILTER_SHARP;
    cfg.integer_scale = GetPrivateProfileIntA("display", "integer_scale", 0, ini) != 0;
    GetPrivateProfileStringA("display", "renderer", "gpu", buf, sizeof buf, ini);
    cfg.gpu = lstrcmpiA(buf, "gdi") != 0;
    cfg.capture_mouse = GetPrivateProfileIntA("mouse", "capture", 1, ini) != 0;
    g_fps_limit = GetPrivateProfileIntA("display", "fps", 60, ini);
    g_test_input = GetEnvironmentVariableA("CS_TEST_INPUT", buf, sizeof buf) && atoi(buf);
    /* test runs */
    if (GetEnvironmentVariableA("CS_MODE", buf, sizeof buf)) cfg.windowed = !lstrcmpiA(buf, "window");
    if (GetEnvironmentVariableA("CS_CAPTURE", buf, sizeof buf)) cfg.capture_mouse = atoi(buf) != 0;
    log_line("display: %s, filter %s, integer scale %d, %s, mouse capture %d, at most %d fps", cfg.windowed ? "window" : "full screen",
             cfg.filter == FILTER_SMOOTH ? "smooth" : cfg.filter == FILTER_NEAREST ? "nearest" : "sharp",
             cfg.integer_scale, cfg.gpu ? "Direct3D 11" : "GDI", cfg.capture_mouse, g_fps_limit);
}

/* ---- geometry ---- */

static void fit_picture(void)
{
    RECT rc;
    real_GetClientRect(g_hwnd, &rc);
    int aw = rc.right, ah = rc.bottom, w, h;
    int k = min(aw / g_vw, ah / g_vh);
    if (cfg.integer_scale && k >= 1) {
        w = g_vw * k;
        h = g_vh * k;
    } else if (aw * g_vh > ah * g_vw) {
        h = ah;
        w = ah * g_vw / g_vh;
    } else {
        w = aw;
        h = aw * g_vh / g_vw;
    }
    EnterCriticalSection(&g_lock);
    SetRect(&g_dst, (aw - w) / 2, (ah - h) / 2, (aw - w) / 2 + w, (ah - h) / 2 + h);
    LeaveCriticalSection(&g_lock);
}

static void place_window(void)
{
    MONITORINFO mi = { sizeof mi };
    GetMonitorInfoA(MonitorFromWindow(g_hwnd, MONITOR_DEFAULTTOPRIMARY), &mi);
    g_placing = TRUE;
    if (cfg.windowed) {
        RECT work = mi.rcWork;
        /* the largest whole multiple of the virtual screen that fits in 90% of the work area; a game resolution as
           large as the monitor is shrunk to fit instead */
        int fw = (work.right - work.left) * 9 / 10, fh = (work.bottom - work.top) * 9 / 10;
        int k = min(fw / g_vw, fh / g_vh);
        RECT r = { 0, 0, g_vw * k, g_vh * k };
        if (k < 1) {
            r.right = fw;
            r.bottom = fw * g_vh / g_vw;
            if (r.bottom > fh) {
                r.bottom = fh;
                r.right = fh * g_vw / g_vh;
            }
        }
        DWORD style = WS_OVERLAPPEDWINDOW | WS_VISIBLE;
        SetWindowLongA(g_hwnd, GWL_STYLE, style);
        SetWindowLongA(g_hwnd, GWL_EXSTYLE, GetWindowLongA(g_hwnd, GWL_EXSTYLE) & ~WS_EX_TOPMOST);
        AdjustWindowRect(&r, style, FALSE);
        int w = r.right - r.left, h = r.bottom - r.top;
        real_SetWindowPos(g_hwnd, HWND_NOTOPMOST, work.left + ((work.right - work.left) - w) / 2,
                          work.top + ((work.bottom - work.top) - h) / 2, w, h,
                          SWP_FRAMECHANGED | SWP_SHOWWINDOW | (g_test_input ? SWP_NOACTIVATE | SWP_NOZORDER : 0));
    } else {
        RECT m = mi.rcMonitor;
        SetWindowLongA(g_hwnd, GWL_STYLE, WS_POPUP | WS_VISIBLE);
        SetWindowLongA(g_hwnd, GWL_EXSTYLE, GetWindowLongA(g_hwnd, GWL_EXSTYLE) &
                       ~(WS_EX_TOPMOST | WS_EX_CLIENTEDGE | WS_EX_WINDOWEDGE | WS_EX_DLGMODALFRAME | WS_EX_STATICEDGE));
        real_SetWindowPos(g_hwnd, HWND_NOTOPMOST, m.left, m.top, m.right - m.left, m.bottom - m.top,
                          SWP_FRAMECHANGED | SWP_SHOWWINDOW | (g_test_input ? SWP_NOACTIVATE | SWP_NOZORDER : 0));
    }
    g_placing = FALSE;
    fit_picture();
}

/* client point of the game window -> virtual screen point */
static POINT to_virtual(POINT c)
{
    int dw = g_dst.right - g_dst.left, dh = g_dst.bottom - g_dst.top;
    POINT v = { 0, 0 };
    if (dw > 0 && dh > 0) {
        v.x = MulDiv(c.x - g_dst.left, g_vw, dw);
        v.y = MulDiv(c.y - g_dst.top, g_vh, dh);
    }
    v.x = max(0, min(g_vw - 1, v.x));
    v.y = max(0, min(g_vh - 1, v.y));
    return v;
}

/* virtual screen point -> real screen point (the center of the virtual pixel) */
static POINT to_screen(POINT v)
{
    int dw = g_dst.right - g_dst.left, dh = g_dst.bottom - g_dst.top;
    POINT s = { g_dst.left + MulDiv(v.x, dw, g_vw) + dw / g_vw / 2, g_dst.top + MulDiv(v.y, dh, g_vh) + dh / g_vh / 2 };
    real_ClientToScreen(g_hwnd, &s);
    return s;
}

/* virtual screen point -> client point of the game window (the center of the virtual pixel) */
static POINT to_client(POINT v)
{
    int dw = g_dst.right - g_dst.left, dh = g_dst.bottom - g_dst.top;
    POINT c = { g_dst.left + MulDiv(v.x, dw, g_vw) + dw / g_vw / 2, g_dst.top + MulDiv(v.y, dh, g_vh) + dh / g_vh / 2 };
    return c;
}

static POINT cursor_virtual(void)
{
    POINT p;
    real_GetCursorPos(&p);
    real_ScreenToClient(g_hwnd, &p);
    return to_virtual(p);
}

/* In full screen the cursor stays inside the picture while the game is in front. */
static void confine_cursor(void)
{
    static BOOL clipped;
    if (!cfg.capture_mouse || g_test_input || cfg.windowed || GetForegroundWindow() != g_hwnd || IsIconic(g_hwnd)) {
        if (clipped) real_ClipCursor(NULL);
        clipped = FALSE;
        return;
    }
    POINT a = { g_dst.left, g_dst.top }, b = { g_dst.right, g_dst.bottom };
    real_ClientToScreen(g_hwnd, &a);
    real_ClientToScreen(g_hwnd, &b);
    RECT want = { a.x, a.y, b.x, b.y }, now;
    GetClipCursor(&now);
    if (!clipped || !EqualRect(&want, &now)) real_ClipCursor(&want);
    clipped = TRUE;
}

/* ---- Direct3D 11 ---- */

static const char shader_src[] =
    "cbuffer c : register(b0) { float2 tex_size; float2 scale; int filter; int3 pad; };\n"
    "Texture2D tex : register(t0);\n"
    "SamplerState smp_linear : register(s0);\n"
    "SamplerState smp_point : register(s1);\n"
    "struct V { float4 pos : SV_Position; float2 uv : TEXCOORD0; };\n"
    "V vs(uint id : SV_VertexID) {\n"
    "    V o; float2 t = float2(id & 1, id >> 1);\n"
    "    o.pos = float4(t.x * 2 - 1, 1 - t.y * 2, 0, 1); o.uv = t; return o;\n"
    "}\n"
    /* sharp bilinear: each texel stays a flat square, only the border pixels between texels are blended */
    "float4 ps(V i) : SV_Target {\n"
    "    if (filter == 1) return float4(tex.Sample(smp_linear, i.uv).rgb, 1);\n"
    "    if (filter == 2) return float4(tex.Sample(smp_point, i.uv).rgb, 1);\n"
    "    float2 texel = i.uv * tex_size;\n"
    "    float2 d = frac(texel) - 0.5;\n"
    "    float2 range = 0.5 - 0.5 / scale;\n"
    "    float2 f = (d - clamp(d, -range, range)) * scale + 0.5;\n"
    "    return float4(tex.Sample(smp_linear, (floor(texel) + f) / tex_size).rgb, 1);\n"
    "}\n";

typedef struct { float tex_w, tex_h, scale_x, scale_y; int filter, pad[3]; } Consts;

static struct {
    BOOL failed;
    ID3D11Device *dev;
    ID3D11DeviceContext *ctx;
    IDXGIFactory2 *factory;
    IDXGISwapChain1 *swap;
    ID3D11RenderTargetView *rtv;
    int swap_w, swap_h;
    ID3D11VertexShader *vs;
    ID3D11PixelShader *ps;
    ID3D11SamplerState *smp[2];
    ID3D11Buffer *cbuf;
    ID3D11Texture2D *tex;
    ID3D11ShaderResourceView *srv;
    int tex_w, tex_h;
    unsigned tex_gen;                   /* counts the textures made: a new one is uploaded whole */
} gpu;

static ID3DBlob *compile(pD3DCompile fn, const char *entry, const char *profile)
{
    ID3DBlob *code = NULL, *err = NULL;
    HRESULT hr = fn(shader_src, sizeof shader_src - 1, "present.hlsl", NULL, NULL, entry, profile,
                    D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
    if (FAILED(hr)) log_line("GPU: shader %s does not compile: %s", entry, err ? (char *)ID3D10Blob_GetBufferPointer(err) : "?");
    if (err) ID3D10Blob_Release(err);
    return SUCCEEDED(hr) ? code : NULL;
}

static BOOL gpu_setup(void)
{
    D3D_FEATURE_LEVEL levels[] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0 }, got;
    HRESULT hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels,
                                   ARRAYSIZE(levels), D3D11_SDK_VERSION, &gpu.dev, &got, &gpu.ctx);
    if (FAILED(hr)) {
        log_line("GPU: no Direct3D 11 device (0x%08lx)", (unsigned long)hr);
        return FALSE;
    }
    IDXGIDevice *dxdev = NULL;
    IDXGIAdapter *adapter = NULL;
    DXGI_ADAPTER_DESC ad = { 0 };
    if (SUCCEEDED(ID3D11Device_QueryInterface(gpu.dev, &IID_IDXGIDevice, (void **)&dxdev)) &&
        SUCCEEDED(IDXGIDevice_GetAdapter(dxdev, &adapter))) {
        IDXGIAdapter_GetDesc(adapter, &ad);
        IDXGIAdapter_GetParent(adapter, &IID_IDXGIFactory2, (void **)&gpu.factory);
    }
    if (adapter) IDXGIAdapter_Release(adapter);
    if (dxdev) IDXGIDevice_Release(dxdev);
    if (!gpu.factory) return FALSE;

    HMODULE m = LoadLibraryA("d3dcompiler_47.dll");
    pD3DCompile fn = m ? (pD3DCompile)(void *)GetProcAddress(m, "D3DCompile") : NULL;
    if (!fn) {
        log_line("GPU: d3dcompiler_47.dll not available");
        return FALSE;
    }
    ID3DBlob *vs = compile(fn, "vs", "vs_4_0"), *ps = compile(fn, "ps", "ps_4_0");
    BOOL ok = vs && ps &&
              SUCCEEDED(ID3D11Device_CreateVertexShader(gpu.dev, ID3D10Blob_GetBufferPointer(vs), ID3D10Blob_GetBufferSize(vs), NULL, &gpu.vs)) &&
              SUCCEEDED(ID3D11Device_CreatePixelShader(gpu.dev, ID3D10Blob_GetBufferPointer(ps), ID3D10Blob_GetBufferSize(ps), NULL, &gpu.ps));
    if (vs) ID3D10Blob_Release(vs);
    if (ps) ID3D10Blob_Release(ps);
    if (!ok) return FALSE;

    for (int i = 0; i < 2; i++) {
        D3D11_SAMPLER_DESC sd = { i ? D3D11_FILTER_MIN_MAG_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_CLAMP,
                                  D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, 0, 1, D3D11_COMPARISON_NEVER, { 0 }, 0, D3D11_FLOAT32_MAX };
        if (FAILED(ID3D11Device_CreateSamplerState(gpu.dev, &sd, &gpu.smp[i]))) return FALSE;
    }
    D3D11_BUFFER_DESC bd = { sizeof(Consts), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER };
    if (FAILED(ID3D11Device_CreateBuffer(gpu.dev, &bd, NULL, &gpu.cbuf))) return FALSE;
    log_line("GPU: %ls, feature level %x", ad.Description, got);
    return TRUE;
}

static BOOL gpu_ready(void)
{
    if (gpu.dev && gpu.ps) return TRUE;
    if (gpu.failed || !cfg.gpu) return FALSE;
    if (!gpu_setup()) {
        log_line("GPU: setup failed: showing frames with GDI");
        gpu.failed = TRUE;
        return FALSE;
    }
    return TRUE;
}

static BOOL swap_ready(int w, int h)
{
    if (!gpu.swap) {
        DXGI_SWAP_CHAIN_DESC1 d = { w, h, DXGI_FORMAT_B8G8R8A8_UNORM, FALSE, { 1, 0 }, DXGI_USAGE_RENDER_TARGET_OUTPUT, 2,
                                    DXGI_SCALING_NONE, DXGI_SWAP_EFFECT_FLIP_DISCARD, DXGI_ALPHA_MODE_IGNORE, 0 };
        HRESULT hr = IDXGIFactory2_CreateSwapChainForHwnd(gpu.factory, (IUnknown *)gpu.dev, g_view, &d, NULL, NULL, &gpu.swap);
        if (FAILED(hr)) {
            log_line("GPU: no swap chain (0x%08lx): showing frames with GDI", (unsigned long)hr);
            gpu.failed = TRUE;
            return FALSE;
        }
        IDXGIFactory2_MakeWindowAssociation(gpu.factory, g_view, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
    } else if (w != gpu.swap_w || h != gpu.swap_h) {
        if (gpu.rtv) ID3D11RenderTargetView_Release(gpu.rtv);
        gpu.rtv = NULL;
        ID3D11DeviceContext_OMSetRenderTargets(gpu.ctx, 0, NULL, NULL);
        IDXGISwapChain1_ResizeBuffers(gpu.swap, 0, w, h, DXGI_FORMAT_UNKNOWN, 0);
    }
    gpu.swap_w = w;
    gpu.swap_h = h;
    if (!gpu.rtv) {
        ID3D11Texture2D *bb = NULL;
        IDXGISwapChain1_GetBuffer(gpu.swap, 0, &IID_ID3D11Texture2D, (void **)&bb);
        if (bb) {
            ID3D11Device_CreateRenderTargetView(gpu.dev, (ID3D11Resource *)bb, NULL, &gpu.rtv);
            ID3D11Texture2D_Release(bb);
        }
    }
    return gpu.rtv != NULL;
}

static BOOL texture_ready(int w, int h)
{
    if (gpu.tex && gpu.tex_w == w && gpu.tex_h == h) return TRUE;
    if (gpu.srv) ID3D11ShaderResourceView_Release(gpu.srv);
    if (gpu.tex) ID3D11Texture2D_Release(gpu.tex);
    gpu.srv = NULL;
    gpu.tex = NULL;
    D3D11_TEXTURE2D_DESC td = { w, h, 1, 1, DXGI_FORMAT_B8G8R8A8_UNORM, { 1, 0 }, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE };
    if (FAILED(ID3D11Device_CreateTexture2D(gpu.dev, &td, NULL, &gpu.tex)) ||
        FAILED(ID3D11Device_CreateShaderResourceView(gpu.dev, (ID3D11Resource *)gpu.tex, NULL, &gpu.srv)))
        return FALSE;
    gpu.tex_w = w;
    gpu.tex_h = h;
    gpu.tex_gen++;
    return TRUE;
}

static BOOL gpu_show(const RECT *client)
{
    if (!gpu_ready() || !swap_ready(client->right, client->bottom) || !texture_ready(g_vw, g_vh)) return FALSE;
    EnterCriticalSection(&g_lock);
    if (!g_frame || gpu.tex_w != g_vw || gpu.tex_h != g_vh) { /* the game changed mode meanwhile: next time */
        LeaveCriticalSection(&g_lock);
        return TRUE;
    }
    static unsigned uploaded_gen;
    if (uploaded_gen != gpu.tex_gen) {     /* a new texture: all of it */
        uploaded_gen = gpu.tex_gen;
        g_up_top = 0;
        g_up_bottom = g_vh;
    }
    if (g_up_bottom > g_up_top) {
        D3D11_BOX box = { 0, g_up_top, 0, g_vw, g_up_bottom, 1 };
        ID3D11DeviceContext_UpdateSubresource(gpu.ctx, (ID3D11Resource *)gpu.tex, 0, &box, g_frame + (size_t)g_up_top * g_vw,
                                              g_vw * 4, 0);
    }
    g_up_top = g_up_bottom = 0;
    LeaveCriticalSection(&g_lock);
    int dw = g_dst.right - g_dst.left, dh = g_dst.bottom - g_dst.top;
    Consts c = { (float)g_vw, (float)g_vh, (float)dw / g_vw, (float)dh / g_vh, cfg.filter };
    if (cfg.filter == FILTER_SHARP && (dw < g_vw || dh < g_vh)) c.filter = FILTER_SMOOTH; /* shrinking: average */
    ID3D11DeviceContext_UpdateSubresource(gpu.ctx, (ID3D11Resource *)gpu.cbuf, 0, NULL, &c, 0, 0);
    static const float black[4] = { 0, 0, 0, 1 };
    ID3D11DeviceContext_OMSetRenderTargets(gpu.ctx, 1, &gpu.rtv, NULL);
    ID3D11DeviceContext_ClearRenderTargetView(gpu.ctx, gpu.rtv, black);
    D3D11_VIEWPORT vp = { (float)g_dst.left, (float)g_dst.top, (float)dw, (float)dh, 0, 1 };
    ID3D11DeviceContext_RSSetViewports(gpu.ctx, 1, &vp);
    ID3D11DeviceContext_IASetPrimitiveTopology(gpu.ctx, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ID3D11DeviceContext_IASetInputLayout(gpu.ctx, NULL);
    ID3D11DeviceContext_VSSetShader(gpu.ctx, gpu.vs, NULL, 0);
    ID3D11DeviceContext_PSSetShader(gpu.ctx, gpu.ps, NULL, 0);
    ID3D11DeviceContext_PSSetConstantBuffers(gpu.ctx, 0, 1, &gpu.cbuf);
    ID3D11DeviceContext_PSSetSamplers(gpu.ctx, 0, 2, gpu.smp);
    ID3D11DeviceContext_PSSetShaderResources(gpu.ctx, 0, 1, &gpu.srv);
    ID3D11DeviceContext_Draw(gpu.ctx, 4, 0);
    HRESULT hr = IDXGISwapChain1_Present(gpu.swap, 1, 0); /* waits for the vsync: on our thread only */
    if (FAILED(hr)) log_once("GPU: Present failed (0x%08lx)", (unsigned long)hr);
    return TRUE;
}

static void gdi_show(const RECT *rc)
{
    BITMAPINFOHEADER bi = { sizeof bi, g_vw, -g_vh, 1, 32, BI_RGB };
    HDC dc = GetDC(g_view);
    HBRUSH black = GetStockObject(BLACK_BRUSH);
    RECT bars[4] = {
        { 0, 0, rc->right, g_dst.top }, { 0, g_dst.bottom, rc->right, rc->bottom },
        { 0, g_dst.top, g_dst.left, g_dst.bottom }, { g_dst.right, g_dst.top, rc->right, g_dst.bottom },
    };
    for (int i = 0; i < 4; i++) if (!IsRectEmpty(&bars[i])) FillRect(dc, &bars[i], black);
    SetStretchBltMode(dc, cfg.filter == FILTER_SMOOTH ? HALFTONE : COLORONCOLOR);
    SetBrushOrgEx(dc, 0, 0, NULL);
    EnterCriticalSection(&g_lock);
    bi.biWidth = g_vw;                  /* the size of g_frame, which may have changed since */
    bi.biHeight = -g_vh;
    if (g_frame)
        StretchDIBits(dc, g_dst.left, g_dst.top, g_dst.right - g_dst.left, g_dst.bottom - g_dst.top, 0, 0, g_vw, g_vh, g_frame,
                  (BITMAPINFO *)&bi, DIB_RGB_COLORS, SRCCOPY);
    LeaveCriticalSection(&g_lock);
    ReleaseDC(g_view, dc);
}

/* Shows g_frame (present thread only). */
static void show(void)
{
    if (!g_view || !g_frame || !IsWindow(g_view) || IsIconic(g_hwnd)) return;
    RECT rc;
    real_GetClientRect(g_view, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;
    static RECT last_client;
    if (!EqualRect(&rc, &last_client)) {
        last_client = rc;
        fit_picture();
    }
    if (!gpu_show(&rc)) gdi_show(&rc);
    g_presents++;
}

static BOOL convert_frame(void);
static BOOL g_dirty_show;               /* the window needs the picture again (painted, resized) even if unchanged */

static void request_show(void)
{
    InterlockedExchange(&g_dirty, 1);
    g_dirty_show = TRUE;
    SetEvent(g_wake);
}

static void save_shot_if_due(void);

static DWORD WINAPI present_thread(void *arg)
{
    LARGE_INTEGER freq, start, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&start);
    for (;;) {
        /* Cossacks keeps the pointer of one Lock of the primary surface and draws there for ever after (video
           memory on the cards of its time), without Lock or Unlock: the 8-bit primary is looked at every frame. */
        WaitForSingleObject(g_wake, 15);
        BOOL polled = g_front && g_front->bpp == 8;
        if (InterlockedExchange(&g_dirty, 0) | polled) {
            LONGLONG t0 = qpc();
            EnterCriticalSection(&g_lock);
            BOOL changed = convert_frame();
            if (!changed && polled && !g_dirty_show) {
                LeaveCriticalSection(&g_lock);
                goto stats;
            }
            g_dirty_show = FALSE;
            if (g_log_level >= 2 && g_frame) { /* statistics: how many different pictures the game shows */
                static DWORD last;
                DWORD h = 2166136261u;
                for (size_t i = 0; i < (size_t)g_vw * g_vh; i += 7) h = (h ^ g_frame[i]) * 16777619u;
                if (h != last) g_pictures++;
                last = h;
            }
            LeaveCriticalSection(&g_lock);
            g_convert_ticks += qpc() - t0;
            show();
        }
    stats:
        EnterCriticalSection(&g_lock);
        if (g_frame) save_shot_if_due();
        LeaveCriticalSection(&g_lock);
        QueryPerformanceCounter(&now);
        if (now.QuadPart - start.QuadPart >= 2 * freq.QuadPart) { /* statistics for the log */
            LONGLONG ticks = g_stat_ticks, px = g_stat_blt_px, conv = g_convert_ticks;
            g_stat_ticks = g_stat_blt_px = g_convert_ticks = 0;
            log_debug("2 s: %ld screen updates, %ld frames shown, %ld different; game: %ld blits (%lld kpixels), %ld locks, %ld GetDC; "
                      "%.0f ms in Blt; %.0f ms converting frames on our thread; %ld PeekMessage, %ld idle sleeps", InterlockedExchange(&g_updates, 0), InterlockedExchange(&g_presents, 0), InterlockedExchange(&g_pictures, 0),
                      InterlockedExchange(&g_stat_blts, 0), px / 1000, InterlockedExchange(&g_stat_locks, 0),
                      InterlockedExchange(&g_stat_dcs, 0), ticks * 1000.0 / freq.QuadPart,
                      conv * 1000.0 / freq.QuadPart, InterlockedExchange(&g_peeks, 0), InterlockedExchange(&g_idle_sleeps, 0));
            start = now;
        }
    }
}

/* ---- frames ---- */

/* Tests: with CS_SHOTS=n in the environment, every n seconds the shown frame is saved as shots\<ms>.bmp next
   to the game, so tests see the game even when its window is covered. */
static void save_shot_if_due(void)
{
    static DWORD every, next;
    if (!every) {
        char v[16];
        every = GetEnvironmentVariableA("CS_SHOTS", v, sizeof v) ? max(1, atoi(v)) * 1000 : MAXDWORD;
        next = GetTickCount() + every;
    }
    if (every == MAXDWORD || GetTickCount() < next) return;
    next = GetTickCount() + every;
    char path[MAX_PATH];
    GetModuleFileNameA(NULL, path, MAX_PATH);
    lstrcpyA(strrchr(path, '\\') + 1, "shots");
    CreateDirectoryA(path, NULL);
    wsprintfA(path + lstrlenA(path), "\\%06lu.bmp", log_ms());
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    BITMAPINFOHEADER ih = { sizeof ih, g_vw, -g_vh, 1, 32, BI_RGB };
    BITMAPFILEHEADER fh = { 0x4D42, sizeof fh + sizeof ih + g_vw * g_vh * 4, 0, 0, sizeof fh + sizeof ih };
    DWORD n;
    WriteFile(f, &fh, sizeof fh, &n, NULL);
    WriteFile(f, &ih, sizeof ih, &n, NULL);
    WriteFile(f, g_frame, g_vw * g_vh * 4, &n, NULL);
    CloseHandle(f);
}

/* g_frame and g_shadow for the virtual screen (under g_lock), black */
static BOOL frame_alloc(void)
{
    g_frame = calloc((size_t)g_vw * g_vh, 4);
    g_shadow = calloc((size_t)g_vw, g_vh);
    if (g_frame && g_shadow) return TRUE;
    free(g_frame);
    free(g_shadow);
    g_frame = NULL;
    g_shadow = NULL;
    return FALSE;
}

/* A movie frame (video.c), BGRA w x h, stretched to dst of the virtual screen: it goes straight into the picture,
   over what the game drew there (the movie's black screen) */
void present_video(const DWORD *bgra, int w, int h, const RECT *dst)
{
    EnterCriticalSection(&g_lock);
    if ((g_frame || frame_alloc()) && w > 0 && h > 0) {
        RECT r;
        RECT all = { 0, 0, g_vw, g_vh };
        IntersectRect(&r, dst, &all);
        int dw = dst->right - dst->left, dh = dst->bottom - dst->top;
        for (int y = r.top; y < r.bottom; y++) {
            const DWORD *src = bgra + (size_t)((y - dst->top) * h / dh) * w;
            DWORD *out = g_frame + (size_t)y * g_vw;
            for (int x = r.left; x < r.right; x++) out[x] = src[(x - dst->left) * w / dw];
        }
        if (r.bottom > r.top) {
            g_up_top = g_up_bottom > g_up_top ? min(g_up_top, (int)r.top) : r.top;
            g_up_bottom = max(g_up_bottom, (int)r.bottom);
        }
    }
    LeaveCriticalSection(&g_lock);
    request_show();
}

/* Converts the changed part of the primary surface into g_frame (present thread, under g_lock); TRUE if the
   picture changed. The game may be drawing into it meanwhile, as it would on a real primary surface. An 8-bit
   surface is compared row by row with the last conversion (see present_thread), whatever g_changed says. */
static BOOL convert_frame(void)
{
    Surface *front = g_front;
    if (!front || front->w != g_vw || front->h != g_vh) return FALSE;
    if (front->bpp != 8 && IsRectEmpty(&g_changed)) return FALSE;
    RECT r = g_changed;
    SetRectEmpty(&g_changed);
    BOOL fresh = !g_frame;
    if (fresh) {
        if (!frame_alloc()) return FALSE;
        SetRect(&r, 0, 0, g_vw, g_vh);
    }
    RECT all = { 0, 0, g_vw, g_vh };   /* a change from before a mode change may be larger */
    IntersectRect(&r, &r, &all);
    BOOL changed = FALSE;
    if (front->bpp == 16) {
        for (int y = r.top; y < r.bottom; y++) {
            const WORD *src = (const WORD *)(front->buf.bits + y * front->pitch);
            DWORD *dst = g_frame + (size_t)y * g_vw;
            for (int x = r.left; x < r.right; x++) {
                DWORD p = src[x], r5 = p >> 11, g6 = (p >> 5) & 63, b5 = p & 31;
                dst[x] = 0xFF000000 | (r5 << 19 | (r5 >> 2) << 16) | (g6 << 10 | (g6 >> 4) << 8) | (b5 << 3 | b5 >> 2);
            }
        }
        changed = r.bottom > r.top;
        if (changed) {
            g_up_top = g_up_bottom > g_up_top ? min(g_up_top, (int)r.top) : r.top;
            g_up_bottom = max(g_up_bottom, (int)r.bottom);
        }
    } else if (front->bpp == 8) {
        static DWORD last_lut[256];
        DWORD lut[256];
        const Palette *pal = front->pal;
        for (int i = 0; i < 256; i++)
            lut[i] = pal ? 0xFF000000 | pal->entries[i].peRed << 16 | pal->entries[i].peGreen << 8 | pal->entries[i].peBlue
                         : 0xFF000000 | i * 0x010101;
        BOOL all = fresh;               /* a new frame, or new colours: every row */
        if (memcmp(lut, last_lut, sizeof lut)) {
            memcpy(last_lut, lut, sizeof lut);
            all = TRUE;
        }
        int top = -1, bottom = 0;
        for (int y = 0; y < g_vh; y++) {
            const BYTE *src = front->buf.bits + y * front->pitch;
            BYTE *shadow = g_shadow + (size_t)y * g_vw;
            if (!all && !memcmp(src, shadow, g_vw)) continue;
            memcpy(shadow, src, g_vw);
            DWORD *dst = g_frame + (size_t)y * g_vw;
            for (int x = 0; x < g_vw; x++) dst[x] = lut[shadow[x]];
            if (top < 0) top = y;
            bottom = y + 1;
        }
        changed = top >= 0;
        if (changed) {
            g_up_top = g_up_bottom > g_up_top ? min(g_up_top, top) : top;
            g_up_bottom = max(g_up_bottom, bottom);
        }
    } else {
        log_once("present: %d-bit primary surface not supported", front->bpp);
    }
    return changed;
}

/* Game thread: the primary surface changed (in `changed`, NULL: anywhere). */
void present_frame(Surface *front, const RECT *changed)
{
    if (!g_hwnd || front->w != g_vw || front->h != g_vh) return;
    RECT r = { 0, 0, g_vw, g_vh };
    if (changed && !IntersectRect(&r, &r, changed)) return;
    EnterCriticalSection(&g_lock);
    g_front = front;
    UnionRect(&g_changed, &g_changed, &r);
    LeaveCriticalSection(&g_lock);
    InterlockedIncrement(&g_updates);
    confine_cursor();
    request_show();
}

/* The surface is being destroyed. */
void present_forget(Surface *s)
{
    EnterCriticalSection(&g_lock);
    if (g_front == s) g_front = NULL;
    LeaveCriticalSection(&g_lock);
}

/* ---- the game window ---- */

static BOOL is_alt_enter(UINT msg, WPARAM wp, LPARAM lp)
{
    return msg == WM_SYSKEYDOWN && wp == VK_RETURN && (lp & (1 << 29)) && !(lp & (1 << 30));
}

static void toggle_window(void) /* Alt+Enter: full screen <-> window */
{
    cfg.windowed = !cfg.windowed;
    log_line("Alt+Enter: %s", cfg.windowed ? "window" : "full screen");
    place_window();
    request_show();
}

static LRESULT CALLBACK game_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_SYSKEYDOWN:
        if (is_alt_enter(msg, wp, lp)) {
            toggle_window();
            return 0;
        }
        break;
    case WM_SYSCHAR:
        if (wp == VK_RETURN) return 0;
        break;
    case WM_SIZE:
    case WM_PAINT: {
        LRESULT r = CallWindowProcA(g_game_proc, h, msg, wp, lp);
        if (msg == WM_PAINT) ValidateRect(h, NULL);
        request_show();
        return r;
    }
    case WM_ERASEBKGND:
        return 1;
    /* WM_ACTIVATEAPP goes to the game as it is: inactive, Cossacks pauses (0x9c8364 = 0); active again, it sets
       its display mode again (FUN_0044f483) and redraws. */
    case WM_ACTIVATEAPP: {
        /* Cossacks sets its display mode again at every WM_ACTIVATEAPP(TRUE) (FUN_0044a9d2): one while it is
           active already (the compatibility shim's at the start, our tests' on the hidden desktop) would undo the
           640x480 mode of a movie. Windows never sends two in a row. */
        static int active = -1;
        log_debug("WM_ACTIVATEAPP %u%s", (unsigned)wp, wp && active == 1 ? " (active already: not passed on)" : "");
        if (wp && active == 1) return 0;
        active = wp != 0;
        break;
    }
    case WM_WINDOWPOSCHANGING: {
        WINDOWPOS *wp_ = (WINDOWPOS *)lp, in = *wp_;
        LRESULT r = CallWindowProcA(g_game_proc, h, msg, wp, lp);
        log_debug("WM_WINDOWPOSCHANGING %d,%d %dx%d flags 0x%x%s => %d,%d %dx%d flags 0x%x", in.x, in.y, in.cx, in.cy, in.flags,
                  g_placing ? " (ours)" : "", wp_->x, wp_->y, wp_->cx, wp_->cy, wp_->flags);
        return r;
    }
    }
    return CallWindowProcA(g_game_proc, h, msg, wp, lp);
}

static void log_tree(HWND h, int depth)
{
    char cls[64], title[64];
    RECT r;
    GetClassNameA(h, cls, sizeof cls);
    GetWindowTextA(h, title, sizeof title);
    real_GetWindowRect(h, &r);
    log_line("%*swindow %p %s \"%s\" style 0x%08lx ex 0x%08lx at %s%s", depth * 2, "", h, cls, title, GetWindowLongA(h, GWL_STYLE),
             GetWindowLongA(h, GWL_EXSTYLE), fmt_rect(&r), IsWindowVisible(h) ? "" : " (hidden)");
    for (HWND c = GetWindow(h, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT)) log_tree(c, depth + 1);
}

/* Tests: CS_TEST_SCRIPT="<s>:<action>;..." posts input to the game window, <s> seconds after its first display
   mode, in virtual screen coordinates: "click x,y", "rclick x,y", "move x,y", "key <vk>" (decimal), "text abc".
   Posted messages only: the real mouse and keyboard are never used. */
static DWORD WINAPI script_thread(void *arg)
{
    char script[2048];
    if (!GetEnvironmentVariableA("CS_TEST_SCRIPT", script, sizeof script)) return 0;
    DWORD start = GetTickCount();
    for (char *item = strtok(script, ";"); item; item = strtok(NULL, ";")) {
        double t = atof(item);
        char *a = strchr(item, ':');
        if (!a) continue;
        a++;
        while ((LONG)(GetTickCount() - start) < (LONG)(t * 1000)) Sleep(20);
        char verb[16] = "";
        int x = 0, y = 0;
        sscanf(a, "%15s %d,%d", verb, &x, &y);
        log_line("test script %.1f s: %s", t, a);
        HWND h = g_hwnd;
        EnterCriticalSection(&g_lock);
        POINT c = to_client((POINT){ x, y });
        LeaveCriticalSection(&g_lock);
        LPARAM at = MAKELPARAM(c.x, c.y);
        if (!lstrcmpA(verb, "move")) {
            PostMessageA(h, WM_MOUSEMOVE, 0, at);
        } else if (!lstrcmpA(verb, "click")) {
            PostMessageA(h, WM_MOUSEMOVE, 0, at);
            Sleep(60);
            PostMessageA(h, WM_LBUTTONDOWN, MK_LBUTTON, at);
            Sleep(120);
            PostMessageA(h, WM_LBUTTONUP, 0, at);
        } else if (!lstrcmpA(verb, "rclick")) {
            PostMessageA(h, WM_MOUSEMOVE, 0, at);
            Sleep(60);
            PostMessageA(h, WM_RBUTTONDOWN, MK_RBUTTON, at);
            Sleep(120);
            PostMessageA(h, WM_RBUTTONUP, 0, at);
        } else if (!lstrcmpA(verb, "key")) {
            UINT sc = MapVirtualKeyA(x, MAPVK_VK_TO_VSC);
            PostMessageA(h, WM_KEYDOWN, x, 1 | sc << 16);
            Sleep(80);
            PostMessageA(h, WM_KEYUP, x, 1 | sc << 16 | 3u << 30);
        } else if (!lstrcmpA(verb, "altenter")) {
            PostMessageA(h, WM_SYSKEYDOWN, VK_RETURN, 1 | MapVirtualKeyA(VK_RETURN, MAPVK_VK_TO_VSC) << 16 | 1 << 29);
        } else if (!lstrcmpA(verb, "deactivate") || !lstrcmpA(verb, "activate")) { /* Alt+Tab away and back */
            PostMessageA(h, WM_ACTIVATEAPP, verb[0] == 'a', 0);
        } else if (!lstrcmpA(verb, "text")) {
            for (const char *p = a + 5; *p; p++) {
                SHORT vk = VkKeyScanA(*p);
                UINT sc = MapVirtualKeyA(LOBYTE(vk), MAPVK_VK_TO_VSC);
                PostMessageA(h, WM_KEYDOWN, LOBYTE(vk), 1 | sc << 16);
                PostMessageA(h, WM_CHAR, (BYTE)*p, 1 | sc << 16);
                PostMessageA(h, WM_KEYUP, LOBYTE(vk), 1 | sc << 16 | 3u << 30);
                Sleep(60);
            }
        }
    }
    return 0;
}

void present_set_mode(HWND hwnd, int w, int h)
{
    if (!hwnd) {
        log_line("SetDisplayMode before SetCooperativeLevel: no window to show the game in");
        return;
    }
    if (!g_wake) {
        g_wake = CreateEventA(NULL, FALSE, FALSE, NULL);
        CloseHandle(CreateThread(NULL, 0, present_thread, NULL, 0, NULL));
    }
    EnterCriticalSection(&g_lock);
    if (w != g_vw || h != g_vh) {
        free(g_frame);
        free(g_shadow);
        g_frame = NULL;
        g_shadow = NULL;
    }
    g_vw = w;
    g_vh = h;
    LeaveCriticalSection(&g_lock);
    if (g_hwnd != hwnd) {
        g_hwnd = hwnd;
        g_view = hwnd;
        g_game_proc = (WNDPROC)SetWindowLongPtrA(hwnd, GWLP_WNDPROC, (LONG_PTR)game_proc);
    }
    place_window();
    log_line("virtual screen %dx%d shown at %s in the window", w, h, fmt_rect(&g_dst));
    static BOOL script_started;
    if (g_test_input && !script_started) {
        /* the game runs only while it is the active application (0x9c8364, set by WM_ACTIVATEAPP); a test window
           on its hidden desktop is never activated */
        script_started = TRUE;
        PostMessageA(hwnd, WM_ACTIVATEAPP, TRUE, 0);
        CloseHandle(CreateThread(NULL, 0, script_thread, NULL, 0, NULL));
    }
    if (g_log_level >= 2) log_tree(g_hwnd, 0);
}

/* ---- hooks on the game modules' user32 imports ---- */

/* the form and its child windows: for the game they are all the whole virtual screen (children at 0,0) */
static BOOL is_game(HWND h) { return g_hwnd && h && (h == g_hwnd || IsChild(g_hwnd, h)); }
static BOOL is_screen(HWND h) { return !h || h == GetDesktopWindow(); }

/* The game's window stays where we put them: it believes it is the whole screen at the mode size. Z-order and
   showing still work. */
static BOOL WINAPI my_SetWindowPos(HWND h, HWND after, int x, int y, int cx, int cy, UINT flags)
{
    if (is_game(h)) {
        log_debug("game SetWindowPos %p %d,%d %dx%d flags 0x%x: keeping our placement", h, x, y, cx, cy, flags);
        flags |= SWP_NOMOVE | SWP_NOSIZE;
    }
    if (g_test_input) flags |= SWP_NOACTIVATE | SWP_NOZORDER;
    return real_SetWindowPos(h, after, x, y, cx, cy, flags);
}

static BOOL WINAPI my_ShowWindow(HWND h, int cmd)
{
    if (g_test_input && (cmd == SW_SHOW || cmd == SW_SHOWNORMAL || cmd == SW_RESTORE || cmd == SW_SHOWDEFAULT))
        cmd = SW_SHOWNOACTIVATE;
    else if (g_test_input && cmd == SW_SHOWMAXIMIZED)
        cmd = SW_SHOWNA;
    return real_ShowWindow(h, cmd);
}

static BOOL WINAPI my_SetForegroundWindow(HWND h) { return g_test_input ? TRUE : real_SetForegroundWindow(h); }
static BOOL WINAPI my_BringWindowToTop(HWND h) { return g_test_input ? TRUE : real_BringWindowToTop(h); }

static BOOL WINAPI my_MoveWindow(HWND h, int x, int y, int cx, int cy, BOOL repaint)
{
    if (is_game(h)) {
        log_debug("game MoveWindow %d,%d %dx%d: keeping our placement", x, y, cx, cy);
        return TRUE;
    }
    return real_MoveWindow(h, x, y, cx, cy, repaint);
}

static BOOL WINAPI my_GetCursorPos(POINT *p)
{
    if (g_test_input && g_hwnd) {
        *p = g_test_pos;
        return TRUE;
    }
    if (!g_hwnd) return real_GetCursorPos(p);
    *p = cursor_virtual();
    return TRUE;
}

/* The game centres the cursor when a menu or a game starts. The cursor is the whole session's: it is moved only
   while the game is in front, and never in tests (hidden desktop, the user is working meanwhile). */
static BOOL WINAPI my_SetCursorPos(int x, int y)
{
    if (g_test_input) {
        g_test_pos.x = x;
        g_test_pos.y = y;
        return TRUE;
    }
    if (!g_hwnd) return real_SetCursorPos(x, y);
    if (GetForegroundWindow() != g_hwnd) return TRUE;
    POINT s = to_screen((POINT){ x, y });
    return real_SetCursorPos(s.x, s.y);
}

static DWORD WINAPI my_GetMessagePos(void)
{
    if (g_test_input && g_hwnd) return MAKELONG(g_test_pos.x, g_test_pos.y);
    if (!g_hwnd) return real_GetMessagePos();
    POINT v = cursor_virtual();
    return MAKELONG(v.x, v.y);
}

/* The game window is the whole virtual screen: screen, client and virtual coordinates are the same. */
static BOOL WINAPI my_ScreenToClient(HWND h, POINT *p) { return is_game(h) ? TRUE : real_ScreenToClient(h, p); }
static BOOL WINAPI my_ClientToScreen(HWND h, POINT *p) { return is_game(h) ? TRUE : real_ClientToScreen(h, p); }

static int WINAPI my_MapWindowPoints(HWND from, HWND to, POINT *p, UINT n)
{
    if ((is_game(from) && (is_screen(to) || is_game(to))) || (is_game(to) && is_screen(from))) return 0;
    return real_MapWindowPoints(from, to, p, n);
}

static BOOL WINAPI my_GetClientRect(HWND h, RECT *r)
{
    if (!is_game(h)) return real_GetClientRect(h, r);
    SetRect(r, 0, 0, g_vw, g_vh);
    return TRUE;
}

static BOOL WINAPI my_GetWindowRect(HWND h, RECT *r)
{
    if (!is_game(h)) return real_GetWindowRect(h, r);
    SetRect(r, 0, 0, g_vw, g_vh);
    return TRUE;
}

static HWND WINAPI my_WindowFromPoint(POINT p)
{
    if (!g_hwnd) return real_WindowFromPoint(p);
    return real_WindowFromPoint(to_screen(p));
}

static int WINAPI my_GetSystemMetrics(int i)
{
    if (g_hwnd && (i == SM_CXSCREEN || i == SM_CXFULLSCREEN || i == SM_CXVIRTUALSCREEN)) return g_vw;
    if (g_hwnd && (i == SM_CYSCREEN || i == SM_CYFULLSCREEN || i == SM_CYVIRTUALSCREEN)) return g_vh;
    return real_GetSystemMetrics(i);
}

/* The game clips the cursor to its screen (FUN_0044ca0d). The clip is the whole session's: confine_cursor alone
   sets it, in full screen with [mouse] capture=1 while the game is in front, never in tests. */
static BOOL WINAPI my_ClipCursor(const RECT *r)
{
    (void)r;
    return TRUE;
}

/* Mouse messages of the game window come in client coordinates of the real window: make them virtual. */
/* A message the game takes from its queue: mouse coordinates in the virtual screen. Alt+Enter is ours (the game
   reads its keys from the queue without dispatching them): it becomes WM_NULL, handled when it leaves the queue. */
static void fix_message(MSG *m, BOOL removed)
{
    if (!g_hwnd) return;
    if (is_game(m->hwnd) && (is_alt_enter(m->message, m->wParam, m->lParam) ||
                             (m->message == WM_SYSCHAR && m->wParam == VK_RETURN))) {
        if (removed && m->message == WM_SYSKEYDOWN) toggle_window();
        m->message = WM_NULL;
        return;
    }
    if (m->message >= WM_MOUSEFIRST && m->message <= WM_MOUSELAST && m->message != WM_MOUSEWHEEL && is_game(m->hwnd)) {
        POINT v = to_virtual((POINT){ (short)LOWORD(m->lParam), (short)HIWORD(m->lParam) });
        m->lParam = MAKELPARAM(v.x, v.y);
        if (g_test_input && removed) {
            g_test_pos = v;
            switch (m->message) {
            case WM_LBUTTONDOWN: g_test_buttons[0] = TRUE; break;
            case WM_LBUTTONUP: g_test_buttons[0] = FALSE; break;
            case WM_RBUTTONDOWN: g_test_buttons[1] = TRUE; break;
            case WM_RBUTTONUP: g_test_buttons[1] = FALSE; break;
            }
        }
    }
    if (g_test_input) {
        m->pt = g_test_pos;
        return;
    }
    POINT pt = m->pt;
    real_ScreenToClient(g_hwnd, &pt);
    m->pt = to_virtual(pt);
}

/* Cossacks waits for the next game turn (and in its menus for the next frame) spinning on PeekMessageA and
   GetTickCount (FUN_0044d701): a whole core busy. An empty queue asked again within half a millisecond is that
   loop, and gets a 1 ms sleep (timer resolution 1 ms, see present_install_hooks): the turn ends just as on time. */

static void idle_if_spinning(void)
{
    static LONGLONG freq, last;
    if (!freq) {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        freq = f.QuadPart;
    }
    LONGLONG now = qpc();
    if (now - last < freq / 2000) {
        InterlockedIncrement(&g_idle_sleeps);
        Sleep(1);
    }
    last = qpc();
}

static BOOL WINAPI my_PeekMessageA(MSG *m, HWND h, UINT mn, UINT mx, UINT rm)
{
    BOOL r = real_PeekMessageA(m, h, mn, mx, rm);
    InterlockedIncrement(&g_peeks);
    if (g_hwnd) confine_cursor();
    if (r) fix_message(m, (rm & PM_REMOVE) != 0);
    else idle_if_spinning();
    return r;
}

static BOOL WINAPI my_GetMessageA(MSG *m, HWND h, UINT mn, UINT mx)
{
    BOOL r = real_GetMessageA(m, h, mn, mx);
    if (r > 0) fix_message(m, TRUE);
    return r;
}

/* The game polls the mouse buttons and some keys with GetAsyncKeyState, which sees them wherever they are pressed:
   while another window is in front, nothing is pressed for the game. */
static SHORT WINAPI my_GetAsyncKeyState(int vk)
{
    if (g_test_input) {
        if (vk == VK_LBUTTON) return g_test_buttons[0] ? (SHORT)0x8000 : 0;
        if (vk == VK_RBUTTON) return g_test_buttons[1] ? (SHORT)0x8000 : 0;
        return 0;
    }
    if (g_hwnd && GetForegroundWindow() != g_hwnd) return 0;
    return real_GetAsyncKeyState(vk);
}

#define HOOK(mod, fn) hook_iat(mod, "user32.dll", #fn, my_##fn, (void **)&real_##fn)

void present_install_hooks(HMODULE mod)
{
    timeBeginPeriod(1); /* Sleep(1) of idle_if_spinning lasts 1 ms, not 15.6 */
    HOOK(mod, SetWindowPos);
    HOOK(mod, MoveWindow);
    HOOK(mod, GetCursorPos);
    HOOK(mod, SetCursorPos);
    HOOK(mod, ClipCursor);
    HOOK(mod, ScreenToClient);
    HOOK(mod, ClientToScreen);
    HOOK(mod, MapWindowPoints);
    HOOK(mod, GetClientRect);
    HOOK(mod, GetWindowRect);
    HOOK(mod, GetMessagePos);
    HOOK(mod, WindowFromPoint);
    HOOK(mod, GetSystemMetrics);
    HOOK(mod, PeekMessageA);
    HOOK(mod, GetMessageA);
    HOOK(mod, GetAsyncKeyState);
    HOOK(mod, ShowWindow);
    HOOK(mod, SetForegroundWindow);
    HOOK(mod, BringWindowToTop);
    /* the functions we call ourselves, whatever the modules import */
    HMODULE u = GetModuleHandleA("user32.dll");
#define REAL(fn) if (!real_##fn) real_##fn = (void *)GetProcAddress(u, #fn)
    REAL(SetWindowPos); REAL(MoveWindow); REAL(GetCursorPos); REAL(SetCursorPos); REAL(ClipCursor);
    REAL(ScreenToClient); REAL(ClientToScreen); REAL(MapWindowPoints); REAL(GetClientRect); REAL(GetWindowRect);
    REAL(GetMessagePos); REAL(WindowFromPoint); REAL(GetSystemMetrics); REAL(PeekMessageA); REAL(GetMessageA);
    REAL(GetAsyncKeyState); REAL(ShowWindow); REAL(SetForegroundWindow); REAL(BringWindowToTop);
#undef REAL
}
