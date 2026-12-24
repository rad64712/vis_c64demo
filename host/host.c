/* Test host: loads the plugin the way Winamp does, feeds it synthetic audio or
** a WAV file, saves frames and checks them. Exit code 0 means that every check passed. */
#include "vis_api.h"
#include "fb.h"
#include "image.h"
#include <math.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAMPLES 576
#define RATE 44100
#define PI 3.14159265358979323846
#define MAX_SAVES 64
#define HANG_MS 5000
#define UNPAINTED 0x00FF00FFu /* fills the capture; must not survive painting */

enum { EXIT_CHECK = 1, EXIT_USAGE = 2, EXIT_CRASH = 3, EXIT_HANG = 4 };
enum { SIG_SINE, SIG_QUIET, SIG_NOISE, SIG_SILENCE, SIG_KICK, SIG_COUNT,
       SIG_WAV = SIG_COUNT }; /* SIG_WAV is chosen with --wav, not --signal */
static const char *const SIGNAL_NAMES[SIG_COUNT + 1] = {
    "sine", "quiet", "noise", "silence", "kick", "wav"
};

static struct {
    char dll[MAX_PATH];
    const char *out, *wav;
    int signal, channels, frames, cycles, close_at;
    int saves[MAX_SAVES], save_count;
} opt;

static HMODULE dll;
static winampVisModule *mod;
static volatile LONG heartbeat;
static volatile LONG failures;
static int cycle;             /* written only while no vis thread runs */
static int parent_got_key;    /* main thread only */
static int frames_saved;
static LARGE_INTEGER play_start; /* when the current cycle began to play */

static struct {
    unsigned char *file;      /* the whole file */
    const short *pcm;         /* interleaved, inside file */
    int channels, rate, length; /* length in sample frames */
} wav;

static void fail(const char *what)
{
    fprintf(stderr, "FAIL: %s\n", what);
    InterlockedIncrement(&failures);
}

/* ---- synthetic audio ---- */

static int sample_at(int ch, double t)
{
    static unsigned rng = 0x1234567;

    switch (opt.signal) {
    case SIG_SINE:
        return (int)(100 * sin(2 * PI * (ch ? 220 : 440) * t));
    case SIG_QUIET:
        return (int)(16 * sin(2 * PI * 440 * t));
    case SIG_NOISE:
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return (int)(rng % 255) - 127;
    case SIG_KICK: { /* 120 BPM: one hit every half second */
        double since = fmod(t, 0.5);
        return (int)(120 * exp(-since * 12) * sin(2 * PI * 60 * since));
    }
    }
    return 0;
}

/* ---- WAV input: 16-bit PCM, mono or stereo ---- */

static unsigned le16(const unsigned char *p) { return p[0] | p[1] << 8; }
static unsigned le32(const unsigned char *p) { return le16(p) | le16(p + 2) << 16; }

/* Returns NULL if the file is usable, otherwise the reason why not. */
static const char *load_wav(const char *path)
{
    FILE *f = fopen(path, "rb");
    long size = 0;
    unsigned n, pos = 12, data = 0, data_len = 0;
    unsigned char *p;

    if (!f)
        return "cannot open the file";
    if (fseek(f, 0, SEEK_END) || (size = ftell(f)) < 12 || size > 1 << 30
        || fseek(f, 0, SEEK_SET)) {
        fclose(f);
        return "the file is empty, too short or over 1 GB";
    }
    n = (unsigned)size;
    p = wav.file = malloc(n);
    if (!p || fread(p, 1, n, f) != n) {
        fclose(f);
        return "cannot read the file";
    }
    fclose(f);
    if (memcmp(p, "RIFF", 4) || memcmp(p + 8, "WAVE", 4))
        return "not a WAV file";

    while (!data && n - pos >= 8) {
        const unsigned char *chunk = p + pos;
        unsigned len = le32(chunk + 4);
        pos += 8;
        if (!memcmp(chunk, "data", 4)) {
            /* Streaming tools leave a wrong length here, so trust the file size. */
            data = pos;
            data_len = min(len, n - pos);
            break;
        }
        if (len > n - pos)
            return "damaged: a chunk is longer than the file";
        if (!memcmp(chunk, "fmt ", 4)) {
            unsigned tag = len >= 16 ? le16(p + pos) : 0;
            if (tag == 0xFFFE && len >= 40)
                tag = le16(p + pos + 24); /* extensible: the real format */
            if (tag != 1 || le16(p + pos + 14) != 16)
                return "only 16-bit PCM is supported";
            wav.channels = le16(p + pos + 2);
            wav.rate = (int)le32(p + pos + 4);
            if (wav.channels < 1 || wav.channels > 2)
                return "only mono and stereo are supported";
            if (wav.rate < 8000 || wav.rate > 192000)
                return "unsupported sample rate";
        }
        pos += min(len + (len & 1), n - pos); /* chunks are padded to even size */
    }
    if (!wav.channels || !data)
        return "damaged: no format or no audio data";
    wav.pcm = (const short *)(p + data); /* x86 allows unaligned reads */
    wav.length = data_len / (wav.channels * 2);
    return wav.length ? NULL : "the file holds no audio";
}

/* Position in the file by the clock, as in a player: the frame rate must not
** change the tempo, or beat detection would be tested at the wrong speed. */
static __int64 wav_position(void)
{
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    return (now.QuadPart - play_start.QuadPart) * wav.rate / freq.QuadPart;
}

static void feed_wav(void)
{
    __int64 pos = wav_position();
    int ch, i;

    for (ch = 0; ch < mod->waveformNch && ch < wav.channels; ch++)
        for (i = 0; i < SAMPLES; i++)
            mod->waveformData[ch][i] = pos + i < wav.length
                ? (unsigned char)(wav.pcm[(pos + i) * wav.channels + ch] >> 8) : 0;
}

/* Fills only what the module asked for, as Winamp does. */
static void feed_audio(int frame)
{
    double start = frame * mod->delayMs / 1000.0;
    int ch, i;

    if (opt.signal == SIG_WAV) {
        feed_wav();
        return;
    }
    for (ch = 0; ch < mod->waveformNch && ch < opt.channels; ch++)
        for (i = 0; i < SAMPLES; i++)
            mod->waveformData[ch][i] =
                (unsigned char)(signed char)sample_at(ch, start + (double)i / RATE);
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
** drawing and continues to the window edges. Then checks the oscilloscope. */
static void check_image(const Image *im)
{
    static signed char px[FB_H][FB_W];
    int scale = max(1, min(im->w / FB_W, im->h / FB_H));
    int left = (im->w - FB_W * scale) / 2, top = (im->h - FB_H * scale) / 2;
    int bad_color = 0, uneven = 0, bad_margin = 0, bad_border = 0;
    int count[16] = {0}, background = 0, rows = 0, cols = 0, row_pct, col_pct, x, y;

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
                bad_border += px[y][x] != px[y][0];
            else
                count[px[y][x]]++;
        }
    if (bad_color)
        fail("colors outside the C64 palette, or unpainted pixels");
    if (uneven)
        fail("the pixels are not scaled evenly");
    if (bad_margin)
        fail("the border does not continue to the window edges");
    if (bad_border)
        fail("something is drawn over the border");

    /* The trace is everything that is not the most common screen color. */
    for (x = 1; x < 16; x++)
        if (count[x] > count[background])
            background = x;
    for (y = 0; y < SCREEN_H; y++) {
        for (x = 0; x < SCREEN_W && px[SCREEN_Y + y][SCREEN_X + x] == background; x++)
            ;
        rows += x < SCREEN_W;
    }
    for (x = 0; x < SCREEN_W; x++) {
        for (y = 0; y < SCREEN_H && px[SCREEN_Y + y][SCREEN_X + x] == background; y++)
            ;
        cols += y < SCREEN_H;
    }
    row_pct = rows * 100 / SCREEN_H;
    col_pct = cols * 100 / SCREEN_W;
    printf("  %dx%d at %dx, trace covers %d%% of columns, %d%% of rows\n",
           im->w, im->h, scale, col_pct, row_pct);
    if (col_pct < 100)
        fail("the trace has gaps or is missing");
    if (opt.signal == SIG_SINE && row_pct < 50)
        fail("a loud sine is drawn too flat");
    if (opt.signal == SIG_QUIET && (row_pct < 5 || row_pct > 25))
        fail("a quiet sine has the wrong height (sign error in the samples?)");
    if (opt.signal == SIG_SILENCE && row_pct > 5)
        fail("silence is not a flat line");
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

static unsigned __stdcall vis_thread(void *arg)
{
    HWND hwnd = NULL;
    int frame = 0, stopped = 0, i;
    int frames = opt.frames;
    LARGE_INTEGER t0, t1, freq;

    (void)arg;
    if (cycle > 0 && frames > 10)
        frames = 10; /* later cycles only look for leaks */

    if (mod->Init(mod) != 0) {
        fail("Init failed");
        return 0;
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
        if (opt.signal == SIG_WAV && !frames && wav_position() >= wav.length)
            break; /* end of the track */

        feed_audio(frame);
        if (mod->Render(mod) != 0) {
            fail("Render asked to stop");
            break;
        }
        if (cycle == 0 && frames && frame == 5)
            check_resize(hwnd);
        if (cycle == 0)
            for (i = 0; i < opt.save_count; i++)
                if (opt.saves[i] == frame)
                    save_frame(hwnd, frame);
        if (cycle == 0 && frame == opt.close_at) {
            PostMessageA(hwnd, WM_KEYDOWN, 'X', 0); /* must reach the parent */
            PostMessageA(hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
        }
        frame++;
        InterlockedIncrement(&heartbeat);
        Sleep(mod->delayMs);
    }
    QueryPerformanceCounter(&t1);
    if (cycle == 0)
        printf("%d frames, %.1f fps\n", frame,
               frame * (double)freq.QuadPart / (double)(t1.QuadPart - t0.QuadPart));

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
    return 0;
}

/* ---- main thread: stands in for Winamp's main window ---- */

static LRESULT CALLBACK parent_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN && wp == 'X')
        parent_got_key = 1;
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

static void run_cycle(void)
{
    HANDLE thread = (HANDLE)_beginthreadex(NULL, 0, vis_thread, NULL, 0, NULL);
    LONG last = heartbeat;
    DWORD since = GetTickCount();

    if (!thread) {
        fail("could not start the vis thread");
        return;
    }
    while (MsgWaitForMultipleObjects(1, &thread, FALSE, 100, QS_ALLINPUT) != WAIT_OBJECT_0) {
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
        "host [--dll FILE] [--signal sine|quiet|noise|silence|kick] [--channels 1|2]\n"
        "     [--wav FILE]"
        " [--frames N] [--save F1,F2,...] [--out DIR] [--cycles N] [--close-at F]\n"
        "--wav plays a 16-bit PCM file, mono or stereo, in place of a test signal.\n"
        "Without --frames it runs until the window is closed or the WAV file ends.\n"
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

    if (opt.wav) {
        const char *error = load_wav(opt.wav);
        if (error) {
            fprintf(stderr, "FAIL: %s: %s\n", opt.wav, error);
            return EXIT_CHECK;
        }
        opt.channels = wav.channels;
        printf("%s: %d Hz, %.1f s\n", opt.wav, wav.rate, (double)wav.length / wav.rate);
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
    if (mod->spectrumNch) {
        fail("the plugin wants spectrum data, which this host cannot make yet");
        return EXIT_CHECK;
    }
    printf("%s / %s, signal %s, %d channel(s)\n", header->description,
           mod->description, SIGNAL_NAMES[opt.signal], opt.channels);

    mod->hwndParent = parent;
    mod->hDllInstance = dll;
    mod->sRate = opt.wav ? wav.rate : RATE;
    mod->nCh = opt.channels;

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
    if (opt.close_at >= 0 && !parent_got_key)
        fail("keys are not passed on to Winamp");

    FreeLibrary(dll);
    free(wav.file);
    DestroyWindow(parent);
    printf(failures ? "%ld check(s) FAILED\n" : "OK\n", failures);
    return failures ? EXIT_CHECK : 0;
}
