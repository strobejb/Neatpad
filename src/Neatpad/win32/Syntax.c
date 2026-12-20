// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		Syntax.c
//
//	PURPOSE:	The syntax definitions the TextView colours by: the user's own,
//				from %APPDATA%\catch22\neatpad\syntax, then the built-in ones
//				(src/TextView/syntax, RCDATA from syntax.rc), but those a user's
//				file of the same name replaces
//
#define STRICT

#include <windows.h>
#include <shlobj.h>
#include <tchar.h>
#include <stdlib.h>
#include "../../TextView/TextView.h"
#include "Neatpad.h"
#include "resource.h"

// a user's definition longer than this isn't read
#define MAX_SYNTAX_FILE (1024 * 1024)

// the most of the user's own definitions read
#define MAX_USER_SYNTAX 256

// The built-in definitions, in the order they're tried, and their file names
static const struct
{
    UINT         id;
    const TCHAR *file;
} g_builtinSyntax[] = {
    {IDR_SYNTAX_C, _T("c.syntax")},
    {IDR_SYNTAX_LOG, _T("log.syntax")},
    {IDR_SYNTAX_MARKDOWN, _T("markdown.syntax")},
    {IDR_SYNTAX_JAVA, _T("java.syntax")},
    {IDR_SYNTAX_JAVASCRIPT, _T("javascript.syntax")},
    {IDR_SYNTAX_HTML, _T("html.syntax")},
    {IDR_SYNTAX_CSS, _T("css.syntax")},
    {IDR_SYNTAX_INI, _T("ini.syntax")},
    {IDR_SYNTAX_TOML, _T("toml.syntax")},
    {IDR_SYNTAX_YAML, _T("yaml.syntax")},
    {IDR_SYNTAX_JSON, _T("json.syntax")},
    {IDR_SYNTAX_TYPESCRIPT, _T("typescript.syntax")},
    {IDR_SYNTAX_WAT, _T("wat.syntax")},
    {IDR_SYNTAX_RUST, _T("rust.syntax")},
    {IDR_SYNTAX_PYTHON, _T("python.syntax")},
    {IDR_SYNTAX_SHELL, _T("shell.syntax")},
    {IDR_SYNTAX_STRATA, _T("strata.syntax")},
    {IDR_SYNTAX_CSHARP, _T("csharp.syntax")},
    {IDR_SYNTAX_DIFF, _T("diff.syntax")},
    {IDR_SYNTAX_CMAKE, _T("cmake.syntax")},
    {IDR_SYNTAX_MAKEFILE, _T("makefile.syntax")},
    {IDR_SYNTAX_GITIGNORE, _T("gitignore.syntax")},
    {IDR_SYNTAX_ASM, _T("asm.syntax")},
    {IDR_SYNTAX_SQL, _T("sql.syntax")},
    {IDR_SYNTAX_DOCKERFILE, _T("dockerfile.syntax")},
    {IDR_SYNTAX_GO, _T("go.syntax")},
    {IDR_SYNTAX_LUA, _T("lua.syntax")},
    {IDR_SYNTAX_PLANTUML, _T("plantuml.syntax")},
    {IDR_SYNTAX_MERMAID, _T("mermaid.syntax")},
};

// The user's definitions read: each one's file name and text
typedef struct
{
    TCHAR file[MAX_PATH];
    char *text;
} USERSYNTAX;

static int CompareFileNames(const void *a, const void *b)
{
    return lstrcmpi(((const USERSYNTAX *)a)->file, ((const USERSYNTAX *)b)->file);
}

// A copy of some text, with a NUL after it: free() it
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

// A built-in definition's text: free() it
static char *ResourceSyntax(UINT id)
{
    HMODULE module   = GetModuleHandle(0);
    HRSRC   resource = FindResource(module, MAKEINTRESOURCE(id), RT_RCDATA);
    DWORD   size     = resource ? SizeofResource(module, resource) : 0;
    HGLOBAL data     = size ? LoadResource(module, resource) : 0;
    char   *text     = data ? (char *)LockResource(data) : 0;

    return text ? CopyText(text, size) : 0;
}

// A file's text, without a UTF-8 byte-order mark: free() it
static char *FileSyntax(const TCHAR *path)
{
    HANDLE hFile = CreateFile(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, 0, 0);
    DWORD  size;
    DWORD  read = 0;
    char  *text = 0;

    if (hFile == INVALID_HANDLE_VALUE)
        return 0;

    size = GetFileSize(hFile, 0);

    if (size != INVALID_FILE_SIZE && size <= MAX_SYNTAX_FILE)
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

//
//	The user's own definitions, in name order. One with a mistake is left out,
//	with what's wrong in the debugger's output. Returns how many it read.
//
static int LoadUserSyntax(HWND hwndTextView, USERSYNTAX *found)
{
    TCHAR           folder[MAX_PATH];
    TCHAR           path[MAX_PATH];
    TCHAR           error[TV_MAX_SYNTAX_ERROR];
    TCHAR           message[MAX_PATH + TV_MAX_SYNTAX_ERROR + 8];
    WIN32_FIND_DATA fd;
    HANDLE          hFind;
    int             count = 0;
    int             kept  = 0;
    int             i;

    if (FAILED(SHGetFolderPath(0, CSIDL_APPDATA, 0, 0, folder)))
        return 0;

    if (lstrlen(folder) + 40 >= MAX_PATH)
        return 0;

    lstrcat(folder, _T("\\catch22\\neatpad\\syntax"));
    wsprintf(path, _T("%s\\*.syntax"), folder);

    hFind = FindFirstFile(path, &fd);

    if (hFind == INVALID_HANDLE_VALUE)
        return 0;

    do
    {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 && count < MAX_USER_SYNTAX)
        {
            lstrcpyn(found[count].file, fd.cFileName, MAX_PATH);
            found[count].text = 0;
            count++;
        }
    } while (FindNextFile(hFind, &fd));

    FindClose(hFind);

    qsort(found, count, sizeof(found[0]), CompareFileNames);

    for (i = 0; i < count; i++)
    {
        char *text;

        if (lstrlen(folder) + lstrlen(found[i].file) + 2 > MAX_PATH)
            continue;

        wsprintf(path, _T("%s\\%s"), folder, found[i].file);
        text = FileSyntax(path);

        if (text && TextView_CheckSyntax(hwndTextView, text, error))
        {
            found[kept]      = found[i];
            found[kept].text = text;
            kept++;
        }
        else
        {
            if (text)
            {
                wsprintf(message, _T("%s:%s\n"), path, error);
                OutputDebugString(message);
            }

            free(text);
        }
    }

    return kept;
}

// Whether the user has a definition of this file name
static BOOL UserHasSyntax(const USERSYNTAX *user, int count, const TCHAR *file)
{
    int i;

    for (i = 0; i < count; i++)
    {
        if (lstrcmpi(user[i].file, file) == 0)
            return TRUE;
    }

    return FALSE;
}

//
//	Give the TextView its syntax definitions, in the order they're tried: the
//	user's own, then the built-in ones they don't replace
//
void LoadSyntaxDefinitions(HWND hwndTextView)
{
    static USERSYNTAX user[MAX_USER_SYNTAX];
    char             *texts[MAX_USER_SYNTAX + ARRAYSIZE(g_builtinSyntax)];
    int               userCount = LoadUserSyntax(hwndTextView, user);
    int               count     = 0;
    int               i;

    for (i = 0; i < userCount; i++)
        texts[count++] = user[i].text;

    for (i = 0; i < ARRAYSIZE(g_builtinSyntax); i++)
    {
        if (!UserHasSyntax(user, userCount, g_builtinSyntax[i].file))
        {
            char *text = ResourceSyntax(g_builtinSyntax[i].id);

            if (text)
                texts[count++] = text;
        }
    }

    TextView_SetSyntaxDefinitions(hwndTextView, texts, count);

    for (i = 0; i < count; i++)
        free(texts[i]);
}
