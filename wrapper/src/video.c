/* The game's MCI "AVIVideo" device, for the movies of the CD (Video\cdv.avi, LOGO.avi, kz.avi: Cinepak, PCM).
   Cossacks plays them with MCI into its own window (FUN_0054d470: open, window, put, play with notify; FUN_0054d659:
   close) after setting 640x480x16, and waits for MM_MCINOTIFY (FUN_0044a662). MCI's player draws with GDI into the
   window, which our Direct3D picture covers: here the movie is decoded with Video for Windows (AVIStreamGetFrame,
   the system's Cinepak codec), its frames go into our virtual screen at the MCI_PUT rectangle (present_video) and
   its sound to waveOut. At its end the game gets MM_MCINOTIFY(MCI_NOTIFY_SUCCESSFUL) as from MCI. */
#include "dd.h"
#include "video.h"
#include <vfw.h>
#include <stdlib.h>

#define VIDEO_ID 0x7A01                 /* our device id: CD audio emulation uses another */

static MCIERROR (WINAPI *real_mciSendCommandA)(MCIDEVICEID, UINT, DWORD_PTR, DWORD_PTR);
static BOOL g_mute;

static struct {
    BOOL open;
    char path[MAX_PATH];
    RECT put;                           /* where in the virtual screen, MCI_PUT: left, top, width, height */
    HANDLE thread;
    volatile LONG stop;
    HWND notify;                        /* MM_MCINOTIFY goes there at the end, 0: no notify */
} v;

static DWORD *frame_bgra(const BITMAPINFOHEADER *bi, DWORD *out)
{
    int w = bi->biWidth, h = abs(bi->biHeight), bpp = bi->biBitCount;
    const BYTE *bits = (const BYTE *)bi + bi->biSize + bi->biClrUsed * 4;
    int pitch = ((w * bpp / 8) + 3) & ~3;
    for (int y = 0; y < h; y++) {
        const BYTE *src = bits + (size_t)(bi->biHeight > 0 ? h - 1 - y : y) * pitch;
        DWORD *dst = out + (size_t)y * w;
        if (bpp == 32) {
            for (int x = 0; x < w; x++) dst[x] = ((const DWORD *)src)[x] | 0xFF000000;
        } else if (bpp == 24) {
            for (int x = 0; x < w; x++) dst[x] = 0xFF000000 | src[x * 3 + 2] << 16 | src[x * 3 + 1] << 8 | src[x * 3];
        } else if (bpp == 16) {         /* 555 */
            for (int x = 0; x < w; x++) {
                WORD p = ((const WORD *)src)[x];
                DWORD r = p >> 10 & 31, g = p >> 5 & 31, b = p & 31;
                dst[x] = 0xFF000000 | (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2);
            }
        }
    }
    return out;
}

static DWORD WINAPI play_thread(void *arg)
{
    (void)arg;
    PAVISTREAM vid = NULL, aud = NULL;
    PGETFRAME gf = NULL;
    HWAVEOUT wo = NULL;
    WAVEHDR wh = { 0 };
    BYTE *sound = NULL;
    DWORD *pic = NULL;
    BOOL finished = FALSE;

    AVIFileInit();
    if (AVIStreamOpenFromFileA(&vid, v.path, streamtypeVIDEO, 0, OF_READ, NULL)) {
        log_line("video %s: cannot open", v.path);
        goto done;
    }
    AVISTREAMINFOA si;
    AVIStreamInfoA(vid, &si, sizeof si);
    int w = si.rcFrame.right - si.rcFrame.left, h = si.rcFrame.bottom - si.rcFrame.top;
    static const WORD depths[] = { 32, 24, 16 };
    for (int i = 0; i < ARRAYSIZE(depths) && !gf; i++) {
        BITMAPINFOHEADER want = { sizeof want, w, h, 1, depths[i], BI_RGB };
        gf = AVIStreamGetFrameOpen(vid, &want);
    }
    if (!gf) {
        log_line("video %s: no decompressor for %.4s", v.path, (char *)&si.fccHandler);
        goto done;
    }
    LONG frames = AVIStreamLength(vid);
    pic = malloc((size_t)w * h * 4);
    if (!pic) goto done;

    if (!AVIStreamOpenFromFileA(&aud, v.path, streamtypeAUDIO, 0, OF_READ, NULL)) {
        LONG fsize = 0;
        AVIStreamReadFormat(aud, 0, NULL, &fsize);
        WAVEFORMATEX *wf = calloc(1, max(fsize, (LONG)sizeof(WAVEFORMATEX)));
        LONG bytes = 0, samples = 0, len = AVIStreamLength(aud);
        if (wf && !AVIStreamReadFormat(aud, 0, wf, &fsize) && !AVIStreamRead(aud, 0, len, NULL, 0, &bytes, &samples) &&
            bytes > 0 && (sound = malloc(bytes)) && !AVIStreamRead(aud, 0, len, sound, bytes, &bytes, &samples) &&
            waveOutOpen(&wo, WAVE_MAPPER, wf, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) {
            /* tests: the same path, silent. Never waveOutSetVolume: Windows keeps that as the exe's own volume in its
               mixer, and every later start of that dmcr.exe was mute for the player too. */
            if (g_mute) memset(sound, wf->wFormatTag == WAVE_FORMAT_PCM && wf->wBitsPerSample == 8 ? 0x80 : 0, bytes);
            wh.lpData = (LPSTR)sound;
            wh.dwBufferLength = bytes;
            waveOutPrepareHeader(wo, &wh, sizeof wh);
        } else {
            wo = NULL;
        }
        free(wf);
    }
    log_line("video %s: %dx%d, %ld frames, %s, shown at [%ld,%ld %ldx%ld]", v.path, w, h, frames,
             wo ? (g_mute ? "with sound (muted)" : "with sound") : "no sound", v.put.left, v.put.top, v.put.right, v.put.bottom);

    LARGE_INTEGER freq, t0, now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    if (wo) waveOutWrite(wo, &wh, sizeof wh);
    LONG shown = -1;
    RECT dst = { v.put.left, v.put.top, v.put.left + v.put.right, v.put.top + v.put.bottom };
    while (!v.stop) {
        QueryPerformanceCounter(&now);
        LONG ms = (LONG)((now.QuadPart - t0.QuadPart) * 1000 / freq.QuadPart);
        LONG f = AVIStreamTimeToSample(vid, ms);
        if (f >= frames) {
            finished = TRUE;
            break;
        }
        if (f != shown) {
            const BITMAPINFOHEADER *bi = AVIStreamGetFrame(gf, f);
            if (bi) present_video(frame_bgra(bi, pic), w, h, &dst);
            shown = f;
        }
        Sleep(5);
    }
    /* the sound may last a little longer than the pictures */
    while (finished && wo && !v.stop && !(wh.dwFlags & WHDR_DONE)) Sleep(10);

done:
    if (wo) {
        waveOutReset(wo);
        waveOutUnprepareHeader(wo, &wh, sizeof wh);
        waveOutClose(wo);
    }
    free(sound);
    free(pic);
    if (gf) AVIStreamGetFrameClose(gf);
    if (aud) AVIStreamRelease(aud);
    if (vid) AVIStreamRelease(vid);
    AVIFileExit();
    if (!v.stop && v.notify) {
        log_line("video %s: %s", v.path, finished ? "ended" : "not played");
        PostMessageA(v.notify, MM_MCINOTIFY, MCI_NOTIFY_SUCCESSFUL, VIDEO_ID);
    }
    return 0;
}

static void stop(void)
{
    if (!v.thread) return;
    InterlockedExchange(&v.stop, 1);
    WaitForSingleObject(v.thread, INFINITE);
    CloseHandle(v.thread);
    v.thread = NULL;
}

static MCIERROR WINAPI my_mciSendCommandA(MCIDEVICEID id, UINT msg, DWORD_PTR flags, DWORD_PTR param)
{
    if (msg == MCI_OPEN && (flags & MCI_OPEN_TYPE) && !(flags & MCI_OPEN_TYPE_ID) && param) {
        MCI_OPEN_PARMSA *p = (MCI_OPEN_PARMSA *)param;
        if (p->lpstrDeviceType && !lstrcmpiA(p->lpstrDeviceType, "AVIVideo") && (flags & MCI_OPEN_ELEMENT)) {
            stop();
            memset(&v, 0, sizeof v);
            v.open = TRUE;
            GetFullPathNameA(p->lpstrElementName, MAX_PATH, v.path, NULL);
            SetRect(&v.put, 0, 0, 640, 480);
            p->wDeviceID = VIDEO_ID;
            return 0;
        }
    }
    if (id != VIDEO_ID || !v.open) return real_mciSendCommandA(id, msg, flags, param);
    switch (msg) {
    case MCI_PUT:
        if ((flags & MCI_ANIM_RECT) && param) v.put = ((MCI_ANIM_RECT_PARMS *)param)->rc; /* = MCI_DGV_RECT */
        return 0;
    case MCI_PLAY:
        stop();
        v.stop = 0;
        v.notify = (flags & MCI_NOTIFY) && param ? (HWND)((MCI_PLAY_PARMS *)param)->dwCallback : NULL;
        v.thread = CreateThread(NULL, 0, play_thread, NULL, 0, NULL);
        return 0;
    case MCI_STOP:
        stop();
        return 0;
    case MCI_CLOSE:
        stop();
        v.open = FALSE;
        return 0;
    default:                            /* MCI_WINDOW and the like: nothing to do */
        return 0;
    }
}

void video_install(HMODULE game, BOOL mute)
{
    g_mute = mute;
    hook_iat(game, "WINMM.DLL", "mciSendCommandA", my_mciSendCommandA, (void **)&real_mciSendCommandA);
}
