#include "title.h"
#include "winamp_ipc.h"
#include <wchar.h>

#define TIMEOUT_MS 50

/* Letters that are not a base letter plus an accent. */
static const char *special(wchar_t c)
{
    switch (c) {
    case 0x0141: case 0x0142: return "L";  /* L with stroke */
    case 0x0110: case 0x0111: case 0x00D0: case 0x00F0: return "D";
    case 0x00D8: case 0x00F8: return "O";
    case 0x00DF: return "SS";
    case 0x00C6: case 0x00E6: return "AE";
    case 0x0152: case 0x0153: return "OE";
    case 0x00DE: case 0x00FE: return "TH";
    case 0x0131: return "I";
    case 0x2018: case 0x2019: case 0x00B4: case '`': return "'";
    case 0x201C: case 0x201D: case 0x201E: return "\"";
    case 0x2013: case 0x2014: case '~': return "-";
    case 0x2026: return "...";
    case '{': return "(";
    case '}': return ")";
    case '|': return "/";
    }
    return NULL;
}

void title_clean(const wchar_t *in, char out[TITLE_SIZE])
{
    int n = 0;

    for (; *in && n < TITLE_SIZE - 1; in++) {
        const char *s = special(*in);
        wchar_t parts[8] = {0};
        wchar_t c = *in;

        if (s) {
            for (; *s && n < TITLE_SIZE - 1; s++)
                out[n++] = *s;
            continue;
        }
        if (c >= 0x0300 && c <= 0x036F)
            continue; /* a separate accent */
        /* Splits an accented letter; the base letter comes first. */
        if (c > 127 && FoldStringW(MAP_COMPOSITE, &c, 1, parts, 8) > 0)
            c = parts[0];
        if (c >= 'a' && c <= 'z')
            c -= 'a' - 'A';
        out[n++] = c >= ' ' && c <= '_' ? (char)c : ' ';
    }
    out[n] = 0;
}

static int is_readable(const char *text)
{
    for (; *text; text++)
        if ((*text >= 'A' && *text <= 'Z') || (*text >= '0' && *text <= '9'))
            return 1;
    return 0;
}

void title_choose(const wchar_t *title, const wchar_t *file, char out[TITLE_SIZE])
{
    wchar_t name[MAX_PATH];
    const wchar_t *p, *start = file;
    wchar_t *dot;

    title_clean(title, out);
    if (is_readable(out))
        return;
    for (p = file; *p; p++)
        if (*p == '\\' || *p == '/')
            start = p + 1;
    lstrcpynW(name, start, MAX_PATH);
    dot = wcsrchr(name, '.');
    if (dot)
        *dot = 0;
    title_clean(name, out);
    if (!is_readable(out))
        out[0] = 0;
}

static int ask(HWND winamp, WPARAM param, LPARAM what, DWORD_PTR *result)
{
    return SendMessageTimeoutA(winamp, WM_WA_IPC, param, what, SMTO_ABORTIFHUNG,
                               TIMEOUT_MS, result) != 0;
}

/* The string belongs to Winamp's other thread, which may free it at any moment. */
static int copy_string(const char *from, char *to, int size)
{
    __try {
        lstrcpynA(to, from, size);
        to[size - 1] = 0;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int title_get(HWND winamp, char out[TITLE_SIZE])
{
    char raw[MAX_PATH];
    wchar_t title[MAX_PATH], file[MAX_PATH] = {0};
    DWORD_PTR index = 0, text = 0;

    if (!ask(winamp, 0, IPC_GETLISTPOS, &index)
        || !ask(winamp, index, IPC_GETPLAYLISTTITLE, &text)
        || text < 0x10000 /* NULL, or 1 for "not supported" */
        || !copy_string((const char *)text, raw, TITLE_SIZE) || !raw[0])
        return 0;
    if (!MultiByteToWideChar(CP_ACP, 0, raw, -1, title, MAX_PATH))
        return 0;
    title_clean(title, out);
    if (is_readable(out))
        return 1;
    /* Without a file name, it is as if that had no letters. */
    if (ask(winamp, index, IPC_GETPLAYLISTFILE, &text) && text >= 0x10000
        && copy_string((const char *)text, raw, MAX_PATH)
        && !MultiByteToWideChar(CP_ACP, 0, raw, -1, file, MAX_PATH))
        file[0] = 0;
    title_choose(title, file, out);
    return 1;
}
