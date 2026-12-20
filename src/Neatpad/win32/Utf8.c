// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		Utf8.c
//
//	PURPOSE:	Text and paths between UTF-16, as Win32 has them, and UTF-8,
//				as FileSearch (src/FileSearch) has them: paths with '/'
//				between folders
//
#define STRICT

#include <windows.h>
#include <tchar.h>
#include "Neatpad.h"

//
//	UTF-8 from UTF-16 text, in a buffer of size bytes: FALSE if it doesn't fit
//
BOOL Utf8FromText(const WCHAR *text, char *utf8, int size)
{
    if (size <= 0)
        return FALSE;

    if (WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, size, 0, 0) == 0)
    {
        utf8[0] = 0;
        return FALSE;
    }

    return TRUE;
}

//
//	UTF-16 text from UTF-8, in a buffer of cch characters: FALSE if it doesn't fit
//
BOOL TextFromUtf8(const char *utf8, WCHAR *text, int cch)
{
    if (cch <= 0)
        return FALSE;

    if (MultiByteToWideChar(CP_UTF8, 0, utf8, -1, text, cch) == 0)
    {
        text[0] = 0;
        return FALSE;
    }

    return TRUE;
}

//
//	A Windows path as FileSearch has it: UTF-8, with '/' between folders
//
BOOL Utf8FromPath(const WCHAR *path, char *utf8, int size)
{
    char *ch;

    if (!Utf8FromText(path, utf8, size))
        return FALSE;

    for (ch = utf8; *ch; ch++)
    {
        if (*ch == '\\')
            *ch = '/';
    }

    return TRUE;
}

//
//	A FileSearch path as Windows has it: UTF-16, with '\' between folders
//
BOOL PathFromUtf8(const char *utf8, WCHAR *path, int cch)
{
    WCHAR *ch;

    if (!TextFromUtf8(utf8, path, cch))
        return FALSE;

    for (ch = path; *ch; ch++)
    {
        if (*ch == '/')
            *ch = '\\';
    }

    return TRUE;
}
