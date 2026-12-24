/* Test host: loads the plugin the way Winamp does, feeds it synthetic audio or
** a WAV file, saves frames and checks them. Exit code 0 means that every check passed. */
#include "vis_api.h"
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

/* ---- image files ---- */

typedef struct { int w, h; DWORD *px; } Image; /* top-down 0x00RRGGBB */

static unsigned crc32(unsigned crc, const unsigned char *p, size_t n)
{
    int k;
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        for (k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
    }
    return ~crc;
}

static void be32(unsigned char *p, unsigned v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

/* buf has 8 free bytes before the data and 4 after it. */
static int png_chunk(FILE *f, const char *type, unsigned char *buf, unsigned len)
{
    be32(buf, len);
    memcpy(buf + 4, type, 4);
    be32(buf + 8 + len, crc32(0, buf + 4, len + 4));
    return fwrite(buf, 1, len + 12, f) == len + 12;
}

/* Stored (uncompressed) deflate blocks: big files, but no library needed. */
static int save_png(const char *path, const Image *im)
{
    static const unsigned char sig[8] = { 137, 'P', 'N', 'G', 13, 10, 26, 10 };
    unsigned row = 1 + im->w * 3, raw = row * im->h, pos = 0, a = 1, b = 0, i;
    unsigned char head[8 + 13 + 4] = {0}, tail[12];
    unsigned char *buf = malloc(8 + 2 + raw + (raw / 65535 + 1) * 5 + 4 + 4);
    unsigned char *p;
    FILE *f;
    int ok;

    if (!buf)
        return 0;
    p = buf + 8;
    *p++ = 0x78;
    *p++ = 0x01;
    for (i = 0; i < raw; i++) {
        unsigned x = i % row, v = 0;
        if (pos == 0) {
            unsigned n = min(raw - i, 65535u);
            *p++ = (unsigned char)(i + n == raw);
            *p++ = (unsigned char)n;
            *p++ = (unsigned char)(n >> 8);
            *p++ = (unsigned char)~n;
            *p++ = (unsigned char)(~n >> 8);
            pos = n;
        }
        if (x > 0) /* byte 0 of each row is the filter type */
            v = (im->px[(i / row) * im->w + (x - 1) / 3] >> (16 - 8 * ((x - 1) % 3))) & 255;
        *p++ = (unsigned char)v;
        a = (a + v) % 65521;
        b = (b + a) % 65521;
        pos--;
    }
    be32(p, b << 16 | a);
    p += 4;

    be32(head + 8, im->w);
    be32(head + 12, im->h);
    head[16] = 8; /* bits per channel */
    head[17] = 2; /* RGB */

    f = fopen(path, "wb");
    ok = f && fwrite(sig, 1, 8, f) == 8
           && png_chunk(f, "IHDR", head, 13)
           && png_chunk(f, "IDAT", buf, (unsigned)(p - buf - 8))
           && png_chunk(f, "IEND", tail, 0);
    if (f && fclose(f))
        ok = 0;
    free(buf);
    return ok;
}

static int save_bmp(const char *path, const Image *im)
{
    BITMAPFILEHEADER fh = {0};
    BITMAPINFOHEADER ih = {0};
    DWORD size = im->w * im->h * 4;
    FILE *f = fopen(path, "wb");
    int ok, y;

    if (!f)
        return 0;
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof fh + sizeof ih;
    fh.bfSize = fh.bfOffBits + size;
    ih.biSize = sizeof ih;
    ih.biWidth = im->w;
    ih.biHeight = im->h;
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    ih.biSizeImage = size;
    ok = fwrite(&fh, sizeof fh, 1, f) == 1 && fwrite(&ih, sizeof ih, 1, f) == 1;
    for (y = im->h - 1; ok && y >= 0; y--)
        ok = fwrite(im->px + y * im->w, 4, im->w, f) == (size_t)im->w;
    if (fclose(f))
        ok = 0;
    return ok;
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

/* Milestone 1 checks: a trace on black. They know nothing about its position. */
static void check_image(const Image *im)
{
    int x, y, unpainted = 0, rows = 0, cols = 0, row_pct, col_pct;

    for (y = 0; y < im->h; y++) {
        int lit = 0;
        for (x = 0; x < im->w; x++) {
            DWORD c = im->px[y * im->w + x];
            unpainted += c == UNPAINTED;
            lit |= c != 0;
        }
        rows += lit;
    }
    for (x = 0; x < im->w; x++) {
        for (y = 0; y < im->h && !im->px[y * im->w + x]; y++)
            ;
        cols += y < im->h;
    }
    row_pct = rows * 100 / im->h;
    col_pct = cols * 100 / im->w;
    printf("  %dx%d, trace covers %d%% of columns, %d%% of rows\n",
           im->w, im->h, col_pct, row_pct);

    if (unpainted)
        fail("the window left pixels unpainted");
    if (col_pct < 100)
        fail("the trace has gaps or is missing");
    if (opt.signal == SIG_SINE && row_pct < 50)
        fail("a loud sine is drawn too flat");
    if (opt.signal == SIG_QUIET && (row_pct < 5 || row_pct > 25))
        fail("a quiet sine has the wrong height (sign error in the samples?)");
    if (opt.signal == SIG_SILENCE && row_pct > 5)
        fail("silence is not a flat line");
}

static void save_frame(HWND hwnd, int frame)
{
    char path[MAX_PATH];
    Image im;

    if (!capture(hwnd, &im)) {
        fail("could not capture the window");
        return;
    }
    snprintf(path, sizeof path, "%s\\%s_%dch_%04d.png", opt.out,
             SIGNAL_NAMES[opt.signal], opt.channels, frame);
    printf("frame %d: %s\n", frame, path);
    frames_saved++;
    if (!save_png(path, &im))
        fail("could not write the PNG");
    strcpy(strrchr(path, '.'), ".bmp");
    if (!save_bmp(path, &im))
        fail("could not write the BMP");
    check_image(&im);
    free(im.px);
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
        if (im.w % 384 || im.h % 272 || im.w / 384 != im.h / 272)
            fail("the window size is not a whole multiple of 384x272");
        check_image(&im);
        free(im.px);
    }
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
