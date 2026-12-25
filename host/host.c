/* Test host: loads the plugin the way Winamp does, feeds it synthetic audio or
** a WAV file, saves frames and checks them. Exit code 0 means that every check passed. */
#include "vis_api.h"
#include "fb.h"
#include "image.h"
#include "sandbox.h"
#include "source.h"
#include "winamp_ipc.h"
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_SAVES 64
#define HANG_MS 5000
#define MAX_PLACES 32 /* threads to try */
#define UNPAINTED 0x00FF00FFu /* fills the capture; must not survive painting */

enum { EXIT_CHECK = 1, EXIT_USAGE = 2, EXIT_CRASH = 3, EXIT_HANG = 4 };
static struct {
    char dll[MAX_PATH];
    const char *out, *wav;
    int signal, channels, frames, cycles, close_at;
    int saves[MAX_SAVES], save_count;
    int press_key, press_at;
    int pause_at, pause_ms;   /* stop calling Render for a while */
    char *title, *next_title; /* what the stand-in for Winamp answers */
    char *file;               /* the same for the file name */
    int mute;                 /* it does not answer at all */
    int says, said_rate, said_channels; /* what the module is told, right or wrong */
} opt;

static HMODULE dll;
static winampVisModule *mod;
static volatile LONG heartbeat;
static volatile LONG failures;
static int cycle;             /* written only while no vis thread runs */
static int cycles_played;     /* vis thread only */
static int parent_got_key;    /* main thread only */
static int frames_saved;
static LARGE_INTEGER play_start; /* when the current cycle began to play */

static Source source;

typedef struct {
    HANDLE known, found; /* events */
    int covered;
} ThreadPlace;

static void fail(const char *what)
{
    fprintf(stderr, "FAIL: %s\n", what);
    InterlockedIncrement(&failures);
}

/* The clock decides the position in the audio, as in a player. If the frame
** number did, a slow frame rate would change the tempo. */
static double play_time(void)
{
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    return (double)(now.QuadPart - play_start.QuadPart) / (double)freq.QuadPart;
}

/* ---- frame capture and checks ---- */

/* Asks the window to paint into our bitmap, so covering windows don't matter. */
static int capture(HWND hwnd, Image *im)
{
    BITMAPINFO bi = {0};
    RECT rc;
    HDC dc;
    HBITMAP bmp;
    void *bits = NULL;
    int i, n;

    im->px = NULL;
    if (!GetClientRect(hwnd, &rc) || rc.right <= 0 || rc.bottom <= 0)
        return 0;
    im->w = rc.right;
    im->h = rc.bottom;
    n = im->w * im->h;
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = im->w;
    bi.bmiHeader.biHeight = -im->h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;

    dc = CreateCompatibleDC(NULL);
    bmp = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
    if (bmp && bits) {
        HGDIOBJ old = SelectObject(dc, bmp);
        for (i = 0; i < n; i++)
            ((DWORD *)bits)[i] = UNPAINTED;
        SendMessageA(hwnd, WM_PRINTCLIENT, (WPARAM)dc, PRF_CLIENT);
        GdiFlush();
        im->px = malloc(n * sizeof *im->px);
        if (im->px)
            for (i = 0; i < n; i++)
                im->px[i] = ((DWORD *)bits)[i] & 0xFFFFFF;
        SelectObject(dc, old);
    }
    if (bmp)
        DeleteObject(bmp);
    if (dc)
        DeleteDC(dc);
    return im->px != NULL;
}

static int palette_index(DWORD rgb)
{
    int i;
    for (i = 0; i < 16 && fb_palette[i] != rgb; i++)
        ;
    return i < 16 ? i : -1;
}

/* Checks the C64 rules: 16 colors, whole-number scale, a border that covers all
** drawing and continues to the window edges. */
static void check_image(const Image *im)
{
    static signed char px[FB_H][FB_W];
    int scale = max(1, min(im->w / FB_W, im->h / FB_H));
    int left = (im->w - FB_W * scale) / 2, top = (im->h - FB_H * scale) / 2;
    int bad_color = 0, uneven = 0, bad_margin = 0, bad_border = 0, over = 0;
    int seen[16] = {0}, colors = 0, x, y;

    if (left < 0 || top < 0) {
        fail("the window is smaller than the picture");
        return;
    }
    for (y = 0; y < FB_H; y++)
        for (x = 0; x < FB_W; x++) {
            int c = palette_index(im->px[(top + y * scale) * im->w + left + x * scale]);
            bad_color += c < 0;
            px[y][x] = (signed char)max(c, 0);
        }
    for (y = 0; y < im->h; y++) {
        int line = y < top ? 0 : min((y - top) / scale, FB_H - 1);
        for (x = 0; x < im->w; x++) {
            DWORD c = im->px[y * im->w + x];
            if (y < top || y >= top + FB_H * scale || x < left || x >= left + FB_W * scale)
                bad_margin += c != fb_palette[px[line][0]];
            else
                uneven += c != fb_palette[px[line][(x - left) / scale]];
        }
    }
    for (y = 0; y < FB_H; y++)
        for (x = 0; x < FB_W; x++) {
            if (y < SCREEN_Y || y >= SCREEN_Y + SCREEN_H
                || x < SCREEN_X || x >= SCREEN_X + SCREEN_W)
                over += px[y][x] != px[y][0];
            else
                seen[px[y][x]] = 1;
            if (x == FB_W - 1) {
                /* Only the border sprites may be there: 8 on a line, none at the edge. */
                bad_border += over > 8 * 24 || px[y][0] != px[y][x]
                    || (over && (y == 0 || y == FB_H - 1));
                over = 0;
            }
        }
    if (bad_color)
        fail("colors outside the C64 palette, or unpainted pixels");
    if (uneven)
        fail("the pixels are not scaled evenly");
    if (bad_margin)
        fail("the border does not continue to the window edges");
    if (bad_border)
        fail("something is drawn over the border");

    for (x = 0; x < 16; x++)
        colors += seen[x];
    printf("  %dx%d at %dx, %d colors on the screen\n", im->w, im->h, scale, colors);
    if (colors < 2) /* the text screens have two */
        fail("the screen is almost empty");
}

/* A number that changes with the picture, 0 on failure. */
static unsigned picture_hash(HWND hwnd)
{
    unsigned hash = 2166136261u;
    Image im;
    int i;

    if (!capture(hwnd, &im))
        return 0;
    for (i = 0; i < im.w * im.h; i++)
        hash = (hash ^ im.px[i]) * 16777619u;
    free(im.px);
    return hash;
}

static void save_image(const Image *im, const char *what)
{
    char path[MAX_PATH];

    snprintf(path, sizeof path, "%s\\%s_%dch_%s.png", opt.out,
             SIGNAL_NAMES[opt.signal], opt.channels, what);
    printf("%s\n", path);
    if (!save_png(path, im))
        fail("could not write the PNG");
    strcpy(strrchr(path, '.'), ".bmp");
    if (!save_bmp(path, im))
        fail("could not write the BMP");
}

static void save_frame(HWND hwnd, int frame)
{
    char what[16];
    Image im;

    if (!capture(hwnd, &im)) {
        fail("could not capture the window");
        return;
    }
    snprintf(what, sizeof what, "%04d", frame);
    save_image(&im, what);
    frames_saved++;
    check_image(&im);
    free(im.px);
}

/* Sizes that are no multiple of the picture: border color must fill the rest. */
static void check_odd_sizes(HWND hwnd)
{
    Image im;

    SetWindowPos(hwnd, NULL, 0, 0, 1001, 703, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    printf("odd window size:\n");
    if (capture(hwnd, &im)) {
        check_image(&im);
        free(im.px);
    } else {
        fail("could not capture the window at an odd size");
    }
    ShowWindow(hwnd, SW_MAXIMIZE);
    printf("maximized:\n");
    if (capture(hwnd, &im)) {
        if (opt.save_count)
            save_image(&im, "maximized");
        check_image(&im);
        free(im.px);
    } else {
        fail("could not capture the maximized window");
    }
    ShowWindow(hwnd, SW_RESTORE);
}

static void check_full_screen(HWND hwnd)
{
    MONITORINFO mi = { sizeof mi };
    RECT before, now;
    LONG_PTR style = GetWindowLongPtrA(hwnd, GWL_STYLE);
    Image im;

    GetWindowRect(hwnd, &before);
    GetMonitorInfoA(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    printf("full screen:\n");
    SendMessageA(hwnd, WM_LBUTTONDBLCLK, 0, 0);
    GetWindowRect(hwnd, &now);
    if (!EqualRect(&now, &mi.rcMonitor))
        fail("full screen does not cover the monitor");
    if (capture(hwnd, &im)) {
        if (im.w != now.right - now.left || im.h != now.bottom - now.top)
            fail("full screen has a frame");
        check_image(&im);
        free(im.px);
    } else {
        fail("could not capture the full screen");
    }
    SendMessageA(hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
    if (!IsWindow(hwnd)) {
        fail("Esc closes the window instead of leaving full screen");
        return;
    }
    GetWindowRect(hwnd, &now);
    if (!EqualRect(&now, &before) || GetWindowLongPtrA(hwnd, GWL_STYLE) != style)
        fail("the window does not come back from full screen as it was");

    ShowWindow(hwnd, SW_MAXIMIZE);
    SendMessageA(hwnd, WM_SYSKEYDOWN, VK_RETURN, 1 << 29);
    GetWindowRect(hwnd, &now);
    if (!EqualRect(&now, &mi.rcMonitor) || IsZoomed(hwnd))
        fail("Alt+Enter does not lead from a maximized window to full screen");
    SendMessageA(hwnd, WM_SYSKEYDOWN, VK_RETURN, 1 << 29);
    if (!IsZoomed(hwnd))
        fail("the window is no longer maximized after full screen");
    ShowWindow(hwnd, SW_RESTORE);
    GetWindowRect(hwnd, &now);
    if (!EqualRect(&now, &before))
        fail("the window has another place after full screen");
}

/* Drags window edges the way Windows does (WM_SIZING, then the new size) and
** expects the picture to fill the window every time. */
static void check_resize(HWND hwnd)
{
    static const struct { int edge, dx, dy; const char *name; } drags[] = {
        { WMSZ_RIGHT, 300, 0, "right edge +300" },
        { WMSZ_BOTTOM, 0, 40, "bottom edge +40" },
        { WMSZ_TOPLEFT, 450, 350, "top left corner inwards" },
        { WMSZ_BOTTOMRIGHT, 350, 250, "bottom right corner outwards" },
    };
    RECT start, r;
    Image im;
    int i;

    GetWindowRect(hwnd, &start);
    for (i = 0; i < (int)(sizeof drags / sizeof *drags); i++) {
        int from_left = drags[i].edge == WMSZ_TOPLEFT;
        RECT before;
        GetWindowRect(hwnd, &before);
        r = before;
        if (from_left) {
            r.left += drags[i].dx;
            r.top += drags[i].dy;
        } else {
            r.right += drags[i].dx;
            r.bottom += drags[i].dy;
        }
        SendMessageA(hwnd, WM_SIZING, drags[i].edge, (LPARAM)&r);
        if (from_left ? (r.right != before.right || r.bottom != before.bottom)
                      : (r.left != before.left || r.top != before.top))
            fail("resizing moves the edge that is not dragged");
        SetWindowPos(hwnd, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        printf("resize, %s:\n", drags[i].name);
        if (!capture(hwnd, &im)) {
            fail("could not capture the resized window");
            continue;
        }
        if (im.w % FB_W || im.h % FB_H || im.w / FB_W != im.h / FB_H)
            fail("the window size is not a whole multiple of 384x272");
        check_image(&im);
        free(im.px);
    }
    check_odd_sizes(hwnd);
    check_full_screen(hwnd);
    SetWindowPos(hwnd, NULL, start.left, start.top, start.right - start.left,
                 start.bottom - start.top, SWP_NOZORDER | SWP_NOACTIVATE);
}

/* ---- vis thread ---- */

static BOOL CALLBACK find_plugin_window(HWND hwnd, LPARAM out)
{
    if ((HMODULE)GetWindowLongPtrA(hwnd, GWLP_HINSTANCE) != dll)
        return TRUE;
    *(HWND *)out = hwnd;
    return FALSE;
}

/* Winamp 2.95 stops calling Render while paused or stopped, but still handles the
** window's messages. The demo must go on, then rest after 2 seconds. Returns 0 if the
** window was closed. */
static int hold_music(HWND hwnd)
{
    DWORD start = GetTickCount(), passed;
    unsigned at_start = picture_hash(hwnd), after_one = 0;
    MSG msg;

    printf("Winamp pauses for %d ms:\n", opt.pause_ms);
    while ((passed = GetTickCount() - start) < (DWORD)opt.pause_ms) {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT)
                return 0;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (passed > 1000 && !after_one) {
            after_one = picture_hash(hwnd);
            if (after_one == at_start)
                fail("the picture freezes when Winamp pauses");
        }
        InterlockedIncrement(&heartbeat);
        Sleep(5);
    }
    if (opt.pause_ms > 4000) {
        Image im;
        if (capture(hwnd, &im)) {
            /* Blue screen, light blue border: the quiet screen. */
            if (palette_index(im.px[0]) != C64_LIGHT_BLUE
                || palette_index(im.px[im.h / 2 * im.w + im.w / 2]) != C64_BLUE)
                fail("no quiet screen during a long pause");
            save_image(&im, "paused");
            check_image(&im);
            free(im.px);
        }
    }
    return 1;
}

/* Is there memory right behind this thread's stack? Then reading past the end of an array
** goes unnoticed here, but crashes in a Winamp that has none there. */
static int stack_is_covered(void)
{
    MEMORY_BASIC_INFORMATION info;
    const void *end = ((NT_TIB *)NtCurrentTeb())->StackBase;

    return VirtualQuery(end, &info, sizeof info) && info.State == MEM_COMMIT
        && !(info.Protect & (PAGE_NOACCESS | PAGE_GUARD));
}

static void play(void);

/* Winamp's thread for the plugin. One with a covered stack only keeps its place until
** another one is found. */
static unsigned __stdcall vis_thread(void *arg)
{
    ThreadPlace *place = arg;
    int covered = stack_is_covered();
    HANDLE found = place->found;

    place->covered = covered;
    SetEvent(place->known); /* place may be gone after this, unless the stack is covered */
    if (covered)
        WaitForSingleObject(found, INFINITE);
    else
        play();
    return 0;
}

static void play(void)
{
    HWND hwnd = NULL;
    int frame = 0, stopped = 0, i;
    int frames = opt.frames;
    unsigned first_picture = 0;
    double longest = 0;
    LARGE_INTEGER t0, t1, freq;

    cycles_played++;
    if (cycle > 0 && frames > 10)
        frames = 10; /* later cycles only look for leaks */

    if (mod->Init(mod) != 0) {
        fail("Init failed");
        return;
    }
    EnumThreadWindows(GetCurrentThreadId(), find_plugin_window, (LPARAM)&hwnd);
    if (!hwnd)
        fail("Init created no window");

    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t0);
    play_start = t0;
    while (hwnd && (frames == 0 || frame < frames)) {
        MSG msg;
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                stopped = 1;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        if (stopped)
            break;
        if (opt.signal == SIG_WAV && !frames && play_time() * source.rate >= source.length)
            break; /* end of the track */

        /* Only what the module asked for, as Winamp does. */
        source_fill(&source, play_time(), mod->waveformData, mod->waveformNch,
                    mod->spectrumData, mod->spectrumNch);
        if (cycle == 0 && opt.next_title && frame == frames / 2)
            opt.title = opt.next_title; /* the track changes */
        {
            double start = play_time();
            int result = mod->Render(mod);
            longest = max(longest, play_time() - start);
            if (result != 0) {
                fail("Render asked to stop");
                break;
            }
        }
        if (cycle == 0 && frames > 20) {
            if (frame == 10)
                first_picture = picture_hash(hwnd);
            else if (frame == frames - 1 && picture_hash(hwnd) == first_picture)
                fail("the picture does not move");
        }
        if (cycle == 0 && frames && frame == 5)
            check_resize(hwnd);
        if (cycle == 0)
            for (i = 0; i < opt.save_count; i++)
                if (opt.saves[i] == frame)
                    save_frame(hwnd, frame);
        if (cycle == 0 && opt.press_key && frame == opt.press_at)
            PostMessageA(hwnd, WM_KEYDOWN, opt.press_key, 0);
        if (cycle == 0 && frame == opt.close_at) {
            PostMessageA(hwnd, WM_KEYDOWN, 'X', 0); /* must reach the parent */
            PostMessageA(hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
        }
        if (cycle == 0 && opt.pause_ms && frame == opt.pause_at && !hold_music(hwnd)) {
            stopped = 1;
            break;
        }
        frame++;
        InterlockedIncrement(&heartbeat);
        Sleep(mod->delayMs);
    }
    QueryPerformanceCounter(&t1);
    if (cycle == 0)
        printf("%d frames, %.1f fps, longest Render %.0f ms\n", frame,
               frame * (double)freq.QuadPart / (double)(t1.QuadPart - t0.QuadPart),
               longest * 1000);
    if (frames && longest > 0.5)
        fail("Render blocked for more than half a second");

    if (cycle == 0 && opt.close_at >= 0) {
        if (!stopped)
            fail("Esc did not stop the plugin");
    } else if (frames && stopped) {
        fail("the window was closed before the last frame");
    }

    if (cycle == 0 && frames_saved < opt.save_count)
        fail("not every requested frame was saved");

    mod->Quit(mod);
    if (hwnd && IsWindow(hwnd))
        fail("Quit left the window open");
}

/* ---- main thread: stands in for Winamp's main window ---- */

static LRESULT CALLBACK parent_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && wp == 'X')
        parent_got_key = 1;
    if (msg == WM_WA_IPC && lp == IPC_GETLISTPOS)
        return 0;
    if (msg == WM_WA_IPC && lp == IPC_GETPLAYLISTTITLE)
        return (LRESULT)opt.title; /* NULL without --title */
    if (msg == WM_WA_IPC && lp == IPC_GETPLAYLISTFILE)
        return (LRESULT)opt.file;
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void pump(void)
{
    MSG msg;
    while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE))
        DispatchMessageA(&msg);
}

static void die(int code, const char *what)
{
    fprintf(stderr, "FAIL: %s\n", what);
    fflush(NULL);
    TerminateProcess(GetCurrentProcess(), code);
}

static LONG WINAPI on_crash(EXCEPTION_POINTERS *e)
{
    char text[96];
    snprintf(text, sizeof text, "crash, exception 0x%08lX at %p",
             e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress);
    die(EXIT_CRASH, text);
    return EXCEPTION_EXECUTE_HANDLER;
}

/* Starts the plugin on a thread without memory behind its stack. */
static HANDLE start_vis_thread(void)
{
    HANDLE covered[MAX_PLACES], thread = NULL;
    ThreadPlace place = {0};
    int n = 0;

    place.known = CreateEventA(NULL, FALSE, FALSE, NULL);
    place.found = CreateEventA(NULL, TRUE, FALSE, NULL);
    while (place.known && place.found && n < MAX_PLACES) {
        thread = (HANDLE)_beginthreadex(NULL, 0, vis_thread, &place, 0, NULL);
        if (!thread)
            break;
        WaitForSingleObject(place.known, INFINITE);
        if (!place.covered)
            break;
        covered[n++] = thread;
        thread = NULL;
    }
    if (place.found)
        SetEvent(place.found);
    while (n > 0) {
        WaitForSingleObject(covered[--n], INFINITE);
        CloseHandle(covered[n]);
    }
    if (place.known)
        CloseHandle(place.known);
    if (place.found)
        CloseHandle(place.found);
    return thread;
}

static void run_cycle(void)
{
    HANDLE thread = start_vis_thread();
    LONG last = heartbeat;
    DWORD since = GetTickCount();

    if (!thread) {
        fail("could not start the vis thread");
        return;
    }
    while (MsgWaitForMultipleObjects(1, &thread, FALSE, 100, opt.mute ? 0 : QS_ALLINPUT)
           != WAIT_OBJECT_0) {
        if (!opt.mute)
            pump();
        if (heartbeat != last) {
            last = heartbeat;
            since = GetTickCount();
        } else if (opt.frames && GetTickCount() - since > HANG_MS) {
            die(EXIT_HANG, "the plugin hangs");
        }
    }
    CloseHandle(thread);
    pump();
}

static int usage(void)
{
    fprintf(stderr,
        "host [--dll FILE] [--signal sine|quiet|noise|silence|kick|mix|bassline] [--channels 1|2]\n"
        "     [--wav FILE]"
        " [--frames N] [--save F1,F2,...] [--out DIR] [--cycles N] [--close-at F]\n"
        "     [--press KEY@F] [--pause F@MS] [--title TEXT[|TEXT]] [--file PATH] [--mute 1]\n"
        "     [--says RATE,CHANNELS]\n"
        "--wav plays a 16-bit PCM file, mono or stereo, in place of a test signal.\n"
        "Without --frames it runs until the window is closed or the WAV file ends.\n"
        "--press presses a key, given as its Windows key code, after a frame: 120@50\n"
        "is F9, the overlay switch.\n"
        "--pause stops calling the plugin after frame F for MS milliseconds, as Winamp\n"
        "does when the music is paused.\n"
        "--title is what Winamp says is playing; the part after | follows halfway.\n"
        "--file is the file name it gives, for titles without letters.\n"
        "--mute makes Winamp not answer, as when it waits for the plugin to stop.\n"
        "--says is what Winamp says about the sound. It passes on what input plugins tell\n"
        "it, and in_mp4 2.1 mixes the two up: 2,48000.\n"
        "--close-at presses Esc after frame F and expects the plugin to stop.\n");
    return EXIT_USAGE;
}

static int parse_args(int argc, char **argv)
{
    char *slash;
    int i, k;

    GetModuleFileNameA(NULL, opt.dll, MAX_PATH);
    slash = strrchr(opt.dll, '\\');
    if (!slash || slash - opt.dll > MAX_PATH - 20)
        return 0;
    strcpy(slash + 1, "vis_c64demo.dll");
    opt.out = ".";
    opt.channels = 2;
    opt.cycles = 3;
    opt.close_at = -1;

    for (i = 1; i + 1 < argc; i += 2) {
        const char *name = argv[i];
        char *value = argv[i + 1];
        if (!strcmp(name, "--dll")) {
            snprintf(opt.dll, sizeof opt.dll, "%s", value);
        } else if (!strcmp(name, "--signal")) {
            for (k = 0; k < SIG_COUNT && strcmp(value, SIGNAL_NAMES[k]); k++)
                ;
            if (k == SIG_COUNT)
                return 0;
            opt.signal = k;
        } else if (!strcmp(name, "--wav")) {
            opt.wav = value;
        } else if (!strcmp(name, "--channels")) {
            opt.channels = atoi(value);
        } else if (!strcmp(name, "--frames")) {
            opt.frames = atoi(value);
            if (opt.frames < 1)
                return 0;
        } else if (!strcmp(name, "--save")) {
            char *s = strtok(value, ",");
            for (; s && opt.save_count < MAX_SAVES; s = strtok(NULL, ","))
                opt.saves[opt.save_count++] = atoi(s);
        } else if (!strcmp(name, "--out")) {
            opt.out = value;
        } else if (!strcmp(name, "--cycles")) {
            opt.cycles = atoi(value);
        } else if (!strcmp(name, "--title")) {
            opt.title = value;
            opt.next_title = strchr(value, '|');
            if (opt.next_title)
                *opt.next_title++ = 0;
        } else if (!strcmp(name, "--file")) {
            opt.file = value;
        } else if (!strcmp(name, "--mute")) {
            opt.mute = atoi(value);
        } else if (!strcmp(name, "--says")) {
            if (sscanf(value, "%d,%d", &opt.said_rate, &opt.said_channels) != 2)
                return 0;
            opt.says = 1;
        } else if (!strcmp(name, "--press")) {
            if (sscanf(value, "%d@%d", &opt.press_key, &opt.press_at) != 2)
                return 0;
        } else if (!strcmp(name, "--pause")) {
            if (sscanf(value, "%d@%d", &opt.pause_at, &opt.pause_ms) != 2)
                return 0;
        } else if (!strcmp(name, "--close-at")) {
            opt.close_at = atoi(value);
        } else {
            return 0;
        }
    }
    if (i != argc || opt.channels < 1 || opt.channels > 2 || opt.cycles < 1)
        return 0;
    for (k = 0; k < opt.save_count; k++)
        if (opt.frames && opt.saves[k] >= opt.frames)
            return 0; /* would silently never be saved */
    if (!opt.frames)
        opt.cycles = 1;
    if (opt.wav)
        opt.signal = SIG_WAV; /* wins over --signal and --channels */
    return 1;
}

int main(int argc, char **argv)
{
    WNDCLASSA wc = {0};
    HWND parent;
    winampVisGetHeaderType get_header;
    winampVisHeader *header;
    DWORD gdi = 0, user = 0;

    if (!parse_args(argc, argv))
        return usage();
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter(on_crash);
    if (opt.save_count && !CreateDirectoryA(opt.out, NULL)
        && GetLastError() != ERROR_ALREADY_EXISTS) {
        fail("could not create the output folder");
        return EXIT_CHECK;
    }

    source_init(&source, opt.signal);
    if (!opt.wav) {
        source.channels = opt.channels;
    } else {
        const char *error = source_open_wav(&source, opt.wav);
        if (error) {
            fprintf(stderr, "FAIL: %s: %s\n", opt.wav, error);
            return EXIT_CHECK;
        }
        opt.channels = source.channels;
        printf("%s: %d Hz, %.1f s\n", opt.wav, source.rate,
               (double)source.length / source.rate);
    }

    wc.lpfnWndProc = parent_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "C64DemoHostParent";
    if (!RegisterClassA(&wc) ||
        !(parent = CreateWindowA(wc.lpszClassName, "host", WS_OVERLAPPED, 0, 0, 0, 0,
                                 NULL, NULL, wc.hInstance, NULL))) {
        fail("could not create the parent window");
        return EXIT_CHECK;
    }

    if (!sandbox_enter(opt.dll)) {
        fprintf(stderr, "FAIL: could not copy %s (error %lu)\n", opt.dll, GetLastError());
        return EXIT_CHECK;
    }
    dll = LoadLibraryA(opt.dll);
    if (!dll) {
        fprintf(stderr, "FAIL: could not load %s (error %lu)\n", opt.dll, GetLastError());
        return EXIT_CHECK;
    }
    get_header = (winampVisGetHeaderType)GetProcAddress(dll, "winampVisGetHeader");
    header = get_header ? get_header() : NULL;
    if (!header || header->version != VIS_HDRVER || !header->getModule) {
        fail("bad or missing winampVisGetHeader");
        return EXIT_CHECK;
    }
    mod = header->getModule(0);
    if (!mod || !mod->Init || !mod->Render || !mod->Quit || !mod->Config) {
        fail("module 0 is missing or incomplete");
        return EXIT_CHECK;
    }
    if (header->getModule(1))
        fail("getModule(1) must return NULL");
    printf("%s / %s, signal %s, %d channel(s)\n", header->description,
           mod->description, SIGNAL_NAMES[opt.signal], opt.channels);

    mod->hwndParent = parent;
    mod->hDllInstance = dll;
    mod->sRate = opt.says ? opt.said_rate : source.rate;
    mod->nCh = opt.says ? opt.said_channels : opt.channels;

    for (cycle = 0; cycle < opt.cycles; cycle++) {
        DWORD gdi_now, user_now;
        run_cycle();
        gdi_now = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
        user_now = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        printf("after cycle %d: %lu GDI, %lu USER handles\n", cycle + 1, gdi_now, user_now);
        if (cycle == 0) { /* the first cycle also warms up Windows' own caches */
            gdi = gdi_now;
            user = user_now;
        } else if (gdi_now > gdi || user_now > user) {
            fail("handles leak over Init/Quit cycles");
        }
    }
    if (cycles_played != opt.cycles)
        fail("the plugin did not run in every cycle");
    if (opt.close_at >= 0 && !parent_got_key)
        fail("keys are not passed on to Winamp");

    FreeLibrary(dll);
    sandbox_leave();
    source_close(&source);
    DestroyWindow(parent);
    printf(failures ? "%ld check(s) FAILED\n" : "OK\n", failures);
    return failures ? EXIT_CHECK : 0;
}
