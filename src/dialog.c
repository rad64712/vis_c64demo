#include "dialog.h"
#include "effects/screens.h"
#include "resource.h"
#include "settings.h"

#define ABOUT_SCALE 2
#define ABOUT_EDGE 12 /* how much of the border the About page shows */

extern IMAGE_DOS_HEADER __ImageBase;
#define THIS_DLL ((HINSTANCE)&__ImageBase)

/* Dialogs run on Winamp's main thread, one at a time. The demo's thread never comes here. */
static Settings settings;
static volatile LONG limit_flashes = 1; /* not one of the stored settings */
static Framebuffer about_page;
static DWORD about_pixels[FB_W * FB_H];

static void center(HWND hwnd, int w, int h)
{
    RECT over;
    HWND parent = GetParent(hwnd);

    if (!parent || !GetWindowRect(parent, &over))
        SystemParametersInfoA(SPI_GETWORKAREA, 0, &over, 0);
    SetWindowPos(hwnd, NULL, (over.left + over.right - w) / 2, (over.top + over.bottom - h) / 2,
                 w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageA(hwnd, DM_REPOSITION, 0, 0); /* back onto the monitor if necessary */
}

static void paint_about(HDC dc)
{
    BITMAPINFO bi = {0};
    int w = SCREEN_W + 2 * ABOUT_EDGE, h = SCREEN_H + 2 * ABOUT_EDGE;

    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = FB_W;
    bi.bmiHeader.biHeight = -FB_H;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    SetStretchBltMode(dc, COLORONCOLOR);
    /* As much is cut off above as below, so it does not matter from which end GDI counts
    ** the lines. */
    StretchDIBits(dc, 0, 0, w * ABOUT_SCALE, h * ABOUT_SCALE, SCREEN_X - ABOUT_EDGE,
                  SCREEN_Y - ABOUT_EDGE, w, h, about_pixels, &bi, DIB_RGB_COLORS, SRCCOPY);
}

static INT_PTR CALLBACK about_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    (void)lp;
    switch (msg) {
    case WM_INITDIALOG: {
        RECT rc = { 0, 0, (SCREEN_W + 2 * ABOUT_EDGE) * ABOUT_SCALE,
                    (SCREEN_H + 2 * ABOUT_EDGE) * ABOUT_SCALE };
        AdjustWindowRectEx(&rc, (DWORD)GetWindowLongPtrA(hwnd, GWL_STYLE), FALSE,
                           (DWORD)GetWindowLongPtrA(hwnd, GWL_EXSTYLE));
        about_draw(&about_page);
        fb_cover_border(&about_page);
        fb_to_rgb(&about_page, about_pixels);
        center(hwnd, rc.right - rc.left, rc.bottom - rc.top);
        return TRUE;
    }
    case WM_ERASEBKGND:
        paint_about((HDC)wp);
        SetWindowLongPtrA(hwnd, DWLP_MSGRESULT, 1);
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wp) != IDCANCEL && LOWORD(wp) != IDOK) /* Esc and Enter */
            return FALSE;
        EndDialog(hwnd, 0);
        return TRUE;
    case WM_LBUTTONUP:
        EndDialog(hwnd, 0);
        return TRUE;
    }
    return FALSE;
}

static int check_box(int layer, int effect)
{
    static const int first[LAYER_COUNT] = {
        IDC_BACKGROUND, IDC_MAIN, IDC_TEXT, IDC_SCOPE, IDC_SHIFTER
    };
    return first[layer] + effect;
}

/* Shows what the settings say, or reads them from the check boxes. */
static void to_boxes(HWND hwnd)
{
    int i;
    for (i = 0; i < SETTINGS_EFFECTS; i++) {
        const struct SettingsEffect *e = &settings_effects[i];
        CheckDlgButton(hwnd, check_box(e->layer, e->effect),
                       settings.effects[e->layer] >> e->effect & 1);
    }
    CheckDlgButton(hwnd, IDC_BOOT_SCREEN, settings.boot_screen);
    CheckDlgButton(hwnd, IDC_ON_TOP, settings.on_top);
    CheckDlgButton(hwnd, IDC_KEEP_WINDOW, settings.keep_window);
    CheckDlgButton(hwnd, IDC_LIMIT_FLASHES, limit_flashes);
}

static void from_boxes(HWND hwnd)
{
    int i;
    for (i = 0; i < SETTINGS_EFFECTS; i++) {
        const struct SettingsEffect *e = &settings_effects[i];
        if (IsDlgButtonChecked(hwnd, check_box(e->layer, e->effect)))
            settings.effects[e->layer] |= 1u << e->effect;
        else
            settings.effects[e->layer] &= ~(1u << e->effect);
    }
    settings.boot_screen = IsDlgButtonChecked(hwnd, IDC_BOOT_SCREEN) != 0;
    settings.on_top = IsDlgButtonChecked(hwnd, IDC_ON_TOP) != 0;
    settings.keep_window = IsDlgButtonChecked(hwnd, IDC_KEEP_WINDOW) != 0;
}

static INT_PTR CALLBACK settings_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    int id = LOWORD(wp);

    (void)lp;
    if (msg == WM_INITDIALOG) {
        to_boxes(hwnd);
        return TRUE;
    }
    if (msg != WM_COMMAND)
        return FALSE;
    if (id >= IDC_BACKGROUND && id < IDC_BACKGROUND + BACKGROUNDS) {
        from_boxes(hwnd);
        EnableWindow(GetDlgItem(hwnd, IDOK), settings.effects[LAYER_BACKGROUND] != 0);
        ShowWindow(GetDlgItem(hwnd, IDC_NEEDS_BACKGROUND),
                   settings.effects[LAYER_BACKGROUND] ? SW_HIDE : SW_SHOW);
    } else if (id == IDC_ABOUT) {
        DialogBoxParamA(THIS_DLL, MAKEINTRESOURCEA(IDD_ABOUT), hwnd, about_proc, 0);
    } else if (id == IDCANCEL) {
        EndDialog(hwnd, 0);
    } else if (id == IDOK && IsWindowEnabled(GetDlgItem(hwnd, IDOK))) {
        from_boxes(hwnd);
        if (settings_save(&settings)) {
            limit_flashes = IsDlgButtonChecked(hwnd, IDC_LIMIT_FLASHES) != 0;
            EndDialog(hwnd, 1);
        } else {
            MessageBoxA(hwnd, "The settings could not be saved. Is vis_c64demo.ini in the "
                        "Plugins folder write-protected?", "C64 Demo", MB_OK | MB_ICONWARNING);
        }
    } else {
        return FALSE;
    }
    return TRUE;
}

int dialog_limits_flashes(void)
{
    return limit_flashes;
}

int dialog_settings(HWND parent)
{
    HMODULE self;

    /* If the demo ends meanwhile, Winamp may free the DLL. This keeps it loaded, because
    ** this very function still has to return, and limit_flashes must last. */
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                       (LPCSTR)&__ImageBase, &self);
    settings_load(&settings);
    return DialogBoxParamA(THIS_DLL, MAKEINTRESOURCEA(IDD_SETTINGS), parent, settings_proc, 0)
        == 1;
}
