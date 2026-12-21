// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		IniFile.c
//
//	PURPOSE:	Ini files in GLib's GKeyFile format, so the Win32 app's
//				settings.ini is the GTK app's (IniFile.h). The file is kept as
//				its lines: a key written replaces its own line, or goes at the
//				end of its section, and everything else stays as it was.
//
#define STRICT

#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "IniFile.h"

#pragma comment(lib, "shell32.lib")

struct INIFILE
{
    char **lines;
    int    count;
    int    capacity;
    WCHAR  path[MAX_PATH];
    HANDLE hLock;
};

static char *CopyText(const char *text, size_t length)
{
    char *copy = (char *)malloc(length + 1);

    memcpy(copy, text, length);
    copy[length] = 0;
    return copy;
}

static void InsertLine(INIFILE *ini, int at, char *line)
{
    if (ini->count == ini->capacity)
    {
        ini->capacity = ini->capacity ? ini->capacity * 2 : 32;
        ini->lines    = (char **)realloc(ini->lines, ini->capacity * sizeof(char *));
    }

    memmove(ini->lines + at + 1, ini->lines + at, (ini->count - at) * sizeof(char *));
    ini->lines[at] = line;
    ini->count++;
}

static INIFILE *Parse(const char *text, size_t length)
{
    INIFILE *ini   = (INIFILE *)calloc(1, sizeof(INIFILE));
    size_t   start = 0;
    size_t   i;

    // a UTF-8 byte-order mark isn't GKeyFile's, but Notepad may add one
    if (length >= 3 && memcmp(text, "\xEF\xBB\xBF", 3) == 0)
        start = 3;

    for (i = start; i <= length; i++)
    {
        if (i == length || text[i] == '\n')
        {
            size_t end = i;

            if (end > start && text[end - 1] == '\r')
                end--;

            // no line after the last line break
            if (i < length || end > start)
                InsertLine(ini, ini->count, CopyText(text + start, end - start));

            start = i + 1;
        }
    }

    return ini;
}

static char *Format(const INIFILE *ini, size_t *length)
{
    size_t total = 0;
    char  *text;
    char  *p;
    int    i;

    for (i = 0; i < ini->count; i++)
        total += strlen(ini->lines[i]) + 1;

    text = p = (char *)malloc(total + 1);

    for (i = 0; i < ini->count; i++)
    {
        size_t n = strlen(ini->lines[i]);

        memcpy(p, ini->lines[i], n);
        p    += n;
        *p++  = '\n';
    }

    *p = 0;

    if (length)
        *length = total;

    return text;
}

//
//	Lines: a group's header is [name], a key's line is key=value (GKeyFile
//	allows spaces round the =), and # starts a comment
//
static BOOL IsGroup(const char *line, const char *group)
{
    size_t n = strlen(group);

    return line[0] == '[' && strncmp(line + 1, group, n) == 0 && line[n + 1] == ']';
}

// The value of a key's line, or NULL if it's another line
static const char *KeyValue(const char *line, const char *key)
{
    size_t n = strlen(key);

    while (*line == ' ' || *line == '\t')
        line++;

    if (strncmp(line, key, n) != 0)
        return 0;

    line += n;

    while (*line == ' ' || *line == '\t')
        line++;

    if (*line != '=')
        return 0;

    line++;

    while (*line == ' ' || *line == '\t')
        line++;

    return line;
}

// The line a key is on, or -1; after is where a new key in its group goes, or
// -1 if there's no such group
static int FindKey(const INIFILE *ini, const char *group, const char *key, int *after)
{
    BOOL inGroup = FALSE;
    int  i;

    if (after)
        *after = -1;

    for (i = 0; i < ini->count; i++)
    {
        const char *line = ini->lines[i];

        if (line[0] == '[')
        {
            inGroup = IsGroup(line, group);

            if (inGroup && after)
                *after = i + 1;
        }
        else if (inGroup)
        {
            if (KeyValue(line, key))
                return i;

            // after the group's last key or comment, not its trailing blank lines
            if (after && line[0])
                *after = i + 1;
        }
    }

    return -1;
}

static const char *GetRaw(const INIFILE *ini, const char *group, const char *key)
{
    int i = FindKey(ini, group, key, 0);

    return i < 0 ? 0 : KeyValue(ini->lines[i], key);
}

static void SetRaw(INIFILE *ini, const char *group, const char *key, const char *value)
{
    size_t length = strlen(key) + 1 + strlen(value);
    char  *line   = (char *)malloc(length + 1);
    int    after;
    int    i;

    strcpy_s(line, length + 1, key);
    strcat_s(line, length + 1, "=");
    strcat_s(line, length + 1, value);

    i = FindKey(ini, group, key, &after);

    if (i >= 0)
    {
        free(ini->lines[i]);
        ini->lines[i] = line;
        return;
    }

    if (after < 0)
    {
        char *header = (char *)malloc(strlen(group) + 3);

        if (ini->count > 0 && ini->lines[ini->count - 1][0])
            InsertLine(ini, ini->count, CopyText("", 0));

        strcpy_s(header, strlen(group) + 3, "[");
        strcat_s(header, strlen(group) + 3, group);
        strcat_s(header, strlen(group) + 3, "]");
        InsertLine(ini, ini->count, header);
        after = ini->count;
    }

    InsertLine(ini, after, line);
}

//
//	Escaping, as GKeyFile's: a backslash before \ n t r s, and before the
//	list separator in a list's items
//
static char *EscapeValue(const WCHAR *value, BOOL list)
{
    int   n    = WideCharToMultiByte(CP_UTF8, 0, value, -1, 0, 0, 0, 0);
    char *utf8 = (char *)malloc(n);
    char *out  = (char *)malloc(n * 2 + 1);
    char *p    = out;
    int   i;

    WideCharToMultiByte(CP_UTF8, 0, value, -1, utf8, n, 0, 0);

    for (i = 0; utf8[i]; i++)
    {
        char c = utf8[i];

        if (c == ' ' && i == 0)
            *p++ = '\\', *p++ = 's';
        else if (c == '\\')
            *p++ = '\\', *p++ = '\\';
        else if (c == '\n')
            *p++ = '\\', *p++ = 'n';
        else if (c == '\t')
            *p++ = '\\', *p++ = 't';
        else if (c == '\r')
            *p++ = '\\', *p++ = 'r';
        else if (c == ';' && list)
            *p++ = '\\', *p++ = ';';
        else
            *p++ = c;
    }

    *p = 0;
    free(utf8);
    return out;
}

// One value from text, up to its end or, in a list, an unescaped ;. Returns
// where it stopped
static const char *Unescape(const char *text, BOOL list, WCHAR *value, int length)
{
    char *utf8 = (char *)malloc(strlen(text) + 1);
    char *p    = utf8;

    for (; *text && !(list && *text == ';'); text++)
    {
        if (*text == '\\' && text[1])
        {
            text++;

            switch (*text)
            {
            case 's':
                *p++ = ' ';
                break;

            case 'n':
                *p++ = '\n';
                break;

            case 't':
                *p++ = '\t';
                break;

            case 'r':
                *p++ = '\r';
                break;

            default:
                *p++ = *text;
                break;
            }
        }
        else
        {
            *p++ = *text;
        }
    }

    *p = 0;

    if (length > 0)
    {
        value[0] = 0;

        if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, value, length))
            value[length - 1] = 0;
    }

    free(utf8);
    return text;
}

// A section's or a key's name, in UTF-8 as the file has it
#define NAME_MAX 128

static const char *Name(const WCHAR *name, char *utf8)
{
    if (!WideCharToMultiByte(CP_UTF8, 0, name, -1, utf8, NAME_MAX, 0, 0))
        utf8[0] = 0;

    return utf8;
}

static const char *Lookup(const INIFILE *ini, const WCHAR *section, const WCHAR *key)
{
    char s[NAME_MAX];
    char k[NAME_MAX];

    return GetRaw(ini, Name(section, s), Name(key, k));
}

static BOOL Write(INIFILE *ini, const WCHAR *section, const WCHAR *key, const char *value)
{
    char s[NAME_MAX];
    char k[NAME_MAX];

    SetRaw(ini, Name(section, s), Name(key, k), value);
    return TRUE;
}

BOOL IniHasKey(const INIFILE *ini, const WCHAR *section, const WCHAR *key)
{
    return Lookup(ini, section, key) != 0;
}

BOOL IniDeleteKey(INIFILE *ini, const WCHAR *section, const WCHAR *key)
{
    char s[NAME_MAX];
    char k[NAME_MAX];
    int  i = FindKey(ini, Name(section, s), Name(key, k), 0);

    if (i < 0)
        return FALSE;

    free(ini->lines[i]);
    memmove(ini->lines + i, ini->lines + i + 1, (ini->count - i - 1) * sizeof(char *));
    ini->count--;
    return TRUE;
}

DWORD IniGetString(const INIFILE *ini, const WCHAR *section, const WCHAR *key, const WCHAR *def, WCHAR *value,
                   DWORD size)
{
    const char *raw = Lookup(ini, section, key);

    if (size == 0)
        return 0;

    if (raw)
        Unescape(raw, FALSE, value, size);
    else
        lstrcpynW(value, def ? def : L"", size);

    return lstrlenW(value);
}

BOOL IniWriteString(INIFILE *ini, const WCHAR *section, const WCHAR *key, const WCHAR *value)
{
    char *escaped = EscapeValue(value, FALSE);

    Write(ini, section, key, escaped);
    free(escaped);
    return TRUE;
}

int IniGetInt(const INIFILE *ini, const WCHAR *section, const WCHAR *key, int def)
{
    const char *raw = Lookup(ini, section, key);
    char       *end;
    long        n;

    if (!raw || !*raw)
        return def;

    n = strtol(raw, &end, 10);
    return (*end && *end != ' ') ? def : (int)n;
}

BOOL IniWriteInt(INIFILE *ini, const WCHAR *section, const WCHAR *key, int value)
{
    char text[16];

    _itoa_s(value, text, sizeof(text), 10);
    return Write(ini, section, key, text);
}

BOOL IniGetBool(const INIFILE *ini, const WCHAR *section, const WCHAR *key, BOOL def)
{
    const char *raw = Lookup(ini, section, key);

    if (!raw)
        return def;

    if (strncmp(raw, "true", 4) == 0 || strcmp(raw, "1") == 0)
        return TRUE;

    if (strncmp(raw, "false", 5) == 0 || strcmp(raw, "0") == 0)
        return FALSE;

    return def;
}

BOOL IniWriteBool(INIFILE *ini, const WCHAR *section, const WCHAR *key, BOOL value)
{
    return Write(ini, section, key, value ? "true" : "false");
}

int IniGetStringList(const INIFILE *ini, const WCHAR *section, const WCHAR *key, WCHAR *items, int count, int length)
{
    const char *raw = Lookup(ini, section, key);
    int         n   = 0;

    while (raw && *raw && n < count)
    {
        raw = Unescape(raw, TRUE, items + n * length, length);
        n++;

        if (*raw == ';')
            raw++;
    }

    return n;
}

BOOL IniWriteStringList(INIFILE *ini, const WCHAR *section, const WCHAR *key, const WCHAR *items, int count, int length)
{
    size_t total = 1;
    char  *text  = (char *)malloc(total);
    int    i;

    text[0] = 0;

    for (i = 0; i < count; i++)
    {
        char *escaped = EscapeValue(items + i * length, TRUE);

        total += strlen(escaped) + 1;
        text   = (char *)realloc(text, total);
        strcat_s(text, total, escaped);
        strcat_s(text, total, ";");
        free(escaped);
    }

    Write(ini, section, key, text);
    free(text);
    return TRUE;
}

int IniGetIntList(const INIFILE *ini, const WCHAR *section, const WCHAR *key, int *items, int count)
{
    const char *raw = Lookup(ini, section, key);
    int         n   = 0;

    while (raw && *raw && n < count)
    {
        char *end;

        items[n] = (int)strtol(raw, &end, 10);

        if (end == raw)
            break;

        n++;
        raw = end;

        while (*raw == ' ')
            raw++;

        if (*raw != ';')
            break;

        raw++;
    }

    return n;
}

BOOL IniWriteIntList(INIFILE *ini, const WCHAR *section, const WCHAR *key, const int *items, int count)
{
    char *text = (char *)malloc(count * 13 + 1);
    char *p    = text;
    int   i;

    *p = 0;

    for (i = 0; i < count; i++)
    {
        _itoa_s(items[i], p, 13, 10);
        p    += strlen(p);
        *p++  = ';';
        *p    = 0;
    }

    Write(ini, section, key, text);
    free(text);
    return TRUE;
}

//
//	The file: read as it opens, under a lock (a mutex named for the file) that
//	the close releases, so that two programs read, change and save it in turn
//
INIFILE *IniOpen(const WCHAR *path)
{
    INIFILE *ini;
    WCHAR    name[MAX_PATH + 16];
    HANDLE   hFile;
    int      i;

    // a mutex's name can't hold a backslash after its namespace
    _snwprintf_s(name, ARRAYSIZE(name), _TRUNCATE, L"Local\\IniFile:%s", path);

    for (i = 6; name[i]; i++)
    {
        if (name[i] == '\\')
            name[i] = '/';
        else
            name[i] = (WCHAR)CharLowerW((LPWSTR)(UINT_PTR)name[i]);
    }

    {
        HANDLE hLock = CreateMutexW(0, FALSE, name);

        if (hLock)
            WaitForSingleObject(hLock, 5000);

        hFile = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0,
                            OPEN_EXISTING, 0, 0);

        if (hFile != INVALID_HANDLE_VALUE)
        {
            DWORD size = GetFileSize(hFile, 0);
            DWORD read = 0;
            char *text = (char *)malloc(size == INVALID_FILE_SIZE ? 1 : size + 1);

            if (size != INVALID_FILE_SIZE)
                ReadFile(hFile, text, size, &read, 0);

            CloseHandle(hFile);
            ini = Parse(text, read);
            free(text);
        }
        else
        {
            ini = (INIFILE *)calloc(1, sizeof(INIFILE));
        }

        ini->hLock = hLock;
    }

    lstrcpynW(ini->path, path, MAX_PATH);
    return ini;
}

// Written beside the file, then moved over it, so it's never half written.
// The file's folder is made if it isn't there
BOOL IniSave(INIFILE *ini)
{
    WCHAR  temp[MAX_PATH + 32];
    WCHAR  folder[MAX_PATH];
    WCHAR *slash;
    size_t length;
    char  *text;
    DWORD  written;
    HANDLE hFile;
    BOOL   ok;

    lstrcpynW(folder, ini->path, MAX_PATH);
    slash = wcsrchr(folder, '\\');

    if (slash)
    {
        *slash = 0;
        SHCreateDirectoryExW(0, folder, 0);
    }

    _snwprintf_s(temp, ARRAYSIZE(temp), _TRUNCATE, L"%s.%lu.tmp", ini->path, GetCurrentProcessId());
    hFile = CreateFileW(temp, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);

    if (hFile == INVALID_HANDLE_VALUE)
        return FALSE;

    text = Format(ini, &length);
    ok   = WriteFile(hFile, text, (DWORD)length, &written, 0) && written == length && FlushFileBuffers(hFile);
    CloseHandle(hFile);
    free(text);

    if (ok)
        ok = MoveFileExW(temp, ini->path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);

    if (!ok)
        DeleteFileW(temp);

    return ok;
}

void IniClose(INIFILE *ini)
{
    int i;

    if (!ini)
        return;

    for (i = 0; i < ini->count; i++)
        free(ini->lines[i]);

    if (ini->hLock)
    {
        ReleaseMutex(ini->hLock);
        CloseHandle(ini->hLock);
    }

    free(ini->lines);
    free(ini);
}
