// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	IniFile.h: ini files in GLib's GKeyFile format, the GTK app's settings.ini:
//	UTF-8, [sections] of key=value lines, booleans true and false, strings
//	with \\ \n \t \r and \s (a leading space) escaped, and lists ending each
//	item with ;
//
//	As Win32's profile functions (GetPrivateProfileString and the rest), but
//	on a file opened once: IniOpen reads it and locks it from other programs
//	opening it, the Get and Write functions read and change it in memory,
//	IniSave writes it in one step, and IniClose lets it go. Comments, blank
//	lines and keys that aren't written are kept as they are.
//
#ifndef INIFILE_INCLUDED
#define INIFILE_INCLUDED

#include <windows.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct INIFILE INIFILE;

// An empty file if there's none at path
INIFILE *IniOpen(const WCHAR *path);
BOOL     IniSave(INIFILE *ini);
void     IniClose(INIFILE *ini);

BOOL IniHasKey(const INIFILE *ini, const WCHAR *section, const WCHAR *key);
BOOL IniDeleteKey(INIFILE *ini, const WCHAR *section, const WCHAR *key);

// The default where there's no such key, or it isn't one of the kind asked for
DWORD IniGetString(const INIFILE *ini, const WCHAR *section, const WCHAR *key, const WCHAR *def, WCHAR *value,
                   DWORD size);
int   IniGetInt(const INIFILE *ini, const WCHAR *section, const WCHAR *key, int def);
BOOL  IniGetBool(const INIFILE *ini, const WCHAR *section, const WCHAR *key, BOOL def);

BOOL IniWriteString(INIFILE *ini, const WCHAR *section, const WCHAR *key, const WCHAR *value);
BOOL IniWriteInt(INIFILE *ini, const WCHAR *section, const WCHAR *key, int value);
BOOL IniWriteBool(INIFILE *ini, const WCHAR *section, const WCHAR *key, BOOL value);

// Lists: items is count strings of length characters each. Get returns how
// many it read, at most count
int  IniGetStringList(const INIFILE *ini, const WCHAR *section, const WCHAR *key, WCHAR *items, int count,
                      int length);
BOOL IniWriteStringList(INIFILE *ini, const WCHAR *section, const WCHAR *key, const WCHAR *items, int count,
                        int length);
int  IniGetIntList(const INIFILE *ini, const WCHAR *section, const WCHAR *key, int *items, int count);
BOOL IniWriteIntList(INIFILE *ini, const WCHAR *section, const WCHAR *key, const int *items, int count);

#ifdef __cplusplus
}
#endif

#endif
