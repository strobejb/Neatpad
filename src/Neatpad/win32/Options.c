// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	Neatpad
//	Options.c
//
//	www.catch22.net
//

#define STRICT

#include <windows.h>
#include <tchar.h>
#include <commctrl.h>
#include <shellapi.h>
#include <shlobj.h>
#include "resource.h"
#include "Neatpad.h"
#include "IniFile.h"
#include "chrome/Chrome.h"
#include "../../TextView/TextView.h"

#pragma comment(lib, "comctl32.lib")

#define CONTEXT_APP_LOC _T("Software\\Classes\\*\\shell\\Open with Neatpad")
#define CONTEXT_CMD_LOC CONTEXT_APP_LOC _T("\\command")

INT_PTR CALLBACK AppearanceOptionsDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
INT_PTR CALLBACK MiscOptionsDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
INT_PTR CALLBACK DisplayOptionsDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

static LONG  g_nFontSize;
static BOOL  g_fFontBold;
static BOOL  g_fFontItalic;
static TCHAR g_szFontName[LF_FACESIZE];
static LONG  g_nLineSpacing;
static LONG  g_nAppearanceStyle;
static LONG  g_nPalette;

BOOL  g_fLineNumbers;
BOOL  g_fLongLines;
BOOL  g_fSelMargin;
BOOL  g_fChangeIndicators;
BOOL  g_fHighlightChanges;
BOOL  g_fSaveOnExit;
int	  g_nLongLineLimit;
BOOL  g_nHLCurLine;
BOOL  g_fShowLineEndings;
BOOL  g_fShowStatusbar;
BOOL  g_fSearchMatchCase;
BOOL  g_fSearchWholeWord;
LONG  g_nFilterContext = 2;
LONG  g_nTabWidth      = 4;

// the folder panel: its folder, its width, whether it's shown, and hidden files in it
TCHAR g_szSidebarFolder[MAX_PATH];
LONG  g_nSidebarWidth = 240;
BOOL  g_fSidebarShown;
BOOL  g_fSidebarHidden;

// Remember Last Folder: a plain start shows the folder last shown. Only a
// plain start's window, or a file's, keeps its folder for it (not a new
// window's), and only once it has had one
BOOL  g_fRememberFolder;
BOOL  g_fSidebarKept;
BOOL  g_fSidebarUsed;
BOOL  g_fInsertSpaces  = TRUE;
BOOL  g_fAutoIndent    = TRUE;
LONG  g_nInMemoryLimit;

BOOL g_fHasCustomPalette;
static COLORREF g_legacyColours[TXC_MAX_COLOURS];

#define MAX_RECENT_FILES (IDM_RECENT_LAST - IDM_RECENT_FIRST + 1)

TCHAR g_szRecentFiles[MAX_RECENT_FILES][MAX_PATH];

// the folders last opened in the folder panel, newest first, above the files
#define MAX_RECENT_FOLDERS (IDM_RECENTFOLDER_LAST - IDM_RECENTFOLDER_FIRST + 1)

TCHAR g_szRecentFolders[MAX_RECENT_FOLDERS][MAX_PATH];

//
//	The settings file, %APPDATA%\catch22\neatpad\settings.ini, as the GTK
//	app's ~/.config/catch22/neatpad/settings.ini (IniFile.c), in its [editor]
//	section, with its keys where the GTK app has the setting. Each setting keeps
//	its name here, and this table gives its key and how its value is written.
//
enum
{
    KEY_INT,
    KEY_BOOL,
    KEY_STRING,
    KEY_STYLE,   // GTK's names for the style, by STYLE_*
    KEY_PALETTE, // the palettes' file names, by PALETTE_*
    KEY_COLOUR,  // #rrggbb, or a number for a system colour
    KEY_FONT,    // a part of GTK's font, "Courier New Bold Italic 10"
};

static const struct
{
    const TCHAR *name;
    const WCHAR *section;
    const WCHAR *key;
    int          type;
} g_settingKeys[] = {
    // as the GTK app's
    {_T("AppearanceStyle"), L"editor", L"style", KEY_STYLE},
    {_T("Palette"), L"editor", L"palette", KEY_PALETTE},
    {_T("FontName"), L"editor", L"font", KEY_FONT},
    {_T("FontSize"), L"editor", L"font", KEY_FONT},
    {_T("FontBold"), L"editor", L"font", KEY_FONT},
    {_T("FontItalic"), L"editor", L"font", KEY_FONT},
    {_T("LineSpacing"), L"editor", L"line-spacing", KEY_INT},
    {_T("ChangeIndicators"), L"editor", L"change-markers", KEY_BOOL},
    {_T("HighlightChanges"), L"editor", L"highlight-changes", KEY_BOOL},
    {_T("LineNumbers"), L"editor", L"line-numbers", KEY_BOOL},
    {_T("LongLines"), L"editor", L"long-lines", KEY_BOOL},
    {_T("LongLineLimit"), L"editor", L"long-line-column", KEY_INT},
    {_T("HLCurLine"), L"editor", L"highlight-current-line", KEY_BOOL},
    {_T("ShowLineEndings"), L"editor", L"show-line-endings", KEY_BOOL},
    {_T("TabWidth"), L"editor", L"tab-width", KEY_INT},
    {_T("InsertSpaces"), L"editor", L"insert-spaces", KEY_BOOL},
    {_T("AutoIndent"), L"editor", L"auto-indent", KEY_BOOL},
    {_T("FilterContext"), L"editor", L"filter-context", KEY_INT},
    {_T("ShowStatusbar"), L"editor", L"status-bar", KEY_BOOL},
    {_T("SidebarWidth"), L"editor", L"folder-width", KEY_INT},
    {_T("SidebarHidden"), L"editor", L"hidden-files", KEY_BOOL},
    {_T("SidebarFolder"), L"editor", L"folder", KEY_STRING},

    // Win32's own
    {_T("SelMargin"), L"editor", L"selection-margin", KEY_BOOL},
    {_T("SaveOnExit"), L"editor", L"save-on-exit", KEY_BOOL},
    {_T("SearchMatchCase"), L"editor", L"match-case", KEY_BOOL},
    {_T("SearchWholeWord"), L"editor", L"whole-word", KEY_BOOL},
    {_T("InMemoryLimit"), L"editor", L"in-memory-limit", KEY_INT},
    {_T("RememberFolder"), L"editor", L"remember-folder", KEY_BOOL},

    // the Custom palette: the colours Options once kept for each display item
    {_T("Foreground"), L"colours", L"foreground", KEY_COLOUR},
    {_T("Background"), L"colours", L"background", KEY_COLOUR},
    {_T("SelFG"), L"colours", L"selection-text", KEY_COLOUR},
    {_T("SelBG"), L"colours", L"selection", KEY_COLOUR},
    {_T("SelFG2"), L"colours", L"inactive-selection-text", KEY_COLOUR},
    {_T("SelBG2"), L"colours", L"inactive-selection", KEY_COLOUR},
    {_T("Margin1"), L"colours", L"margin", KEY_COLOUR},
    {_T("Margin2"), L"colours", L"margin-edge", KEY_COLOUR},
    {_T("LinenoText"), L"colours", L"line-numbers-text", KEY_COLOUR},
    {_T("Lineno"), L"colours", L"line-numbers", KEY_COLOUR},
    {_T("LongLineText"), L"colours", L"long-line-text", KEY_COLOUR},
    {_T("LongLine"), L"colours", L"long-line", KEY_COLOUR},
    {_T("CurlineText"), L"colours", L"current-line-text", KEY_COLOUR},
    {_T("Curline"), L"colours", L"current-line", KEY_COLOUR},
    {_T("SearchMatchText"), L"colours", L"search-match-text", KEY_COLOUR},
    {_T("SearchMatch"), L"colours", L"search-match", KEY_COLOUR},
    {_T("ChangedText"), L"colours", L"changed-text", KEY_COLOUR},
    {_T("ChangedLine"), L"colours", L"changed-line", KEY_COLOUR},
    {_T("ChangedLineBG"), L"colours", L"changed-line-background", KEY_COLOUR},
};

static const WCHAR *g_styleNames[]   = {L"follow", L"light", L"dark"};
static const WCHAR *g_paletteNames[] = {L"adwaita", L"classic", L"solarized", L"custom", L"github"};

// Neatpad's folder, %APPDATA%\Catch22\neatpad, or a folder in it, made if
// asked and it isn't there: settings.ini, the user's syntax files and the
// recovery data, as the GTK app's ~/.config/catch22/neatpad. APPDATA as the
// environment gives it, so a test can point it elsewhere
BOOL AppDataFolder(TCHAR *out, const TCHAR *sub, BOOL fCreate)
{
    TCHAR folder[MAX_PATH];
    DWORD n = GetEnvironmentVariable(_T("APPDATA"), folder, MAX_PATH);

    if ((n == 0 || n >= MAX_PATH) && FAILED(SHGetFolderPath(0, CSIDL_APPDATA, 0, 0, folder)))
        return FALSE;

    if (lstrlen(folder) + lstrlen(sub) + 20 >= MAX_PATH)
        return FALSE;

    wsprintf(out, sub[0] ? _T("%s\\Catch22\\neatpad\\%s") : _T("%s\\Catch22\\neatpad%s"), folder, sub);

    if (!fCreate)
        return TRUE;

    n = SHCreateDirectoryEx(0, out, 0);
    return n == ERROR_SUCCESS || n == ERROR_ALREADY_EXISTS || n == ERROR_FILE_EXISTS;
}

// The settings file, opened (and locked from other Neatpads until it's
// closed), and closed, saved first if it's asked to be
INIFILE *SettingsOpen(void)
{
    TCHAR path[MAX_PATH + 16];

    if (!AppDataFolder(path, _T(""), TRUE))
        path[0] = 0;

    lstrcat(path, _T("\\settings.ini"));
    return IniOpen(path);
}

void SettingsClose(INIFILE *ini, BOOL fSave)
{
    if (fSave)
        IniSave(ini);

    IniClose(ini);
}

static int SettingKey(const TCHAR *name)
{
    int i;

    for (i = 0; i < ARRAYSIZE(g_settingKeys); i++)
    {
        if (lstrcmp(g_settingKeys[i].name, name) == 0)
            return i;
    }

    return -1;
}

// GTK's font: the family, then Bold and Italic if it is, then the size
static void ReadFont(INIFILE *ini, TCHAR *name, LONG *size, BOOL *bold, BOOL *italic)
{
    TCHAR  font[LF_FACESIZE + 32];
    TCHAR *space;

    IniGetString(ini, L"editor", L"font", L"", font, ARRAYSIZE(font));
    *size = DEFAULT_EDITOR_FONT_SIZE;
    *bold = *italic = FALSE;

    space = _tcsrchr(font, ' ');

    if (space && _istdigit(space[1]))
    {
        *size  = _ttol(space + 1);
        *space = 0;
    }

    while ((space = _tcsrchr(font, ' ')) != 0)
    {
        if (lstrcmpi(space + 1, _T("Bold")) == 0)
            *bold = TRUE;
        else if (lstrcmpi(space + 1, _T("Italic")) == 0)
            *italic = TRUE;
        else
            break;

        *space = 0;
    }

    lstrcpyn(name, font[0] ? font : DEFAULT_EDITOR_FONT, LF_FACESIZE);
}

static void WriteFont(INIFILE *ini, const TCHAR *name, LONG size, BOOL bold, BOOL italic)
{
    TCHAR font[LF_FACESIZE + 32];

    wsprintf(font, _T("%.31s%s%s %ld"), name[0] ? name : DEFAULT_EDITOR_FONT, bold ? _T(" Bold") : _T(""),
             italic ? _T(" Italic") : _T(""), size);
    IniWriteString(ini, L"editor", L"font", font);
}

// The index of a name in a list of them, or -1
static int NameIndex(const WCHAR *text, const WCHAR **names, int count)
{
    int n;

    for (n = 0; n < count; n++)
    {
        if (lstrcmpi(text, names[n]) == 0)
            return n;
    }

    return -1;
}

// Get an integer value from the settings
BOOL GetSettingInt(INIFILE *ini, TCHAR szKeyName[], LONG *pnReturnVal, LONG nDefault)
{
    int   i = SettingKey(szKeyName);
    TCHAR text[LF_FACESIZE];
    LONG  size;
    BOOL  bold, italic;
    int   n = -1;

    *pnReturnVal = nDefault;

    if (i < 0 || !IniHasKey(ini, g_settingKeys[i].section, g_settingKeys[i].key))
        return FALSE;

    switch (g_settingKeys[i].type)
    {
    case KEY_INT:
        *pnReturnVal = IniGetInt(ini, g_settingKeys[i].section, g_settingKeys[i].key, nDefault);
        return TRUE;

    case KEY_BOOL:
        *pnReturnVal = IniGetBool(ini, g_settingKeys[i].section, g_settingKeys[i].key, nDefault);
        return TRUE;

    case KEY_STYLE:
    case KEY_PALETTE:
        IniGetString(ini, g_settingKeys[i].section, g_settingKeys[i].key, L"", text, ARRAYSIZE(text));

        if (g_settingKeys[i].type == KEY_STYLE)
            n = NameIndex(text, g_styleNames, ARRAYSIZE(g_styleNames));
        else
            n = NameIndex(text, g_paletteNames, ARRAYSIZE(g_paletteNames));

        if (n >= 0)
            *pnReturnVal = n;

        return n >= 0;

    case KEY_COLOUR:
        IniGetString(ini, g_settingKeys[i].section, g_settingKeys[i].key, L"", text, ARRAYSIZE(text));

        if (text[0] == '#')
        {
            ULONG rgb = _tcstoul(text + 1, 0, 16);

            *pnReturnVal = RGB(rgb >> 16, (rgb >> 8) & 0xff, rgb & 0xff);
        }
        else
        {
            *pnReturnVal = (LONG)_tcstoul(text, 0, 0);
        }

        return TRUE;

    case KEY_FONT:
        ReadFont(ini, text, &size, &bold, &italic);
        *pnReturnVal = lstrcmp(szKeyName, _T("FontSize")) == 0   ? size
                       : lstrcmp(szKeyName, _T("FontBold")) == 0 ? bold
                                                                 : italic;
        return TRUE;
    }

    return FALSE;
}

// Get a string from the settings
BOOL GetSettingStr(INIFILE *ini, TCHAR szKeyName[], TCHAR pszReturnStr[], DWORD nLength, TCHAR szDefault[])
{
    int  i = SettingKey(szKeyName);
    LONG size;
    BOOL bold, italic;

    lstrcpyn(pszReturnStr, szDefault, nLength);

    if (i < 0 || !IniHasKey(ini, g_settingKeys[i].section, g_settingKeys[i].key))
        return FALSE;

    if (g_settingKeys[i].type == KEY_FONT)
    {
        TCHAR name[LF_FACESIZE];

        ReadFont(ini, name, &size, &bold, &italic);
        lstrcpyn(pszReturnStr, name, nLength);
        return TRUE;
    }

    IniGetString(ini, g_settingKeys[i].section, g_settingKeys[i].key, szDefault, pszReturnStr, nLength);
    return TRUE;
}

// Write an integer value to the settings
BOOL WriteSettingInt(INIFILE *ini, TCHAR szKeyName[], LONG nValue)
{
    int   i = SettingKey(szKeyName);
    TCHAR text[LF_FACESIZE];
    TCHAR name[LF_FACESIZE];
    LONG  size;
    BOOL  bold, italic;

    if (i < 0)
        return FALSE;

    switch (g_settingKeys[i].type)
    {
    case KEY_INT:
        return IniWriteInt(ini, g_settingKeys[i].section, g_settingKeys[i].key, nValue);

    case KEY_BOOL:
        return IniWriteBool(ini, g_settingKeys[i].section, g_settingKeys[i].key, nValue != 0);

    case KEY_STYLE:
        if (nValue < 0 || nValue >= ARRAYSIZE(g_styleNames))
            return FALSE;

        return IniWriteString(ini, g_settingKeys[i].section, g_settingKeys[i].key, g_styleNames[nValue]);

    case KEY_PALETTE:
        if (nValue < 0 || nValue >= ARRAYSIZE(g_paletteNames))
            return FALSE;

        return IniWriteString(ini, g_settingKeys[i].section, g_settingKeys[i].key, g_paletteNames[nValue]);

    case KEY_COLOUR:
        if ((nValue & 0xff000000) == 0)
            wsprintf(text, _T("#%02x%02x%02x"), GetRValue(nValue), GetGValue(nValue), GetBValue(nValue));
        else
            wsprintf(text, _T("0x%08lx"), nValue);

        return IniWriteString(ini, g_settingKeys[i].section, g_settingKeys[i].key, text);

    case KEY_FONT:
        ReadFont(ini, name, &size, &bold, &italic);

        if (lstrcmp(szKeyName, _T("FontSize")) == 0)
            size = nValue;
        else if (lstrcmp(szKeyName, _T("FontBold")) == 0)
            bold = nValue != 0;
        else
            italic = nValue != 0;

        WriteFont(ini, name, size, bold, italic);
        return TRUE;
    }

    return FALSE;
}

// Write a string to the settings
BOOL WriteSettingStr(INIFILE *ini, TCHAR szKeyName[], TCHAR szString[])
{
    int   i = SettingKey(szKeyName);
    TCHAR name[LF_FACESIZE];
    LONG  size;
    BOOL  bold, italic;

    if (i < 0)
        return FALSE;

    if (g_settingKeys[i].type == KEY_FONT)
    {
        ReadFont(ini, name, &size, &bold, &italic);
        WriteFont(ini, szString, size, bold, italic);
        return TRUE;
    }

    return IniWriteString(ini, g_settingKeys[i].section, g_settingKeys[i].key, szString);
}

int RecentFileCount()
{
	int i;

	for(i = 0; i < MAX_RECENT_FILES; i++)
	{
		if(g_szRecentFiles[i][0] == '\0')
			break;
	}

	return i;
}

// The recent files and folders, as lists, newest first
void LoadRecentFiles(INIFILE *ini)
{
    ZeroMemory(g_szRecentFiles, sizeof(g_szRecentFiles));
    ZeroMemory(g_szRecentFolders, sizeof(g_szRecentFolders));

    IniGetStringList(ini, L"editor", L"recent-files", g_szRecentFiles[0], MAX_RECENT_FILES, MAX_PATH);
    IniGetStringList(ini, L"editor", L"recent-folders", g_szRecentFolders[0], MAX_RECENT_FOLDERS, MAX_PATH);
}

static int CountFilled(TCHAR (*items)[MAX_PATH], int count)
{
    int n = 0;

    while (n < count && items[n][0])
        n++;

    return n;
}

void SaveRecentFiles(INIFILE *ini)
{
    IniWriteStringList(ini, L"editor", L"recent-files", g_szRecentFiles[0], CountFilled(g_szRecentFiles, MAX_RECENT_FILES),
                     MAX_PATH);
    IniWriteStringList(ini, L"editor", L"recent-folders", g_szRecentFolders[0],
                     CountFilled(g_szRecentFolders, MAX_RECENT_FOLDERS), MAX_PATH);
}

void SaveRecentFilesNow()
{
    INIFILE *ini = SettingsOpen();

    SaveRecentFiles(ini);
    SettingsClose(ini, TRUE);
}

int FindRecentFile(TCHAR *szFileName)
{
	int i;

	for(i = 0; i < MAX_RECENT_FILES; i++)
	{
		if(g_szRecentFiles[i][0] && lstrcmpi(g_szRecentFiles[i], szFileName) == 0)
			return i;
	}

	return -1;
}

void RemoveRecentFileIndex(int index)
{
	int i;

	if(index < 0 || index >= MAX_RECENT_FILES)
		return;

	for(i = index; i < MAX_RECENT_FILES - 1; i++)
		lstrcpy(g_szRecentFiles[i], g_szRecentFiles[i + 1]);

	g_szRecentFiles[MAX_RECENT_FILES - 1][0] = '\0';
}

void AddRecentFile(TCHAR *szFileName)
{
	int i;
	int oldpos;
	TCHAR szFullPath[MAX_PATH];

	if(szFileName == 0 || szFileName[0] == '\0')
		return;

	if(GetFullPathName(szFileName, MAX_PATH, szFullPath, 0) == 0)
		lstrcpyn(szFullPath, szFileName, MAX_PATH);

	oldpos = FindRecentFile(szFullPath);

	if(oldpos >= 0)
		RemoveRecentFileIndex(oldpos);

	for(i = MAX_RECENT_FILES - 1; i > 0; i--)
		lstrcpy(g_szRecentFiles[i], g_szRecentFiles[i - 1]);

	lstrcpyn(g_szRecentFiles[0], szFullPath, MAX_PATH);
	SaveRecentFilesNow();
}

void ClearRecentFiles()
{
	int i;

	for(i = 0; i < MAX_RECENT_FILES; i++)
		g_szRecentFiles[i][0] = '\0';

	for (i = 0; i < MAX_RECENT_FOLDERS; i++)
		g_szRecentFolders[i][0] = '\0';

	SaveRecentFilesNow();
}

void RemoveRecentFile(TCHAR *szFileName)
{
	int index = FindRecentFile(szFileName);

	if(index >= 0)
	{
		RemoveRecentFileIndex(index);
		SaveRecentFilesNow();
	}
}

// A folder opened in the panel goes to the top of the recent folders
void AddRecentFolder(const TCHAR *path)
{
    int i;
    int found = MAX_RECENT_FOLDERS - 1;

    for (i = 0; i < MAX_RECENT_FOLDERS; i++)
    {
        if (lstrcmpi(g_szRecentFolders[i], path) == 0)
        {
            found = i;
            break;
        }
    }

    for (i = found; i > 0; i--)
        lstrcpy(g_szRecentFolders[i], g_szRecentFolders[i - 1]);

    lstrcpyn(g_szRecentFolders[0], path, MAX_PATH);
    SaveRecentFilesNow();
}

// A recent folder picked: in this window's panel, or dropped if it's gone
void OpenRecentFolder(UINT nCommandId)
{
    int   index = nCommandId - IDM_RECENTFOLDER_FIRST;
    int   i;
    TCHAR path[MAX_PATH];

    if (index < 0 || index >= MAX_RECENT_FOLDERS || g_szRecentFolders[index][0] == '\0')
        return;

    lstrcpy(path, g_szRecentFolders[index]);

    if (SidebarOpenFolder(path))
        return;

    for (i = index; i < MAX_RECENT_FOLDERS - 1; i++)
        lstrcpy(g_szRecentFolders[i], g_szRecentFolders[i + 1]);

    g_szRecentFolders[MAX_RECENT_FOLDERS - 1][0] = '\0';
    SaveRecentFilesNow();
}

// The newest recent folder, for Open Folder to start in
const TCHAR *LastRecentFolder(void)
{
    return g_szRecentFolders[0];
}

BOOL MenuHasCommand(HMENU hMenu, UINT nCommandId)
{
	int i;
	int count = GetMenuItemCount(hMenu);

	for(i = 0; i < count; i++)
	{
		if(GetMenuItemID(hMenu, i) == nCommandId)
			return TRUE;
	}

	return FALSE;
}

HMENU FindRecentMenu(HMENU hMenu)
{
	int i;
	int count = GetMenuItemCount(hMenu);

	for(i = 0; i < count; i++)
	{
		HMENU hSubMenu = GetSubMenu(hMenu, i);

		if(hSubMenu)
		{
			if(MenuHasCommand(hSubMenu, IDM_RECENT_CLEAR))
				return hSubMenu;

			hSubMenu = FindRecentMenu(hSubMenu);

			if(hSubMenu)
				return hSubMenu;
		}
	}

	return 0;
}

void MakeRecentMenuText(int index, TCHAR *szText, int cchText)
{
	TCHAR *src = index < 0 ? g_szRecentFolders[-index - 1] : g_szRecentFiles[index];
	TCHAR *dst = szText;
	TCHAR *end = szText + cchText - 1;

	// files are numbered; folders have the folder panel's icon instead
	if (index < 0)
		szText[0] = '\0';
	else
		wsprintf(szText, _T("&%d "), index + 1);

	dst += lstrlen(szText);

	while(*src && dst < end)
	{
		if(*src == _T('&') && dst + 1 < end)
			*dst++ = _T('&');

		*dst++ = *src++;
	}

	*dst = '\0';
}

void UpdateRecentMenu(HMENU hMenu)
{
	int i;
	int count = RecentFileCount();
	int folders;
	HMENU hRecent = FindRecentMenu(hMenu);
	TCHAR szText[MAX_PATH + 16];

	if(hRecent == 0)
		return;

	for(i = IDM_RECENT_FIRST; i <= IDM_RECENT_LAST; i++)
		DeleteMenu(hRecent, i, MF_BYCOMMAND);

	for (i = IDM_RECENTFOLDER_FIRST; i <= IDM_RECENTFOLDER_SEPARATOR; i++)
		DeleteMenu(hRecent, i, MF_BYCOMMAND);

	DeleteMenu(hRecent, IDM_RECENT_EMPTY, MF_BYCOMMAND);

	// the folders first, then a line, then the files
	for (folders = 0; folders < MAX_RECENT_FOLDERS && g_szRecentFolders[folders][0]; folders++)
	{
		MakeRecentMenuText(-folders - 1, szText, MAX_PATH + 16);
		InsertMenu(hRecent, folders, MF_BYPOSITION | MF_STRING, IDM_RECENTFOLDER_FIRST + folders, szText);
		ChromeMenuItemIcon(hRecent, IDM_RECENTFOLDER_FIRST + folders, 0xE8B7);
	}

	if (folders)
		InsertMenu(hRecent, folders, MF_BYPOSITION | MF_SEPARATOR, IDM_RECENTFOLDER_SEPARATOR, 0);

	if(count == 0 && folders == 0)
	{
		InsertMenu(hRecent, 0, MF_BYPOSITION | MF_STRING | MF_GRAYED, IDM_RECENT_EMPTY, _T("(Empty)"));
	}
	else
	{
		int first = folders ? folders + 1 : 0;

		for(i = 0; i < count; i++)
		{
			MakeRecentMenuText(i, szText, MAX_PATH + 16);
			InsertMenu(hRecent, first + i, MF_BYPOSITION | MF_STRING, IDM_RECENT_FIRST + i, szText);
		}
	}

	EnableMenuItem(hRecent, IDM_RECENT_CLEAR, MF_BYCOMMAND | (count || folders ? MF_ENABLED : MF_GRAYED));
}

BOOL OpenRecentFile(HWND hwnd, UINT nCommandId)
{
	int index = nCommandId - IDM_RECENT_FIRST;
	TCHAR szFileName[MAX_PATH];

	if(index < 0 || index >= MAX_RECENT_FILES || g_szRecentFiles[index][0] == '\0')
		return FALSE;

	lstrcpy(szFileName, g_szRecentFiles[index]);

	if(!QuerySaveChanges(hwnd))
		return FALSE;

	if(NeatpadOpenFile(hwnd, szFileName))
		return TRUE;

	RemoveRecentFile(szFileName);
	return FALSE;
}

//
//	Open the most recent file other than the one being edited, so that
//	repeating it switches between the two latest files
//
BOOL OpenPreviousFile(HWND hwnd)
{
	TCHAR szCurrent[MAX_PATH] = _T("");
	int i;

	// File > New clears the title but leaves the old file name behind
	if(g_szFileTitle[0] && GetFullPathName(g_szFileName, MAX_PATH, szCurrent, 0) == 0)
		lstrcpyn(szCurrent, g_szFileName, MAX_PATH);

	for(i = 0; i < RecentFileCount(); i++)
	{
		if(lstrcmpi(g_szRecentFiles[i], szCurrent) != 0)
			return OpenRecentFile(hwnd, IDM_RECENT_FIRST + i);
	}

	return FALSE;
}

//
//	Add or remove Neatpad from the Explorer context-menu
//
BOOL IsExplorerContextMenuEnabled(void)
{
    HKEY  key;
    TCHAR path[MAX_PATH];
    TCHAR expected[MAX_PATH + 8];
    TCHAR command[MAX_PATH + 8];
    DWORD size = sizeof(command);
    DWORD type;
    LONG  status;

    if (RegOpenKeyEx(HKEY_CURRENT_USER, CONTEXT_CMD_LOC, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS)
    {
        return FALSE;
    }

    status = RegQueryValueEx(key, NULL, NULL, &type, (BYTE *)command, &size);
    RegCloseKey(key);
    if (status != ERROR_SUCCESS || type != REG_SZ || size < sizeof(TCHAR) || size > sizeof(command))
    {
        return FALSE;
    }

    command[ARRAYSIZE(command) - 1] = 0;
    if (!GetModuleFileName(NULL, path, ARRAYSIZE(path)))
    {
        return FALSE;
    }

    wsprintf(expected, _T("\"%s\" \"%%1\""), path);
    return lstrcmpi(command, expected) == 0;
}

BOOL SetExplorerContextMenu(BOOL enabled)
{
    HKEY  key;
    TCHAR path[MAX_PATH];
    TCHAR command[MAX_PATH + 8];
    LONG  status;

    if (enabled)
    {
        if (!GetModuleFileName(NULL, path, ARRAYSIZE(path)))
        {
            return FALSE;
        }

        wsprintf(command, _T("\"%s\" \"%%1\""), path);
        status = RegCreateKeyEx(HKEY_CURRENT_USER, CONTEXT_CMD_LOC, 0, NULL, 0, KEY_SET_VALUE, NULL, &key, NULL);
        if (status == ERROR_SUCCESS)
        {
            status = RegSetValueEx(key, NULL, 0, REG_SZ, (const BYTE *)command, (lstrlen(command) + 1) * sizeof(TCHAR));
            RegCloseKey(key);
        }
    }
    else
    {
        status = RegDeleteKey(HKEY_CURRENT_USER, CONTEXT_CMD_LOC);
        if (status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND)
        {
            status = RegDeleteKey(HKEY_CURRENT_USER, CONTEXT_APP_LOC);
        }
        if (status == ERROR_FILE_NOT_FOUND)
        {
            status = ERROR_SUCCESS;
        }
    }

    if (status != ERROR_SUCCESS)
    {
        SetLastError(status);
        return FALSE;
    }

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, NULL, NULL);
    return TRUE;
}

//
// Keep saved per-colour settings available as Custom: settings.ini's
// [colours], read in TXC_* order and left intact when a preset is selected.
//
static void LoadLegacyPalette(INIFILE *ini)
{
    static const struct
    {
        TCHAR   *name;
        COLORREF automatic;
    } colours[] = {
        {_T("Foreground"), SYSCOL(COLOR_WINDOWTEXT)},
        {_T("Background"), SYSCOL(COLOR_WINDOW)},
        {_T("SelFG"), SYSCOL(COLOR_HIGHLIGHTTEXT)},
        {_T("SelBG"), SYSCOL(COLOR_HIGHLIGHT)},
        {_T("SelFG2"), SYSCOL(COLOR_WINDOWTEXT)},
        {_T("SelBG2"), SYSCOL(COLOR_3DFACE)},
        {_T("Margin1"), SYSCOL(COLOR_3DFACE)},
        {_T("Margin2"), SYSCOL(COLOR_3DHIGHLIGHT)},
        {_T("LinenoText"), MIXED_SYSCOL(COLOR_3DSHADOW, COLOR_3DDKSHADOW)},
        {_T("Lineno"), MIXED_SYSCOL2(COLOR_3DFACE, COLOR_WINDOW)},
        {_T("LongLineText"), SYSCOL(COLOR_WINDOWTEXT)},
        {_T("LongLine"), MIXED_SYSCOL(COLOR_3DFACE, COLOR_WINDOW)},
        {_T("CurlineText"), SYSCOL(COLOR_WINDOWTEXT)},
        {_T("Curline"), RGB(230, 240, 255)},
        {_T("SearchMatchText"), SYSCOL(COLOR_WINDOWTEXT)},
        {_T("SearchMatch"), RGB(255, 230, 128)},
        {_T("ChangedText"), RGB(190, 55, 55)},
        {_T("ChangedLine"), RGB(88, 132, 164)},
        {_T("ChangedLineBG"), MIXED_SYSCOL2(COLOR_3DFACE, COLOR_WINDOW)},
    };

    C_ASSERT(ARRAYSIZE(colours) == TXC_MAX_COLOURS);
    g_fHasCustomPalette = FALSE;

    for (UINT i = 0; i < ARRAYSIZE(colours); ++i)
    {
        LONG colour;

        GetSettingInt(ini, colours[i].name, &colour, colours[i].automatic);

        // The previous automatic outline colour predates the current default.
        if (i == TXC_CHANGEDLINE && (COLORREF)colour == RGB(202, 151, 54))
            colour = colours[i].automatic;

        g_legacyColours[i] = colour;
        if (g_legacyColours[i] != colours[i].automatic)
            g_fHasCustomPalette = TRUE;
    }
}

void LoadRegSettings()
{
    INIFILE *hKey = SettingsOpen();

    GetSettingInt(hKey, _T("FontSize"), &g_nFontSize, DEFAULT_EDITOR_FONT_SIZE);
    GetSettingInt(hKey, _T("FontBold"), &g_fFontBold, FALSE);
    GetSettingInt(hKey, _T("FontItalic"), &g_fFontItalic, FALSE);
    GetSettingStr(hKey, _T("FontName"), g_szFontName, LF_FACESIZE, DEFAULT_EDITOR_FONT);

    LoadLegacyPalette(hKey);
    GetSettingInt(hKey, _T("AppearanceStyle"), &g_nAppearanceStyle, STYLE_SYSTEM);
    if (g_nAppearanceStyle < STYLE_SYSTEM || g_nAppearanceStyle > STYLE_DARK)
        g_nAppearanceStyle = STYLE_SYSTEM;

    GetSettingInt(hKey, _T("Palette"), &g_nPalette, g_fHasCustomPalette ? PALETTE_CUSTOM : PALETTE_ADWAITA);
    if (g_nPalette < PALETTE_ADWAITA || g_nPalette > PALETTE_GITHUB ||
        (g_nPalette == PALETTE_CUSTOM && !g_fHasCustomPalette))
        g_nPalette = PALETTE_ADWAITA;

    GetSettingInt(hKey, _T("LineSpacing"), &g_nLineSpacing, 1);
    if (g_nLineSpacing < 0 || g_nLineSpacing > MAX_LINE_SPACING)
        g_nLineSpacing = 1;

    GetSettingInt(hKey, _T("SelMargin"),	 &g_fSelMargin, TRUE);
    GetSettingInt(hKey, _T("ChangeIndicators"), &g_fChangeIndicators, TRUE);
    GetSettingInt(hKey, _T("HighlightChanges"), &g_fHighlightChanges, FALSE);
	GetSettingInt(hKey, _T("LineNumbers"),   &g_fLineNumbers, FALSE);
	GetSettingInt(hKey, _T("LongLines"),	 &g_fLongLines, FALSE);
	GetSettingInt(hKey, _T("LongLineLimit"), &g_nLongLineLimit, 80);
	GetSettingInt(hKey, _T("SaveOnExit"),	 &g_fSaveOnExit, TRUE);
	GetSettingInt(hKey, _T("HLCurLine"),	 &g_nHLCurLine, FALSE);
	GetSettingInt(hKey, _T("ShowLineEndings"), &g_fShowLineEndings, FALSE);
	GetSettingInt(hKey, _T("SearchMatchCase"), &g_fSearchMatchCase, FALSE);
	GetSettingInt(hKey, _T("SearchWholeWord"), &g_fSearchWholeWord, FALSE);
    GetSettingInt(hKey, _T("TabWidth"), &g_nTabWidth, 4);
    if (g_nTabWidth < 1 || g_nTabWidth > TV_MAX_TAB_WIDTH)
        g_nTabWidth = 4;
    GetSettingInt(hKey, _T("InsertSpaces"), &g_fInsertSpaces, TRUE);
    GetSettingInt(hKey, _T("AutoIndent"), &g_fAutoIndent, TRUE);

    GetSettingInt(hKey, _T("FilterContext"), &g_nFilterContext, 2);
    if (g_nFilterContext < 0 || g_nFilterContext > TV_MAX_FILTER_CONTEXT)
        g_nFilterContext = 2;

    // files under 16 MB are read into memory and released; larger ones are read
	// from disk and locked while they're open. 0 reads every file from disk.
	GetSettingInt(hKey, _T("InMemoryLimit"), &g_nInMemoryLimit, 16 * 1024 * 1024);

	GetSettingInt(hKey, _T("ShowStatusbar"), &g_fShowStatusbar, TRUE);
    GetSettingInt(hKey, _T("SidebarWidth"), &g_nSidebarWidth, 240);
    GetSettingInt(hKey, _T("SidebarHidden"), &g_fSidebarHidden, FALSE);
    GetSettingInt(hKey, _T("RememberFolder"), &g_fRememberFolder, FALSE);
    GetSettingStr(hKey, _T("SidebarFolder"), g_szSidebarFolder, MAX_PATH, _T(""));
	LoadRecentFiles(hKey);

    SettingsClose(hKey, FALSE);
}

void SaveRegSettings()
{
    INIFILE *hKey = SettingsOpen();

    WriteSettingInt(hKey, _T("AppearanceStyle"), g_nAppearanceStyle);
    WriteSettingInt(hKey, _T("Palette"), g_nPalette);
    WriteSettingInt(hKey, _T("FontSize"), g_nFontSize);
    WriteSettingInt(hKey, _T("FontBold"), g_fFontBold);
    WriteSettingInt(hKey, _T("FontItalic"), g_fFontItalic);
    WriteSettingStr(hKey, _T("FontName"), g_szFontName);
    WriteSettingInt(hKey, _T("LineSpacing"), g_nLineSpacing);

    WriteSettingInt(hKey, _T("SelMargin"), g_fSelMargin);
    WriteSettingInt(hKey, _T("ChangeIndicators"), g_fChangeIndicators);
    WriteSettingInt(hKey, _T("HighlightChanges"), g_fHighlightChanges);
    WriteSettingInt(hKey, _T("LineNumbers"), g_fLineNumbers);
    WriteSettingInt(hKey, _T("LongLines"), g_fLongLines);
    WriteSettingInt(hKey, _T("SaveOnExit"), g_fSaveOnExit);
    WriteSettingInt(hKey, _T("LongLineLimit"), g_nLongLineLimit);
    WriteSettingInt(hKey, _T("HLCurLine"), g_nHLCurLine);
    WriteSettingInt(hKey, _T("ShowLineEndings"), g_fShowLineEndings);
    WriteSettingInt(hKey, _T("SearchMatchCase"), g_fSearchMatchCase);
    WriteSettingInt(hKey, _T("SearchWholeWord"), g_fSearchWholeWord);
    WriteSettingInt(hKey, _T("TabWidth"), g_nTabWidth);
    WriteSettingInt(hKey, _T("InsertSpaces"), g_fInsertSpaces);
    WriteSettingInt(hKey, _T("AutoIndent"), g_fAutoIndent);
    WriteSettingInt(hKey, _T("FilterContext"), g_nFilterContext);
    WriteSettingInt(hKey, _T("InMemoryLimit"), g_nInMemoryLimit);

    WriteSettingInt(hKey, _T("ShowStatusbar"), g_fShowStatusbar);
    WriteSettingInt(hKey, _T("SidebarWidth"), g_nSidebarWidth);
    WriteSettingInt(hKey, _T("RememberFolder"), g_fRememberFolder);

    if (g_fSidebarKept && g_fSidebarUsed)
        WriteSettingStr(hKey, _T("SidebarFolder"), g_fSidebarShown ? g_szSidebarFolder : _T(""));

    WriteSettingInt(hKey, _T("SidebarHidden"), g_fSidebarHidden);
    SaveRecentFiles(hKey);

    SettingsClose(hKey, TRUE);
}

static HFONT g_hFallbackFonts[3];

static void DeleteFallbackFonts()
{
	int i;

	if(g_hwndTextView)
		TextView_ClearFontFallbacks(g_hwndTextView, 0);

	for(i = 0; i < sizeof(g_hFallbackFonts) / sizeof(g_hFallbackFonts[0]); i++)
	{
		if(g_hFallbackFonts[i])
		{
			DeleteObject(g_hFallbackFonts[i]);
			g_hFallbackFonts[i] = 0;
		}
	}
}

//
//	The given editor font at the requested zoom percentage
//
HFONT CreateEditorFont(const TCHAR *face, int points, BOOL bold, BOOL italic, int zoom)
{
    int weight = bold ? FW_BOLD : FW_NORMAL;

    return CreateFont(MulDiv(PointsToLogical(points), zoom, 100), 0, 0, 0, weight, italic, 0, 0,
                      DEFAULT_CHARSET, 0, 0, DEFAULT_QUALITY, 0, face);
}

static void AddFallbackFont(int idx, TCHAR *faceName)
{
    g_hFallbackFonts[idx] = CreateEditorFont(faceName, g_nFontSize, g_fFontBold, g_fFontItalic, g_nZoom);

	if(g_hFallbackFonts[idx])
		TextView_AddFontFallback(g_hwndTextView, 0, g_hFallbackFonts[idx]);
}

//
//	Give the TextView its fonts, after the font or the zoom changes
//
void ApplyFonts()
{
	HFONT oldFont = g_hFont;

	DeleteFallbackFonts();

    g_hFont = CreateEditorFont(g_szFontName, g_nFontSize, g_fFontBold, g_fFontItalic, g_nZoom);
	SendMessage(g_hwndTextView, WM_SETFONT, (WPARAM)g_hFont, 0);

	if(oldFont)
		DeleteObject(oldFont);

	AddFallbackFont(0, _T("Segoe UI"));
	AddFallbackFont(1, _T("Nirmala UI"));
	AddFallbackFont(2, _T("Leelawadee UI"));
}

void DeleteRuntimeFonts()
{
	DeleteFallbackFonts();

	if(g_hFont)
	{
		DeleteObject(g_hFont);
		g_hFont = 0;
	}
}

static BOOL UseDarkEditorStyle(LONG style)
{
    DWORD light = TRUE;
    DWORD size  = sizeof(light);

    if (style != STYLE_SYSTEM)
        return style == STYLE_DARK;

    // Windows' own light or dark setting for apps
    RegGetValue(HKEY_CURRENT_USER, _T("Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize"),
                _T("AppsUseLightTheme"), RRF_RT_REG_DWORD, 0, &light, &size);

    return !light;
}

void ApplyEditorPalette(HWND view, LONG choice, LONG style)
{
    TEXTVIEWPALETTE palette = {0};

    palette.baseResource = IDR_PALETTE_ADWAITA;
    palette.accent       = GetSysColor(COLOR_HIGHLIGHT);

    switch (choice)
    {
    case PALETTE_CUSTOM:
        palette.legacyColours = g_legacyColours;
        // Custom keeps its saved colours and Classic's syntax styles.
        // Fall through to Classic.
    case PALETTE_CLASSIC:
        palette.overlayResource = IDR_PALETTE_CLASSIC;
        break;

    case PALETTE_GITHUB:
        palette.overlayResource = IDR_PALETTE_GITHUB;
        palette.dark            = UseDarkEditorStyle(style);
        break;

    case PALETTE_SOLARIZED:
        palette.overlayResource = IDR_PALETTE_SOLARIZED;
        // Fall through to set the light or dark variant.
    default:
        palette.dark = UseDarkEditorStyle(style);
        break;
    }

    TextView_SetPaletteResources(view, &palette);
}

void ApplyAppearancePalette()
{
    ApplyEditorPalette(g_hwndTextView, g_nPalette, g_nAppearanceStyle);
    SidebarThemeChanged();
    ChromeApplyPalette();
}

// The style, as View > Style picks it, as Options does: kept, and shown at once
LONG GetAppearanceStyle(void)
{
    return g_nAppearanceStyle;
}

void SetAppearanceStyle(LONG style)
{
    g_nAppearanceStyle = style;
    ApplyAppearancePalette();
    SaveRegSettings();
}

// The palette, as View > Style picks it, as Options does
LONG GetPalette(void)
{
    return g_nPalette;
}

void SetPalette(LONG palette)
{
    g_nPalette = palette;
    ApplyAppearancePalette();
    SaveRegSettings();
}

void ApplyRegSettings()
{

    // Split extra pixels evenly; an odd pixel belongs below the text.
    TextView_SetLineSpacing(g_hwndTextView, g_nLineSpacing / 2, (g_nLineSpacing + 1) / 2);

    TextView_SetStyleBool(g_hwndTextView, TXS_SELMARGIN,	g_fSelMargin);
    TextView_SetStyleBool(g_hwndTextView, TXS_CHANGEMARKERS, g_fChangeIndicators);
    TextView_SetStyleBool(g_hwndTextView, TXS_HIGHLIGHTCHANGES, g_fHighlightChanges);
	TextView_SetStyleBool(g_hwndTextView, TXS_LINENUMBERS,	g_fLineNumbers);
	TextView_SetStyleBool(g_hwndTextView, TXS_LONGLINES,	g_fLongLines);

	TextView_SetStyleBool(g_hwndTextView, TXS_HIGHLIGHTCURLINE,	g_nHLCurLine);
	TextView_SetStyleBool(g_hwndTextView, TXS_SHOWLINEENDINGS,	g_fShowLineEndings);

	TextView_SetCaretWidth(g_hwndTextView, 2);
	TextView_SetLongLine(g_hwndTextView, g_nLongLineLimit);
	TextView_SetInMemoryLimit(g_hwndTextView, (DWORD)g_nInMemoryLimit);
    TextView_SetFilterContext(g_hwndTextView, (UINT)g_nFilterContext);
    TextView_SetTabWidth(g_hwndTextView, (UINT)g_nTabWidth);
    TextView_SetStyleBool(g_hwndTextView, TXS_INSERTSPACES, g_fInsertSpaces);
    TextView_SetStyleBool(g_hwndTextView, TXS_AUTOINDENT, g_fAutoIndent);

    ApplyFonts();
    ApplyAppearancePalette();
}

#define WM_FIT_OPTIONS_PAGE (WM_APP + 2)

void OptionsPageActivated(HWND page)
{
    // The property sheet positions the page after PSN_SETACTIVE returns.
    PostMessage(GetParent(page), WM_FIT_OPTIONS_PAGE, 0, 0);
}

static void FitOptionsPage(HWND sheet)
{
    static const int buttons[] = {IDOK, IDCANCEL};
    HWND page = PropSheet_GetCurrentPageHwnd(sheet);
    HWND tabs = PropSheet_GetTabControl(sheet);
    RECT pageRect, tabRect, tabBody, sheetRect;
    RECT padding = {0, 0, 0, 7};
    int  bottom, delta, height, top;
    HDWP positions;

    if (!page || !tabs)
        return;

    GetWindowRect(page, &pageRect);
    GetWindowRect(tabs, &tabRect);
    GetWindowRect(sheet, &sheetRect);
    GetClientRect(tabs, &tabBody);
    TabCtrl_AdjustRect(tabs, FALSE, &tabBody);
    MapWindowPoints(tabs, 0, (POINT *)&tabBody, 2);
    MapDialogRect(page, &padding);

    bottom = pageRect.top;
    for (HWND control = GetWindow(page, GW_CHILD); control; control = GetWindow(control, GW_HWNDNEXT))
    {
        RECT bounds;

        if ((GetWindowLongPtr(control, GWL_STYLE) & WS_VISIBLE) && GetWindowRect(control, &bounds))
            bottom = max(bottom, bounds.bottom);
    }
    bottom += padding.bottom;
    delta = bottom - tabBody.bottom;

    positions = BeginDeferWindowPos(2 + ARRAYSIZE(buttons));
    if (!positions)
        return;

    positions = DeferWindowPos(positions, page, 0, 0, 0, pageRect.right - pageRect.left, bottom - pageRect.top,
                               SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    if (positions)
    {
        positions = DeferWindowPos(positions, tabs, 0, 0, 0, tabRect.right - tabRect.left,
                                   tabRect.bottom - tabRect.top + delta, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    for (UINT i = 0; positions && i < ARRAYSIZE(buttons); ++i)
    {
        HWND button = GetDlgItem(sheet, buttons[i]);
        RECT bounds;

        if (button && GetWindowRect(button, &bounds))
        {
            MapWindowPoints(0, sheet, (POINT *)&bounds, 2);
            positions = DeferWindowPos(positions, button, 0, bounds.left, bounds.top + delta, 0, 0,
                                       SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }

    if (!positions || !EndDeferWindowPos(positions) || !delta)
        return;

    height = sheetRect.bottom - sheetRect.top + delta;
    top    = sheetRect.top;
    if (delta > 0)
    {
        MONITORINFO monitor = {sizeof(monitor)};

        if (GetMonitorInfo(MonitorFromWindow(sheet, MONITOR_DEFAULTTONEAREST), &monitor))
            top = max(monitor.rcWork.top, min(top, monitor.rcWork.bottom - height));
    }

    SetWindowPos(sheet, 0, sheetRect.left, top, sheetRect.right - sheetRect.left, height, SWP_NOZORDER | SWP_NOACTIVATE);
}

static LRESULT CALLBACK OptionsSheetProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data)
{
    UNREFERENCED_PARAMETER(data);

    if (msg == WM_FIT_OPTIONS_PAGE)
    {
        FitOptionsPage(hwnd);
        return 0;
    }
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(hwnd, OptionsSheetProc, id);

    return DefSubclassProc(hwnd, msg, wp, lp);
}

static int CALLBACK InitOptionsSheet(HWND hwnd, UINT msg, LPARAM lp)
{
    UNREFERENCED_PARAMETER(lp);

    if (msg == PSCB_INITIALIZED && SetWindowSubclass(hwnd, OptionsSheetProc, 0, 0))
        PostMessage(hwnd, WM_FIT_OPTIONS_PAGE, 0, 0);

    return 0;
}

void ShowOptions(HWND hwndParent)
{
    PROPSHEETHEADER psh    = {sizeof(psh)};
    PROPSHEETPAGE   psp[3] = {
        {sizeof(psp[0])},
        {sizeof(psp[1])},
        {sizeof(psp[2])},
    };

    OPTIONS options;

    options.nFontSize             = g_nFontSize;
    options.fFontBold             = g_fFontBold;
    options.fFontItalic           = g_fFontItalic;
    options.nLineSpacing          = g_nLineSpacing;
    options.nAppearanceStyle      = g_nAppearanceStyle;
    options.nPalette               = g_nPalette;
    options.fShowStatusbar        = g_fShowStatusbar;
    options.fLineNumbers          = g_fLineNumbers;
    options.fLongLines            = g_fLongLines;
    options.fSelMargin            = g_fSelMargin;
    options.fChangeIndicators     = g_fChangeIndicators;
    options.fHighlightChanges     = g_fHighlightChanges;
    options.nLongLineLimit        = g_nLongLineLimit;
    options.fHighlightCurrentLine = g_nHLCurLine;
    options.nTabWidth             = g_nTabWidth;
    options.fInsertSpaces         = g_fInsertSpaces;
    options.fAutoIndent           = g_fAutoIndent;
    options.nFilterContext        = g_nFilterContext;
    memcpy(options.szFontName, g_szFontName, sizeof(options.szFontName));

    CoInitialize(0);

    // configure property sheet
    psh.dwFlags    = PSH_PROPSHEETPAGE | PSH_NOAPPLYNOW | PSH_USECALLBACK;
    psh.hwndParent = hwndParent;
    psh.nPages     = sizeof(psp) / sizeof(psp[0]);
    psh.ppsp       = psp;
    psh.pszCaption = _T("Options");
    psh.pfnCallback = InitOptionsSheet;

    // configure property sheet page(1)
    psp[0].lParam      = (LPARAM)&options;
    psp[0].dwFlags     = PSP_USETITLE;
    psp[0].hInstance   = g_hResourceModule; // GetModuleHandle(0);
    psp[0].pfnDlgProc  = AppearanceOptionsDlgProc;
    psp[0].pszTemplate = MAKEINTRESOURCE(IDD_FONT);
    psp[0].pszTitle    = _T("Appearance");

    // configure property sheet page(2)
    psp[1].lParam      = (LPARAM)&options;
    psp[1].dwFlags     = PSP_USETITLE;
    psp[1].hInstance   = g_hResourceModule; // GetModuleHandle(0);
    psp[1].pfnDlgProc  = DisplayOptionsDlgProc;
    psp[1].pszTemplate = MAKEINTRESOURCE(IDD_DISPLAY);
    psp[1].pszTitle    = _T("Display");

    // configure property sheet page(3)
    psp[2].lParam      = (LPARAM)&options;
    psp[2].dwFlags     = PSP_USETITLE;
    psp[2].hInstance   = g_hResourceModule; // GetModuleHandle(0);
    psp[2].pfnDlgProc  = MiscOptionsDlgProc;
    psp[2].pszTemplate = MAKEINTRESOURCE(IDD_OPTIONS);
    psp[2].pszTitle    = _T("Settings");

    if (PropertySheet(&psh) > 0)
    {
        g_nFontSize         = options.nFontSize;
        g_fFontBold         = options.fFontBold;
        g_fFontItalic       = options.fFontItalic;
        g_nLineSpacing      = options.nLineSpacing;
        g_nAppearanceStyle  = options.nAppearanceStyle;
        g_nPalette          = options.nPalette;
        g_fShowStatusbar    = options.fShowStatusbar;
        g_fLineNumbers      = options.fLineNumbers;
        g_fLongLines        = options.fLongLines;
        g_fSelMargin        = options.fSelMargin;
        g_fChangeIndicators = options.fChangeIndicators;
        g_fHighlightChanges = options.fHighlightChanges;
        g_nLongLineLimit    = options.nLongLineLimit;
        g_nHLCurLine        = options.fHighlightCurrentLine;
        g_nTabWidth         = options.nTabWidth;
        g_fInsertSpaces     = options.fInsertSpaces;
        g_fAutoIndent       = options.fAutoIndent;
        g_nFilterContext    = options.nFilterContext;
        memcpy(g_szFontName, options.szFontName, sizeof(options.szFontName));
        ApplyRegSettings();
        SaveRegSettings();
        SendMessage(hwndParent, WM_SIZE, 0, 0);
    }

    CoUninitialize();
}
