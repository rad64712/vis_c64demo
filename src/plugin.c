/* Winamp glue: header, module, window. Draws an oscilloscope for now. */
#include "vis_api.h"
#include "audio.h"
#include "fb.h"
#include "overlay.h"
#include "recorder.h"
#include <mmsystem.h>
#include <stdio.h>

#define DEFAULT_SCALE 2
#define SAMPLES 576

#ifdef _DEBUG
#define DEBUG_KEYS 1 /* F8 records, and the overlay starts switched on */
#else
#define DEBUG_KEYS 0
#endif

static const char CLASS_NAME[] = "C64DemoVis";
static const char TITLE[] = "C64 Demo";

static void config(winampVisModule *mod);
static int init(winampVisModule *mod);
static int render(winampVisModule *mod);
static void quit(winampVisModule *mod);

/* Winamp creates one instance of the plugin at a time. */
static struct {
    HINSTANCE inst;
    HWND winamp;
    HWND hwnd;       /* NULL once the window is destroyed */
    ATOM cls;
    HDC dc;          /* memory DC that holds the DIB */
    HBITMAP dib;
    HGDIOBJ old_bmp;
    DWORD *pixels;   /* top-down, FB_W * FB_H */
    Framebuffer fb;
    Audio audio;
    Overlay overlay;
    BOOL show_overlay;
    LARGE_INTEGER last_frame; /* 0 before the first one */
    BOOL fine_timer; /* timeBeginPeriod(1) is active */
    BOOL quitting;
} g;

static winampVisModule g_module = {
    "C64 Demo",
    NULL, NULL, 0, 0, /* hwndParent, hDllInstance, sRate, nCh: set by Winamp */
    20,               /* latencyMs */
    20,               /* delayMs */
    2,                /* spectrumNch */
    2,                /* waveformNch */
    {{0}}, {{0}},
    config, init, render, quit,
    NULL
};

static winampVisModule *get_module(int index)
{
    return index == 0 ? &g_module : NULL;
}

static winampVisHeader g_header = { VIS_HDRVER, "C64 Demo Visualization", get_module };

__declspec(dllexport) winampVisHeader *winampVisGetHeader(void)
{
    return &g_header;
}

/* ---- drawing ---- */

/* Continues the border color of each raster line to the window edges. */
static void fill_margins(HDC dc, int cw, int ch, int x, int y, int scale)
{
    int right = x + FB_W * scale, line, next;
    HGDIOBJ old = SelectObject(dc, GetStockObject(DC_BRUSH));

    for (line = 0; line < FB_H; line = next) {
        DWORD rgb = fb_palette[g.fb.border[line] & 15];
        int top, height;

        for (next = line + 1; next < FB_H && g.fb.border[next] == g.fb.border[line]; next++)
            ;
        top = line == 0 ? 0 : y + line * scale;
        height = (next == FB_H ? ch : y + next * scale) - top;
        SetDCBrushColor(dc, RGB(rgb >> 16 & 255, rgb >> 8 & 255, rgb & 255));
        if (x > 0)
            PatBlt(dc, 0, top, x, height, PATCOPY);
        if (right < cw)
            PatBlt(dc, right, top, cw - right, height, PATCOPY);
        if (line == 0 && y > 0)
            PatBlt(dc, 0, 0, cw, y, PATCOPY);
        if (next == FB_H && y + FB_H * scale < ch)
            PatBlt(dc, 0, y + FB_H * scale, cw, ch - y - FB_H * scale, PATCOPY);
    }
    if (old)
        SelectObject(dc, old);
}

/* Copies the picture to a window-sized DC at a whole-number scale. */
static void present(HDC dc, HWND hwnd)
{
    RECT rc;
    int scale, x, y;

    if (!g.dc || !GetClientRect(hwnd, &rc))
        return;
    scale = max(1, min(rc.right / FB_W, rc.bottom / FB_H));
    x = (rc.right - FB_W * scale) / 2;
    y = (rc.bottom - FB_H * scale) / 2;
    fill_margins(dc, rc.right, rc.bottom, x, y, scale);
    SetStretchBltMode(dc, COLORONCOLOR);
    StretchBlt(dc, x, y, FB_W * scale, FB_H * scale, g.dc, 0, 0, FB_W, FB_H, SRCCOPY);
}

/* Each column spans every sample it covers plus the last one of the column
** before, so the trace has no gaps and no peak is skipped. */
static void draw_trace(const unsigned char *data, int center, int half, int color)
{
    int x, i = 0;

    for (x = 0; x < SCREEN_W; x++) {
        int last = x * (SAMPLES - 1) / (SCREEN_W - 1);
        int lo = 127, hi = -128, y0, y1;

        for (;; i++) {
            /* Declared unsigned in vis.h, but the samples are signed. */
            int s = (signed char)data[i];
            if (s < lo) lo = s;
            if (s > hi) hi = s;
            if (i >= last)
                break;
        }
        y0 = center - hi * half / 128;
        y1 = center - lo * half / 128;
        fb_rect(&g.fb, x, y0, 1, y1 - y0 + 1, color);
    }
}

static void draw_picture(const winampVisModule *mod)
{
    fb_set_colors(&g.fb, C64_LIGHT_BLUE, C64_BLUE);
    fb_clear(&g.fb);
    if (g.show_overlay)
        overlay_draw(&g.overlay, &g.audio, &g.fb);
    if (mod->nCh < 2) {
        draw_trace(mod->waveformData[0], SCREEN_H / 2, SCREEN_H / 2 - 4, C64_LIGHT_GREEN);
    } else {
        draw_trace(mod->waveformData[0], SCREEN_H / 4, SCREEN_H / 4 - 4, C64_LIGHT_GREEN);
        draw_trace(mod->waveformData[1], SCREEN_H * 3 / 4, SCREEN_H / 4 - 4, C64_YELLOW);
    }
    fb_cover_border(&g.fb);
    GdiFlush(); /* GDI must be done with the DIB before we write to it */
    fb_to_rgb(&g.fb, g.pixels);
}

#ifdef _DEBUG
static void show_frame_rate(void)
{
    static LARGE_INTEGER start;
    static int frames;
    LARGE_INTEGER now, freq;
    double seconds;

    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    seconds = (double)(now.QuadPart - start.QuadPart) / (double)freq.QuadPart;
    frames++;
    if (seconds >= 1.0) {
        /* A long gap means the plugin was stopped in between. */
        if (seconds < 3.0) {
            char text[64];
            snprintf(text, sizeof text, "%s - %.1f fps (debug)%s", TITLE, frames / seconds,
                     recorder_active() ? " - recording" : "");
            SetWindowTextA(g.hwnd, text);
        }
        start = now;
        frames = 0;
    }
}
#endif

/* ---- window ---- */

/* While the user drags an edge, snap to the nearest whole-number scale that
** fits the monitor, so the picture always fills the window. */
static void snap_size(HWND hwnd, WPARAM edge, RECT *r)
{
    MONITORINFO mi = { sizeof mi };
    RECT wr, cr;
    int border_w, border_h, w, h, scale;

    if (!GetWindowRect(hwnd, &wr) || !GetClientRect(hwnd, &cr))
        return;
    border_w = (wr.right - wr.left) - cr.right;
    border_h = (wr.bottom - wr.top) - cr.bottom;
    w = (r->right - r->left - border_w + FB_W / 2) / FB_W;
    h = (r->bottom - r->top - border_h + FB_H / 2) / FB_H;

    if (edge == WMSZ_LEFT || edge == WMSZ_RIGHT)
        scale = w;
    else if (edge == WMSZ_TOP || edge == WMSZ_BOTTOM)
        scale = h;
    else
        scale = max(w, h);
    if (GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
        scale = min(scale, (mi.rcWork.right - mi.rcWork.left - border_w) / FB_W);
        scale = min(scale, (mi.rcWork.bottom - mi.rcWork.top - border_h) / FB_H);
    }
    if (scale < 1)
        scale = 1;
    w = FB_W * scale + border_w;
    h = FB_H * scale + border_h;

    /* The edges opposite the dragged one stay where they are. */
    if (edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT || edge == WMSZ_BOTTOMLEFT)
        r->left = r->right - w;
    else
        r->right = r->left + w;
    if (edge == WMSZ_TOP || edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT)
        r->top = r->bottom - h;
    else
        r->bottom = r->top + h;
}

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_ERASEBKGND:
        return 1; /* present() covers the whole client area */
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(hwnd, &ps);
        if (dc)
            present(dc, hwnd);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_PRINTCLIENT:
        present((HDC)wp, hwnd);
        return 0;
    case WM_SIZING:
        snap_size(hwnd, wp, (RECT *)lp);
        return TRUE;
    case WM_GETMINMAXINFO: {
        RECT rc = { 0, 0, FB_W, FB_H };
        AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
        ((MINMAXINFO *)lp)->ptMinTrackSize.x = rc.right - rc.left;
        ((MINMAXINFO *)lp)->ptMinTrackSize.y = rc.bottom - rc.top;
        return 0;
    }
    case WM_KEYDOWN:
        if (wp == VK_ESCAPE) {
            DestroyWindow(hwnd);
            return 0;
        }
        if (wp == VK_F9 || (DEBUG_KEYS && wp == VK_F8)) {
            if (lp & 0x40000000)
                return 0; /* key repeat */
            if (wp == VK_F9)
                g.show_overlay = !g.show_overlay;
            else
                recorder_toggle();
            return 0;
        }
        PostMessageA(g.winamp, msg, wp, lp); /* player shortcuts keep working */
        return 0;
    case WM_KEYUP:
        if (wp != VK_ESCAPE && wp != VK_F9 && !(DEBUG_KEYS && wp == VK_F8))
            PostMessageA(g.winamp, msg, wp, lp);
        return 0;
    case WM_DESTROY:
        g.hwnd = NULL;
        if (!g.quitting)
            PostQuitMessage(0); /* tells Winamp's vis thread to stop */
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

/* ---- module functions ---- */

static void config(winampVisModule *mod)
{
    MessageBoxA(mod->hwndParent, "There is nothing to configure yet.", TITLE,
                MB_OK | MB_ICONINFORMATION);
}

static BOOL create_picture(void)
{
    BITMAPINFO bi = {0};
    void *bits = NULL;

    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = FB_W;
    bi.bmiHeader.biHeight = -FB_H; /* top-down */
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    g.dc = CreateCompatibleDC(NULL);
    if (!g.dc)
        return FALSE;
    g.dib = CreateDIBSection(g.dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!g.dib || !bits)
        return FALSE;
    g.pixels = bits;
    g.old_bmp = SelectObject(g.dc, g.dib);
    return g.old_bmp != NULL;
}

static BOOL create_window(void)
{
    WNDCLASSEXA wc = {0};
    RECT rc = { 0, 0, FB_W * DEFAULT_SCALE, FB_H * DEFAULT_SCALE };

    wc.cbSize = sizeof wc;
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = g.inst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = CLASS_NAME;
    g.cls = RegisterClassExA(&wc);
    if (!g.cls)
        return FALSE;

    AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
    /* No owner: an owned window would share its input queue with Winamp's
    ** thread, and a stall here could then freeze the player. */
    g.hwnd = CreateWindowExA(0, CLASS_NAME, TITLE, WS_OVERLAPPEDWINDOW,
                             CW_USEDEFAULT, CW_USEDEFAULT,
                             rc.right - rc.left, rc.bottom - rc.top,
                             NULL, NULL, g.inst, NULL);
    if (!g.hwnd)
        return FALSE;
    ShowWindow(g.hwnd, SW_SHOWNORMAL);
    return TRUE;
}

static int init(winampVisModule *mod)
{
    if (g.cls || g.dc)
        return 1; /* already running */
    g.inst = mod->hDllInstance;
    g.winamp = mod->hwndParent;
    g.show_overlay = DEBUG_KEYS;
    if (!create_picture()) {
        quit(mod);
        return 1;
    }
    draw_picture(mod); /* so that the new window does not start out black */
    if (!create_window()) {
        quit(mod);
        return 1;
    }
    /* The default 15.6 ms timer step stretches a 20 ms wait to 31 ms (32 fps). */
    g.fine_timer = timeBeginPeriod(1) == TIMERR_NOERROR;
    return 0;
}

/* Seconds since the last frame. */
static float frame_time(void)
{
    LARGE_INTEGER now, freq;
    double dt = 0.02;

    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    if (g.last_frame.QuadPart)
        dt = (double)(now.QuadPart - g.last_frame.QuadPart) / (double)freq.QuadPart;
    g.last_frame = now;
    return (float)dt;
}

static int render(winampVisModule *mod)
{
    HDC dc;
    float dt;

    if (!g.hwnd)
        return 1;

    dt = frame_time();
    audio_update(&g.audio, mod->spectrumData, mod->waveformData, mod->nCh, mod->sRate, dt);
    overlay_update(&g.overlay, &g.audio, dt);
    recorder_add(mod, dt, g.audio.beat);
    draw_picture(mod);
    dc = GetDC(g.hwnd);
    if (dc) {
        present(dc, g.hwnd);
        ReleaseDC(g.hwnd, dc);
    }
#ifdef _DEBUG
    show_frame_rate();
#endif
    return 0;
}

/* Also undoes a partial init, so every step checks what exists. */
static void quit(winampVisModule *mod)
{
    (void)mod;
    g.quitting = TRUE;
    recorder_stop();
    if (g.fine_timer)
        timeEndPeriod(1);
    if (g.hwnd)
        DestroyWindow(g.hwnd);
    if (g.cls)
        UnregisterClassA(CLASS_NAME, g.inst); /* the DLL may be unloaded next */
    if (g.old_bmp)
        SelectObject(g.dc, g.old_bmp);
    if (g.dib)
        DeleteObject(g.dib);
    if (g.dc)
        DeleteDC(g.dc);
    ZeroMemory(&g, sizeof g);
}
