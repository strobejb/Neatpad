// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		Palettes.c
//
//	PURPOSE:	The palettes to choose from, as the GTK app's palette.c lists
//				them: the user's .palette files, from
//				%APPDATA%\Catch22\neatpad\palettes, then the built-in ones
//				(src/TextView/palettes, PALETTE resources from syntax.rc, named
//				by their file names), but those a user's file of the same name
//				replaces. Each is named by its [palette] name=, and follows the
//				light and dark styles if it has [dark] colours.
//
#define STRICT

#include <windows.h>
#include <tchar.h>
#include <stdlib.h>
#include "Neatpad.h"
#include "Palettes.h"

// a user's palette longer than this isn't read
#define MAX_PALETTE_FILE (256 * 1024)

static PALETTEINFO g_palettes[PALETTE_LIST_MAX];
static int         g_nPalettes;
static BOOL        g_fLoaded;

// A copy of some text, ended: free() it
static char *CopyText(const char *text, DWORD length)
{
    char *copy = malloc(length + 1);

    if (copy)
    {
        memcpy(copy, text, length);
        copy[length] = 0;
    }

    return copy;
}

// A built-in palette's text, by its resource's name: free() it
static char *ResourcePalette(const TCHAR *id)
{
    HMODULE module = GetModuleHandle(0);
    TCHAR   name[PALETTE_ID_MAX];
    HRSRC   resource;
    DWORD   size;
    HGLOBAL data;
    char   *text;

    // resource names are kept in capitals
    lstrcpyn(name, id, PALETTE_ID_MAX);
    CharUpper(name);

    resource = FindResource(module, name, _T("PALETTE"));
    size     = resource ? SizeofResource(module, resource) : 0;
    data     = size ? LoadResource(module, resource) : 0;
    text     = data ? (char *)LockResource(data) : 0;

    return text ? CopyText(text, size) : 0;
}

// A file's text, without a UTF-8 byte-order mark: free() it
static char *FilePalette(const TCHAR *path)
{
    HANDLE hFile = CreateFile(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
    DWORD  size;
    DWORD  read = 0;
    char  *text = 0;

    if (hFile == INVALID_HANDLE_VALUE)
        return 0;

    size = GetFileSize(hFile, 0);

    if (size != INVALID_FILE_SIZE && size <= MAX_PALETTE_FILE)
        text = malloc(size + 1);

    if (text && ReadFile(hFile, text, size, &read, 0))
    {
        text[read] = 0;

        if (read >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0)
            memmove(text, text + 3, read - 2);
    }
    else
    {
        free(text);
        text = 0;
    }

    CloseHandle(hFile);
    return text;
}

// A user's palette file's path, in the user's palettes folder
static BOOL UserPalettePath(const TCHAR *id, TCHAR *path)
{
    // an id is a file name, not a path
    if (id[0] == 0 || _tcspbrk(id, _T("\\/:")) != 0)
        return FALSE;

    if (!AppDataFolder(path, _T("palettes"), FALSE) || lstrlen(path) + lstrlen(id) + 10 >= MAX_PATH)
        return FALSE;

    lstrcat(path, _T("\\"));
    lstrcat(path, id);
    lstrcat(path, _T(".palette"));
    return TRUE;
}

char *PaletteText(const TCHAR *id)
{
    TCHAR path[MAX_PATH];
    char *text = UserPalettePath(id, path) ? FilePalette(path) : 0;

    return text ? text : ResourcePalette(id);
}

// A line of text, without spaces round it: its start and end
static void TrimLine(const char **start, const char **end)
{
    while (*start < *end && (**start == ' ' || **start == '\t'))
        (*start)++;

    while (*end > *start && ((*end)[-1] == ' ' || (*end)[-1] == '\t' || (*end)[-1] == '\r'))
        (*end)--;
}

// What the list shows of a palette: its [palette] name=, and whether it has
// [dark] colours
static void ReadInfo(const char *text, PALETTEINFO *info)
{
    BOOL palette = FALSE;

    info->name[0] = 0;
    info->styles  = FALSE;

    while (*text)
    {
        const char *next  = strchr(text, '\n');
        const char *start = text;
        const char *end   = next ? next : text + strlen(text);
        const char *equals;

        TrimLine(&start, &end);

        if (end - start >= 2 && start[0] == '[' && end[-1] == ']')
        {
            palette = end - start == 9 && memcmp(start, "[palette]", 9) == 0;

            if (end - start == 6 && memcmp(start, "[dark]", 6) == 0)
                info->styles = TRUE;
        }
        else if (palette && end - start > 5 && memcmp(start, "name", 4) == 0 &&
                 (equals = memchr(start, '=', end - start)) != 0)
        {
            const char *key_end = equals;
            const char *value   = equals + 1;

            TrimLine(&start, &key_end);
            TrimLine(&value, &end);

            if (key_end - start == 4 && end > value)
            {
                int length = MultiByteToWideChar(CP_UTF8, 0, value, (int)(end - value), info->name,
                                                 PALETTE_ID_MAX - 1);

                info->name[length] = 0;
            }
        }

        if (next == 0)
            break;

        text = next + 1;
    }
}

const PALETTEINFO *PaletteFind(const TCHAR *id)
{
    int i;
    int count = PaletteCount();

    for (i = 0; i < count; i++)
    {
        if (lstrcmpi(g_palettes[i].id, id) == 0)
            return &g_palettes[i];
    }

    return 0;
}

// A palette listed, once, if it has a name: the user's file comes first, so
// it's listed in place of a built-in one
static void AddPalette(const TCHAR *id, const char *text)
{
    PALETTEINFO *info = &g_palettes[g_nPalettes];
    int          i;

    if (text == 0 || g_nPalettes >= PALETTE_LIST_MAX || lstrlen(id) >= PALETTE_ID_MAX)
        return;

    for (i = 0; i < g_nPalettes; i++)
    {
        if (lstrcmpi(g_palettes[i].id, id) == 0)
            return;
    }

    lstrcpyn(info->id, id, PALETTE_ID_MAX);
    CharLower(info->id);
    ReadInfo(text, info);

    if (info->name[0])
        g_nPalettes++;
}

static void AddUserPalettes(void)
{
    TCHAR           folder[MAX_PATH];
    TCHAR           path[MAX_PATH];
    WIN32_FIND_DATA found;
    HANDLE          hFind;

    if (!AppDataFolder(folder, _T("palettes"), FALSE) || lstrlen(folder) + 12 >= MAX_PATH)
        return;

    wsprintf(path, _T("%s\\*.palette"), folder);
    hFind = FindFirstFile(path, &found);

    if (hFind == INVALID_HANDLE_VALUE)
        return;

    do
    {
        TCHAR *dot = _tcsrchr(found.cFileName, '.');
        char  *text;

        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || dot == 0 || lstrcmpi(dot, _T(".palette")) != 0 ||
            lstrlen(folder) + lstrlen(found.cFileName) + 2 >= MAX_PATH)
            continue;

        wsprintf(path, _T("%s\\%s"), folder, found.cFileName);
        text = FilePalette(path);
        *dot = 0;
        AddPalette(found.cFileName, text);
        free(text);
    } while (FindNextFile(hFind, &found));

    FindClose(hFind);
}

static BOOL CALLBACK AddBuiltInPalette(HMODULE module, LPCTSTR type, LPTSTR name, LONG_PTR param)
{
    (void)module;
    (void)type;
    (void)param;

    if (!IS_INTRESOURCE(name))
    {
        char *text = ResourcePalette(name);

        AddPalette(name, text);
        free(text);
    }

    return TRUE;
}

// Adwaita first, then by name
static int ByName(const void *a, const void *b)
{
    const PALETTEINFO *x = a;
    const PALETTEINFO *y = b;
    BOOL               xd = lstrcmpi(x->id, PALETTE_DEFAULT) == 0;
    BOOL               yd = lstrcmpi(y->id, PALETTE_DEFAULT) == 0;

    if (xd != yd)
        return xd ? -1 : 1;

    return lstrcmpi(x->name, y->name);
}

int LoadPalettes(void)
{
    g_nPalettes = 0;
    g_fLoaded   = TRUE;

    AddUserPalettes();
    EnumResourceNames(GetModuleHandle(0), _T("PALETTE"), AddBuiltInPalette, 0);
    qsort(g_palettes, g_nPalettes, sizeof(g_palettes[0]), ByName);
    return g_nPalettes;
}

int PaletteCount(void)
{
    return g_fLoaded ? g_nPalettes : LoadPalettes();
}

const PALETTEINFO *PaletteAt(int i)
{
    return i >= 0 && i < PaletteCount() ? &g_palettes[i] : 0;
}

const TCHAR *PaletteShown(const TCHAR *id)
{
    const PALETTEINFO *info;

    if (lstrcmpi(id, PALETTE_CUSTOM) == 0 && g_fHasCustomPalette)
        return PALETTE_CUSTOM;

    info = PaletteFind(id);
    return info ? info->id : PALETTE_DEFAULT;
}

BOOL PaletteHasStyles(const TCHAR *id)
{
    const PALETTEINFO *info;

    if (lstrcmpi(id, PALETTE_CUSTOM) == 0 && g_fHasCustomPalette)
        return FALSE;

    info = PaletteFind(PaletteShown(id));
    return info ? info->styles : TRUE;
}
