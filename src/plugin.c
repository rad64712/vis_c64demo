/* Winamp glue: header, module, window, keys. */
#include "vis_api.h"
#include "audio.h"
#include "beatclock.h"
#include "demo.h"
#include "dialog.h"
#include "effects/screens.h"
#include "fb.h"
#include "flashguard.h"
#include "overlay.h"
#include "recorder.h"
#include "settings.h"
#include "title.h"
#include <mmsystem.h>
#include <stdio.h>
#include <string.h>

#define DEFAULT_SCALE 2

#define FRAME_MS 20 /* 50 fps */
#define IDLE_MS 400 /* without a call from Winamp for so long, music has stopped */

#define WM_NEW_SETTINGS (WM_APP + 1) /* from the dialog, which runs on another thread */

#ifdef _DEBUG
#define DEBUG_KEYS 1 /* F3 next change, F4-F7 switch layers, F8 records */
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
    BeatClock clock;
    Overlay overlay;
    BOOL show_overlay, show_about;
    Settings settings;
    BOOL full_screen;
    WINDOWPLACEMENT before; /* where the window was before full screen */
    char title[TITLE_SIZE];
    float next_title_check; /* seconds */
    LARGE_INTEGER last_frame; /* 0 before the first one */
    BOOL fine_timer; /* timeBeginPeriod(1) is active */
    DWORD last_render; /* tick count */
    BOOL idle;       /* Winamp does not call, the timer draws */
    BOOL dragging;   /* the user moves or resizes the window */
    BOOL quitting;
} g;

static winampVisModule g_module = {
    "C64 Demo",
    NULL, NULL, 0, 0, /* hwndParent, hDllInstance, sRate, nCh: set by Winamp */
    20,               /* latencyMs */
    FRAME_MS,         /* delayMs, see plan_next_frame */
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

static void draw_picture(void)
{
    demo_draw(&g.fb);
    if (g.show_overlay)
        overlay_draw(&g.overlay, &g.audio, &g.clock, &g.fb);
    if (g.show_about) {
        about_draw(&g.fb);
        fb_cover_border(&g.fb);
    }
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

/* Applies "always on top", which a full screen needs no less than a window. */
static void set_order(void)
{
    SetWindowPos(g.hwnd, g.settings.on_top ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static void toggle_full_screen(void)
{
    LONG_PTR style = GetWindowLongPtrA(g.hwnd, GWL_STYLE);
    MONITORINFO mi = { sizeof mi };

    if (g.full_screen) {
        g.full_screen = FALSE;
        SetWindowLongPtrA(g.hwnd, GWL_STYLE,
                          (style & ~(LONG_PTR)WS_POPUP) | WS_OVERLAPPEDWINDOW);
        SetWindowPlacement(g.hwnd, &g.before);
        SetWindowPos(g.hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER
                     | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        return;
    }
    g.before.length = sizeof g.before;
    if (!GetWindowPlacement(g.hwnd, &g.before)
        || !GetMonitorInfoA(MonitorFromWindow(g.hwnd, MONITOR_DEFAULTTONEAREST), &mi))
        return;
    g.full_screen = TRUE;
    /* A maximized window would keep the size of the work area. */
    if (g.before.showCmd == SW_SHOWMAXIMIZED)
        ShowWindow(g.hwnd, SW_RESTORE);
    style = GetWindowLongPtrA(g.hwnd, GWL_STYLE);
    SetWindowLongPtrA(g.hwnd, GWL_STYLE, (style & ~(LONG_PTR)WS_OVERLAPPEDWINDOW) | WS_POPUP);
    SetWindowPos(g.hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top,
                 mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                 SWP_FRAMECHANGED);
    set_order();
}

static void store_window(void)
{
    WINDOWPLACEMENT now = { sizeof now };

    if (!g.settings.keep_window)
        return;
    if (g.full_screen)
        now = g.before;
    else if (!GetWindowPlacement(g.hwnd, &now))
        return;
    /* If the file cannot be written, the next window simply opens somewhere else. */
    settings_save_window(&now.rcNormalPosition, now.showCmd == SW_SHOWMAXIMIZED);
}

static void apply_settings(void)
{
    settings_load(&g.settings);
    demo_set_options(g.settings.effects, g.settings.boot_screen);
    flashguard_enable(dialog_limits_flashes());
    if (g.hwnd)
        set_order();
}

static BOOL is_own_key(WPARAM key)
{
    return key == VK_F1 || key == VK_F9 || (DEBUG_KEYS && key >= VK_F3 && key <= VK_F8);
}

static void own_key(WPARAM key)
{
    if (key == VK_F1)
        g.show_about = !g.show_about;
    else if (key == VK_F9)
        g.show_overlay = !g.show_overlay;
    else if (key == VK_F8)
        recorder_toggle();
    else if (key == VK_F3)
        demo_change_now();
    else
        demo_next(LAYER_BACKGROUND + (int)(key - VK_F4));
}

static void idle_frame(void);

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
    case WM_TIMER:
        idle_frame();
        return 0;
    case WM_NEW_SETTINGS:
        apply_settings();
        return 0;
    case WM_LBUTTONDBLCLK:
        toggle_full_screen();
        return 0;
    case WM_SYSKEYDOWN:
        if (wp == VK_RETURN && !(lp & 0x40000000))
            toggle_full_screen();
        break; /* Windows must see it too, or it opens the menu when Alt is released */
    case WM_SYSCHAR:
        if (wp != VK_RETURN)
            break;
        return 0; /* or Windows would beep */
    case WM_SETCURSOR:
        if (!g.full_screen)
            break;
        SetCursor(NULL);
        return TRUE;
    case WM_ENTERSIZEMOVE:
        g.dragging = TRUE; /* Windows now runs its own loop, so Winamp cannot call */
        return 0;
    case WM_EXITSIZEMOVE:
        g.dragging = FALSE;
        g.last_render = GetTickCount();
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
            if (g.full_screen)
                toggle_full_screen();
            else
                DestroyWindow(hwnd);
            return 0;
        }
        if (is_own_key(wp)) {
            if (!(lp & 0x40000000)) /* not a key repeat */
                own_key(wp);
            return 0;
        }
        PostMessageA(g.winamp, msg, wp, lp); /* player shortcuts keep working */
        return 0;
    case WM_KEYUP:
        if (wp != VK_ESCAPE && !is_own_key(wp))
            PostMessageA(g.winamp, msg, wp, lp);
        return 0;
    case WM_DESTROY:
        store_window();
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
    HWND window;

    if (!dialog_settings(mod->hwndParent))
        return;
    /* The demo belongs to another thread, so let that one read the new settings. If there
    ** is no demo now, init does. */
    window = g.hwnd;
    if (window)
        PostMessageA(window, WM_NEW_SETTINGS, 0, 0);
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
    wc.style = CS_DBLCLKS;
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
    if (g.settings.keep_window && g.settings.has_window
        && MonitorFromRect(&g.settings.window, MONITOR_DEFAULTTONULL)) {
        WINDOWPLACEMENT place = { sizeof place };
        place.showCmd = g.settings.maximized ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
        place.rcNormalPosition = g.settings.window;
        SetWindowPlacement(g.hwnd, &place);
    } else {
        ShowWindow(g.hwnd, SW_SHOWNORMAL);
    }
    if (g.settings.on_top)
        set_order();
    g.last_render = GetTickCount();
    return SetTimer(g.hwnd, 1, FRAME_MS, NULL) != 0; /* ends with the window */
}

static int init(winampVisModule *mod)
{
    if (g.cls || g.dc)
        return 1; /* already running */
    g.inst = mod->hDllInstance;
    g.winamp = mod->hwndParent;
    if (!create_picture()) {
        quit(mod);
        return 1;
    }
    apply_settings();
    demo_init();
    draw_picture(); /* so that the new window does not start out black */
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
    return (float)min(dt, 0.25); /* dragging the window stops everything for a while */
}

/* Winamp waits delayMs after each frame, so take off the time spent on this one, and
** about 1 ms that a wait takes too long. Leave some time for Winamp itself. */
static void plan_next_frame(winampVisModule *mod)
{
    LARGE_INTEGER now, freq;
    int spent;

    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    spent = (int)((now.QuadPart - g.last_frame.QuadPart) * 1000 / freq.QuadPart);
    mod->delayMs = max(5, FRAME_MS - 1 - spent);
}

/* Restarts the demo when the track changes. Asks rarely, and even less often if
** Winamp does not answer, because each question may then cost a few frames. */
static void check_title(float dt)
{
    char title[TITLE_SIZE];

    g.next_title_check -= dt;
    if (g.next_title_check > 0)
        return;
    if (!title_get(g.winamp, title)) {
        g.next_title_check = 3;
        return;
    }
    g.next_title_check = 1;
    if (strcmp(title, g.title)) {
        strcpy(g.title, title);
        beatclock_reset(&g.clock);
        demo_start(title);
    }
}

static void show_frame(float dt)
{
    HDC dc;

    beatclock_update(&g.clock, &g.audio, dt);
    demo_update(dt, &g.audio, &g.clock);
    overlay_update(&g.overlay, &g.audio, &g.clock, dt);
    draw_picture();
    dc = GetDC(g.hwnd);
    if (dc) {
        present(dc, g.hwnd);
        ReleaseDC(g.hwnd, dc);
    }
}

/* Winamp stops calling Render while the music is paused or stopped, but leaves the
** window open. Then the timer shows how the demo comes to rest. */
static void idle_frame(void)
{
    static const unsigned char nothing[2][AUDIO_SAMPLES] = {{0}};
    float dt;

    if (g.dragging || GetTickCount() - g.last_render < IDLE_MS)
        return;
    if (g.idle && demo_scene() == SCENE_QUIET && !demo_changing()) {
        LARGE_INTEGER now, freq;
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&freq);
        if (now.QuadPart - g.last_frame.QuadPart < freq.QuadPart / 10)
            return; /* a blinking cursor needs no 50 fps */
    }
    g.idle = TRUE;
    dt = frame_time();
    audio_update(&g.audio, nothing, nothing, 2, 44100, dt);
    show_frame(dt);
}

static int render(winampVisModule *mod)
{
    float dt;

    if (!g.hwnd)
        return 1;

    dt = frame_time();
    if (g.idle) {
        g.idle = FALSE;
        g.next_title_check = 0;
        beatclock_reset(&g.clock); /* the beat goes on at another place */
    }
    audio_update(&g.audio, mod->spectrumData, mod->waveformData, mod->nCh, mod->sRate, dt);
    check_title(dt);
    recorder_add(mod, dt, g.audio.beat);
    show_frame(dt);
#ifdef _DEBUG
    show_frame_rate();
#endif
    plan_next_frame(mod);
    g.last_render = GetTickCount();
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
