/* Uses the settings dialog as a person would, with and without a running demo, and checks
** what it stores and does. The main thread stands in for Winamp's, another one runs the
** demo, a third one clicks.
**
** config_test [--dll FILE] [--out FOLDER] */
#include "vis_api.h"
#include "image.h"
#include "resource.h"
#include "sandbox.h"
#include "source.h"
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WM_CONFIGURE (WM_APP + 1)
#define WAIT_MS 5000

static winampVisModule *mod;
static HWND parent;
static const char *out;
static volatile LONG failures, frames, stop_demo, config_returned;
static HANDLE demo_thread;

static void check(int ok, const char *what)
{
    if (ok)
        return;
    fprintf(stderr, "FAIL: %s\n", what);
    InterlockedIncrement(&failures);
}

static void die(const char *what)
{
    fprintf(stderr, "FAIL: %s\n", what);
    fflush(NULL);
    TerminateProcess(GetCurrentProcess(), 3);
}

static LONG WINAPI on_crash(EXCEPTION_POINTERS *e)
{
    char text[96];
    snprintf(text, sizeof text, "crash, exception 0x%08lX at %p",
             e->ExceptionRecord->ExceptionCode, e->ExceptionRecord->ExceptionAddress);
    die(text);
    return EXCEPTION_EXECUTE_HANDLER;
}

/* ---- windows of this process ---- */

typedef struct { const char *cls, *title; HWND found; } Search;

static BOOL CALLBACK match(HWND hwnd, LPARAM lp)
{
    Search *s = (Search *)lp;
    char text[64] = "";
    DWORD process;

    GetWindowThreadProcessId(hwnd, &process);
    if (process != GetCurrentProcessId() || !IsWindowVisible(hwnd))
        return TRUE;
    GetClassNameA(hwnd, text, sizeof text);
    if (strcmp(text, s->cls))
        return TRUE;
    if (s->title) {
        GetWindowTextA(hwnd, text, sizeof text);
        if (strcmp(text, s->title))
            return TRUE;
    }
    s->found = hwnd;
    return FALSE;
}

static HWND find(const char *cls, const char *title)
{
    Search s = { cls, title, NULL };
    EnumWindows(match, (LPARAM)&s);
    return s.found;
}

static HWND wait_for(const char *cls, const char *title)
{
    DWORD start = GetTickCount();
    HWND hwnd;
    while ((hwnd = find(cls, title)) == NULL && GetTickCount() - start < WAIT_MS)
        Sleep(10);
    if (!hwnd)
        die(title ? title : cls);
    Sleep(50); /* it is visible before it is painted */
    return hwnd;
}

static void wait_closed(HWND hwnd)
{
    DWORD start = GetTickCount();
    while (IsWindow(hwnd) && GetTickCount() - start < WAIT_MS)
        Sleep(10);
    if (IsWindow(hwnd))
        die("a dialog does not close");
}

static void save_picture(HWND hwnd, const char *name)
{
    BITMAPINFO bi = {0};
    RECT rc;
    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP bmp;
    void *bits = NULL;
    char path[MAX_PATH];
    Image im;

    GetWindowRect(hwnd, &rc);
    im.w = rc.right - rc.left;
    im.h = rc.bottom - rc.top;
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = im.w;
    bi.bmiHeader.biHeight = -im.h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (bmp) {
        HGDIOBJ old = SelectObject(dc, bmp);
        PrintWindow(hwnd, dc, 0);
        GdiFlush();
        im.px = bits;
        snprintf(path, sizeof path, "%s\\%s.png", out, name);
        check(save_png(path, &im), "a picture could not be saved");
        SelectObject(dc, old);
        DeleteObject(bmp);
    }
    DeleteDC(dc);
}

/* ---- the dialog ---- */

static HWND open_settings(void)
{
    config_returned = 0;
    PostMessageA(parent, WM_CONFIGURE, 0, 0);
    return wait_for("#32770", "C64 Demo Settings");
}

static int is_checked(HWND dialog, int id)
{
    HWND box = GetDlgItem(dialog, id);
    if (!box)
        die("a check box is missing");
    return SendMessageA(box, BM_GETCHECK, 0, 0) == BST_CHECKED;
}

static void set_check(HWND dialog, int id, int on)
{
    int tries;
    for (tries = 0; tries < 20 && is_checked(dialog, id) != on; tries++) {
        SendMessageA(GetDlgItem(dialog, id), BM_CLICK, 0, 0);
        Sleep(tries ? 20 : 0);
    }
    check(is_checked(dialog, id) == on, "a check box does not react");
}

/* Every effect on or off. */
static void set_all(HWND dialog, int on)
{
    static const struct { int first, count; } boxes[] = {
        { IDC_BACKGROUND, 14 }, { IDC_MAIN, 10 }, { IDC_TEXT, 3 }, { IDC_SCOPE, 1 },
        { IDC_SHIFTER, 1 }
    };
    int i, k;
    for (i = 0; i < 5; i++)
        for (k = 0; k < boxes[i].count; k++) {
            if (on < 0) /* only look */
                check(is_checked(dialog, boxes[i].first + k), "a damaged file turns an effect off");
            else
                set_check(dialog, boxes[i].first + k, on);
        }
}

/* Presses a button, and waits until the dialog is gone and Config has returned. */
static void finish(HWND dialog, int button)
{
    DWORD start = GetTickCount();
    PostMessageA(GetDlgItem(dialog, button), BM_CLICK, 0, 0);
    wait_closed(dialog);
    while (!config_returned && GetTickCount() - start < WAIT_MS)
        Sleep(5);
    check(config_returned, "Config does not return");
}

static int stored(const char *section, const char *key)
{
    return GetPrivateProfileIntA(section, key, -1, sandbox_ini());
}

static void write_file(const char *text)
{
    FILE *f = fopen(sandbox_ini(), "wb");
    if (!f || fputs(text, f) < 0)
        die("could not write the settings file");
    fclose(f);
}

static int file_is(const char *text)
{
    char now[512] = "";
    FILE *f = fopen(sandbox_ini(), "rb");
    size_t n;
    if (!f)
        return 0;
    n = fread(now, 1, sizeof now - 1, f);
    now[n] = 0;
    fclose(f);
    return !strcmp(now, text);
}

/* ---- the demo ---- */

static unsigned __stdcall run_demo(void *arg)
{
    static Source src;
    double t = 0;
    MSG msg;

    (void)arg;
    source_init(&src, SIG_KICK);
    if (mod->Init(mod) != 0)
        die("Init failed");
    while (!stop_demo) {
        while (PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT)
                goto end;
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
        source_fill(&src, t, mod->waveformData, 2, mod->spectrumData, 2);
        if (mod->Render(mod))
            break;
        InterlockedIncrement(&frames);
        t += 0.02;
        Sleep(mod->delayMs);
    }
end:
    mod->Quit(mod);
    source_close(&src);
    return 0;
}

static void wait_frames(int n)
{
    LONG from = frames;
    DWORD start = GetTickCount();
    while (frames - from < n && GetTickCount() - start < WAIT_MS + n * 40u)
        Sleep(5);
    if (frames - from < n)
        die("the demo hangs");
}

static HWND start_demo(void)
{
    stop_demo = 0;
    demo_thread = (HANDLE)_beginthreadex(NULL, 0, run_demo, NULL, 0, NULL);
    if (!demo_thread)
        die("could not start the demo's thread");
    wait_frames(3);
    return wait_for("C64DemoVis", NULL);
}

static void wait_demo_end(void)
{
    if (WaitForSingleObject(demo_thread, WAIT_MS) != WAIT_OBJECT_0)
        die("the demo does not end");
    CloseHandle(demo_thread);
}

static void close_demo(HWND window)
{
    PostMessageA(window, WM_KEYDOWN, VK_ESCAPE, 0);
    wait_demo_end();
}

static int is_on_top(HWND window)
{
    return (GetWindowLongPtrA(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
}

/* ---- the checks ---- */

static void test_damaged_file(void)
{
    static const char damaged[] = "[Effects]\r\nPlasma=banana\r\nFire=7\r\nTunnel=\r\n[Options\r\n"
        "BootScreen=2\r\nKeepWindow=no\r\n]]=\x01\x02\r\n[Window]\r\nLeft=99999999999999\r\nTop=-3x\r\n";
    HWND dialog, window;

    write_file(damaged);
    dialog = open_settings();
    set_all(dialog, -1);
    check(is_checked(dialog, IDC_BOOT_SCREEN) && is_checked(dialog, IDC_KEEP_WINDOW)
          && is_checked(dialog, IDC_LIMIT_FLASHES)
          && !is_checked(dialog, IDC_ON_TOP), "a damaged file does not give the defaults");
    save_picture(dialog, "settings");

    set_all(dialog, 0);
    check(!IsWindowEnabled(GetDlgItem(dialog, IDOK))
          && IsWindowVisible(GetDlgItem(dialog, IDC_NEEDS_BACKGROUND)),
          "the dialog accepts no background at all");
    save_picture(dialog, "settings_no_background");
    /* Enter must not get around that either. */
    SendMessageA(dialog, WM_COMMAND, IDOK, 0);
    check(IsWindow(dialog), "Enter accepts no background at all");
    set_check(dialog, IDC_BACKGROUND + 7, 1);
    check(IsWindowEnabled(GetDlgItem(dialog, IDOK))
          && !IsWindowVisible(GetDlgItem(dialog, IDC_NEEDS_BACKGROUND)),
          "the dialog does not accept one background");
    finish(dialog, IDCANCEL);
    check(file_is(damaged), "Cancel changes the settings");
    window = start_demo();
    wait_frames(10);
    close_demo(window);
}

static void test_about(void)
{
    HWND dialog = open_settings(), about;

    PostMessageA(GetDlgItem(dialog, IDC_ABOUT), BM_CLICK, 0, 0);
    about = wait_for("#32770", "About C64 Demo");
    save_picture(about, "about");
    PostMessageA(about, WM_KEYDOWN, VK_ESCAPE, 0);
    wait_closed(about);
    check(IsWindow(dialog), "Esc on the About page closes the settings too");
    finish(dialog, IDCANCEL);
}

/* Plasma and vector shapes do not go together, so the plasma must stand alone. */
static void test_few_effects(void)
{
    HWND dialog = open_settings(), window;

    set_all(dialog, 0);
    set_check(dialog, IDC_BACKGROUND + 1, 1);
    set_check(dialog, IDC_MAIN + 2, 1);
    set_check(dialog, IDC_BOOT_SCREEN, 0);
    set_check(dialog, IDC_ON_TOP, 1);
    finish(dialog, IDOK);
    check(stored("Effects", "Plasma") == 1 && stored("Effects", "VectorShapes") == 1
          && stored("Effects", "Fire") == 0 && stored("Effects", "SineScroller") == 0
          && stored("Effects", "LineBending") == 0 && stored("Options", "BootScreen") == 0
          && stored("Options", "AlwaysOnTop") == 1 && stored("Options", "KeepWindow") == 1,
          "OK does not store the settings");

    window = start_demo();
    check(is_on_top(window), "the window is not on top");
    wait_frames(60);
    save_picture(window, "only_plasma");

    dialog = open_settings();
    check(is_checked(dialog, IDC_BACKGROUND + 1) && !is_checked(dialog, IDC_BACKGROUND)
          && is_checked(dialog, IDC_ON_TOP) && !is_checked(dialog, IDC_BOOT_SCREEN),
          "the dialog does not show what is stored");
    wait_frames(20); /* the demo goes on behind the dialog */
    set_check(dialog, IDC_BACKGROUND + 5, 1);
    set_check(dialog, IDC_BACKGROUND + 1, 0);
    set_check(dialog, IDC_ON_TOP, 0);
    finish(dialog, IDOK);
    wait_frames(75);
    check(!is_on_top(window), "the window stays on top");
    save_picture(window, "then_kaleidoscope");
    PostMessageA(window, WM_KEYDOWN, VK_F1, 0);
    wait_frames(5);
    save_picture(window, "f1");

    /* The demo ends while the dialog is open. */
    dialog = open_settings();
    close_demo(window);
    set_all(dialog, 1);
    set_check(dialog, IDC_BOOT_SCREEN, 1);
    finish(dialog, IDOK);
    check(stored("Effects", "Fire") == 1, "nothing is stored after the end of the demo");
}

/* The flash limit can be turned off, but no file remembers it. */
static void test_flash_limit(void)
{
    char before[4096] = "", after[4096] = "";
    HWND dialog = open_settings();
    FILE *f;
    int i;

    check(is_checked(dialog, IDC_LIMIT_FLASHES), "the flash limit is not on at first");
    finish(dialog, IDOK);
    for (i = 0; i < 2; i++) {
        char *text = i ? after : before;
        f = fopen(sandbox_ini(), "rb");
        if (!f)
            die("no settings file");
        text[fread(text, 1, sizeof before - 1, f)] = 0;
        fclose(f);
        if (i)
            break;
        dialog = open_settings();
        set_check(dialog, IDC_LIMIT_FLASHES, 0);
        finish(dialog, IDCANCEL);
        dialog = open_settings();
        check(is_checked(dialog, IDC_LIMIT_FLASHES), "Cancel turns the flash limit off");
        set_check(dialog, IDC_LIMIT_FLASHES, 0);
        finish(dialog, IDOK);
    }
    check(before[0] && !strcmp(before, after), "the file remembers the flash limit");
    close_demo(start_demo()); /* a new window does not bring it back */
    dialog = open_settings();
    check(!is_checked(dialog, IDC_LIMIT_FLASHES), "the flash limit does not stay off");
    set_check(dialog, IDC_LIMIT_FLASHES, 1);
    finish(dialog, IDOK);
}

static void test_window_place(void)
{
    HWND window = start_demo(), dialog;
    RECT place, now;
    MONITORINFO mi = { sizeof mi };

    GetMonitorInfoA(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi);
    GetWindowRect(window, &place);
    SetWindowPos(window, NULL, mi.rcWork.left + 37, mi.rcWork.top + 53,
                 place.right - place.left - 384, place.bottom - place.top - 272, SWP_NOZORDER);
    GetWindowRect(window, &place);
    close_demo(window);

    window = start_demo();
    GetWindowRect(window, &now);
    check(EqualRect(&now, &place), "the window does not open where it was");
    /* Closed in full screen: the place of the window counts. */
    PostMessageA(window, WM_LBUTTONDBLCLK, 0, 0);
    wait_frames(5);
    PostMessageA(window, WM_CLOSE, 0, 0);
    wait_demo_end();
    window = start_demo();
    GetWindowRect(window, &now);
    check(EqualRect(&now, &place), "full screen spoils the stored place");
    ShowWindowAsync(window, SW_MAXIMIZE);
    wait_frames(5);
    close_demo(window);
    window = start_demo();
    check(IsZoomed(window), "the window does not open maximized again");
    close_demo(window);

    /* A place on a monitor that is gone. */
    WritePrivateProfileStringA("Window", "Maximized", "0", sandbox_ini());
    WritePrivateProfileStringA("Window", "Left", "50000", sandbox_ini());
    WritePrivateProfileStringA("Window", "Right", "50400", sandbox_ini());
    window = start_demo();
    check(MonitorFromWindow(window, MONITOR_DEFAULTTONULL) != NULL,
          "the window opens outside all monitors");
    close_demo(window);

    dialog = open_settings();
    set_check(dialog, IDC_KEEP_WINDOW, 0);
    finish(dialog, IDOK);
    WritePrivateProfileStringA("Window", "Left", "1234", sandbox_ini());
    window = start_demo();
    close_demo(window);
    check(stored("Window", "Left") == 1234, "the place is stored although it should not be");
}

static void test_write_protection(void)
{
    HWND dialog, box;

    SetFileAttributesA(sandbox_ini(), FILE_ATTRIBUTE_READONLY);
    dialog = open_settings();
    set_check(dialog, IDC_BOOT_SCREEN, 0);
    PostMessageA(GetDlgItem(dialog, IDOK), BM_CLICK, 0, 0);
    box = wait_for("#32770", "C64 Demo");
    save_picture(box, "write_protected");
    PostMessageA(box, WM_CLOSE, 0, 0);
    wait_closed(box);
    check(IsWindow(dialog), "the dialog closes although nothing was stored");
    finish(dialog, IDCANCEL);
    check(stored("Options", "BootScreen") == 1, "a write-protected file was changed");
    SetFileAttributesA(sandbox_ini(), FILE_ATTRIBUTE_NORMAL);
}

static void test_leaks(void)
{
    DWORD gdi = 0, user = 0;
    int i;

    for (i = 0; i < 6; i++) {
        test_about();
        if (i == 1) { /* by now Windows has filled its own caches */
            gdi = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
            user = GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS);
        }
    }
    printf("handles after 2 and 6 dialogs: %lu and %lu GDI, %lu and %lu USER\n", gdi,
           GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS), user,
           GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS));
    check(GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS) <= gdi
          && GetGuiResources(GetCurrentProcess(), GR_USEROBJECTS) <= user,
          "the dialogs leak handles");
}

static unsigned __stdcall click_through(void *main_thread)
{
    static const struct { const char *name; void (*run)(void); } tests[] = {
        { "damaged file, Cancel", test_damaged_file }, { "About page", test_about },
        { "few effects, running demo", test_few_effects },
        { "place of the window", test_window_place },
        { "flash limit", test_flash_limit },
        { "write protection", test_write_protection }, { "leaks", test_leaks }
    };
    int i;
    for (i = 0; i < 7; i++) {
        printf("%s\n", tests[i].name);
        fflush(stdout);
        tests[i].run();
    }
    PostThreadMessageA((DWORD)(DWORD_PTR)main_thread, WM_QUIT, 0, 0);
    return 0;
}

static LRESULT CALLBACK parent_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_CONFIGURE) {
        mod->Config(mod);
        config_returned = 1;
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

int main(int argc, char **argv)
{
    char path[MAX_PATH], *slash;
    WNDCLASSA wc = {0};
    winampVisGetHeaderType get_header;
    winampVisHeader *header;
    HMODULE dll;
    HANDLE clicks;
    MSG msg;
    int i;

    GetModuleFileNameA(NULL, path, MAX_PATH);
    slash = strrchr(path, '\\');
    if (!slash || slash - path > MAX_PATH - 20)
        return 2;
    strcpy(slash + 1, "vis_c64demo.dll");
    out = ".";
    for (i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--dll"))
            snprintf(path, sizeof path, "%s", argv[i + 1]);
        else if (!strcmp(argv[i], "--out"))
            out = argv[i + 1];
        else
            break;
    }
    if (i != argc) {
        fprintf(stderr, "config_test [--dll FILE] [--out FOLDER]\n");
        return 2;
    }
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter(on_crash);
    CreateDirectoryA(out, NULL);

    wc.lpfnWndProc = parent_proc;
    wc.hInstance = GetModuleHandleA(NULL);
    wc.lpszClassName = "C64DemoConfigParent";
    RegisterClassA(&wc);
    parent = CreateWindowA(wc.lpszClassName, "config_test", WS_OVERLAPPEDWINDOW | WS_VISIBLE,
                           200, 200, 300, 120, NULL, NULL, wc.hInstance, NULL);
    dll = parent && sandbox_enter(path) ? LoadLibraryA(path) : NULL;
    get_header = dll ? (winampVisGetHeaderType)GetProcAddress(dll, "winampVisGetHeader") : NULL;
    header = get_header ? get_header() : NULL;
    mod = header ? header->getModule(0) : NULL;
    if (!mod) {
        fprintf(stderr, "FAIL: could not load %s\n", path);
        return 1;
    }
    mod->hwndParent = parent;
    mod->hDllInstance = dll;
    mod->sRate = 44100;
    mod->nCh = 2;

    clicks = (HANDLE)_beginthreadex(NULL, 0, click_through,
                                    (void *)(DWORD_PTR)GetCurrentThreadId(), 0, NULL);
    if (!clicks)
        die("could not start the clicking thread");
    while (GetMessageA(&msg, NULL, 0, 0) > 0)
        DispatchMessageA(&msg);
    CloseHandle(clicks);
    DestroyWindow(parent);
    FreeLibrary(dll);
    sandbox_leave();
    printf(failures ? "%ld check(s) FAILED\n" : "config_test OK\n", failures);
    return failures != 0;
}
