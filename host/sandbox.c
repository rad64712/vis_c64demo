#include "sandbox.h"
#include <stdio.h>
#include <string.h>

/* Copies are in <temp>\c64demo_run_<process id>. */
static const char NAME[] = "vis_c64demo";
static char folder[MAX_PATH], ini[MAX_PATH];

static void delete_copy(const char *where)
{
    static const char *const types[] = { "dll", "ini" };
    char path[MAX_PATH];
    int i;

    for (i = 0; i < 2; i++) {
        snprintf(path, sizeof path, "%s\\%s.%s", where, NAME, types[i]);
        SetFileAttributesA(path, FILE_ATTRIBUTE_NORMAL);
        if (!DeleteFileA(path) && i == 0 && GetLastError() == ERROR_ACCESS_DENIED)
            return; /* still loaded by another run */
    }
    RemoveDirectoryA(where); /* only if nothing else is in it */
}

static void delete_leftovers(const char *temp)
{
    char pattern[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATAA found;
    HANDLE search;

    snprintf(pattern, sizeof pattern, "%sc64demo_run_*", temp);
    search = FindFirstFileA(pattern, &found);
    if (search == INVALID_HANDLE_VALUE)
        return;
    do {
        unsigned id = 0;
        HANDLE process;
        if (sscanf(found.cFileName, "c64demo_run_%u", &id) != 1)
            continue;
        process = OpenProcess(SYNCHRONIZE, FALSE, id);
        if (process) { /* that run may be about to load its copy */
            CloseHandle(process);
            continue;
        }
        snprintf(path, sizeof path, "%s%s", temp, found.cFileName);
        delete_copy(path);
    } while (FindNextFileA(search, &found));
    FindClose(search);
}

int sandbox_enter(char dll[MAX_PATH])
{
    char temp[MAX_PATH], copy[MAX_PATH];
    DWORD length = GetTempPathA(sizeof temp, temp);

    if (!length || length > MAX_PATH - 60)
        return 0;
    delete_leftovers(temp);
    snprintf(folder, sizeof folder, "%sc64demo_run_%lu", temp, GetCurrentProcessId());
    delete_copy(folder); /* from an earlier process with the same number */
    if (!CreateDirectoryA(folder, NULL) && GetLastError() != ERROR_ALREADY_EXISTS)
        return 0;
    snprintf(copy, sizeof copy, "%s\\%s.dll", folder, NAME);
    snprintf(ini, sizeof ini, "%s\\%s.ini", folder, NAME);
    if (!CopyFileA(dll, copy, FALSE))
        return 0;
    strcpy(dll, copy);
    return 1;
}

const char *sandbox_ini(void)
{
    return ini;
}

void sandbox_leave(void)
{
    if (folder[0])
        delete_copy(folder);
}
