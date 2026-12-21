// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	Neatpad - Simple Text Editor application 
//
//	www.catch22.net
//	Written by J Brown 2004
//
#define _CRT_SECURE_NO_DEPRECATE
#define _WIN32_WINNT 0x501
#define STRICT


#include <windows.h>
#include <tchar.h>
#include <commctrl.h>
#include <uxtheme.h>
#include "Neatpad.h"
#include "chrome/Chrome.h"
#include "../../TextDocument/codepages.h"
#include "../../TextView/TextView.h"
#include "resource.h"

#if !defined(UNICODE)
#error "Please build as Unicode only!"
#endif

#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "version.lib")

TCHAR		g_szAppName[] = APP_TITLE;
HWND		g_hwndMain;
HWND		g_hwndTextView;
HWND		g_hwndStatusbar;
HWND		g_hwndSearchDlg;
HWND		g_hwndSearchBar;
HWND		g_hwndNotifyBar;
HFONT		g_hFont;
LONG		g_nZoom = 100;

TCHAR		g_szFileName[MAX_PATH];
TCHAR		g_szFileTitle[MAX_PATH];
BOOL		g_fFileChanged = FALSE;

// support 'satellite' resource modules
HINSTANCE	g_hResourceModule;

#if defined(_MSC_VER) && _MSC_VER < 1300
#pragma comment(linker, "/OPT:NOWIN98")
#endif

typedef struct VERSION_TRANSLATION
{
	WORD language;
	WORD codepage;
} VERSION_TRANSLATION;

static BOOL QueryVersionString(void *versionInfo, WORD language, WORD codepage, TCHAR *name, TCHAR *buf, UINT cch)
{
	TCHAR query[128];
	TCHAR *value;
	UINT valueLen;

	wsprintf(query, _T("\\StringFileInfo\\%04x%04x\\%s"), language, codepage, name);

	if(VerQueryValue(versionInfo, query, (LPVOID *)&value, &valueLen) && value && value[0])
	{
		lstrcpyn(buf, value, cch);
		return TRUE;
	}

	return FALSE;
}

static BOOL GetVersionString(void *versionInfo, TCHAR *name, TCHAR *buf, UINT cch)
{
	VERSION_TRANSLATION *translation;
	UINT translationLen;

	if(VerQueryValue(versionInfo, _T("\\VarFileInfo\\Translation"), (LPVOID *)&translation, &translationLen) &&
		translationLen >= sizeof(VERSION_TRANSLATION) &&
		QueryVersionString(versionInfo, translation[0].language, translation[0].codepage, name, buf, cch))
	{
		return TRUE;
	}

	return QueryVersionString(versionInfo, 0x0809, 1200, name, buf, cch) ||
		QueryVersionString(versionInfo, 0x0409, 1200, name, buf, cch);
}

static BOOL FormatFixedFileVersion(void *versionInfo, TCHAR *buf, UINT cch)
{
	VS_FIXEDFILEINFO *fixedInfo;
	UINT fixedInfoLen;

	if(!VerQueryValue(versionInfo, _T("\\"), (LPVOID *)&fixedInfo, &fixedInfoLen) ||
		fixedInfoLen < sizeof(VS_FIXEDFILEINFO) ||
		fixedInfo->dwSignature != VS_FFI_SIGNATURE)
	{
		return FALSE;
	}

	_sntprintf(buf, cch, _T("%u.%u.%u.%u"),
		HIWORD(fixedInfo->dwFileVersionMS),
		LOWORD(fixedInfo->dwFileVersionMS),
		HIWORD(fixedInfo->dwFileVersionLS),
		LOWORD(fixedInfo->dwFileVersionLS));
	buf[cch - 1] = 0;
	return TRUE;
}

static void SetAboutVersionText(HWND hwnd)
{
	TCHAR filename[MAX_PATH];
	TCHAR productName[80] = APP_TITLE;
	TCHAR version[80] = _T("");
	TCHAR aboutText[180];
	DWORD handle;
	DWORD size;
	void *versionInfo;

	if(GetModuleFileName(0, filename, ARRAYSIZE(filename)) == 0)
		return;

	size = GetFileVersionInfoSize(filename, &handle);
	if(size == 0)
		return;

	versionInfo = GlobalAlloc(GPTR, size);
	if(versionInfo == 0)
		return;

	if(GetFileVersionInfo(filename, 0, size, versionInfo))
	{
		GetVersionString(versionInfo, _T("ProductName"), productName, ARRAYSIZE(productName));

		if(!GetVersionString(versionInfo, _T("ProductVersion"), version, ARRAYSIZE(version)))
			FormatFixedFileVersion(versionInfo, version, ARRAYSIZE(version));

		if(version[0])
			_sntprintf(aboutText, ARRAYSIZE(aboutText), _T("%s %s"), productName, version);
		else
			_sntprintf(aboutText, ARRAYSIZE(aboutText), _T("%s"), productName);

		aboutText[ARRAYSIZE(aboutText) - 1] = 0;
		SetDlgItemText(hwnd, IDC_ABOUT_APPNAME, aboutText);
	}

	GlobalFree(versionInfo);
}

//
//	Set the main window filename
//
void SetWindowFileName(HWND hwnd, TCHAR *szFileName, BOOL fModified)
{
	TCHAR ach[MAX_PATH + sizeof(g_szAppName) + 4];
	TCHAR mod[4] = _T("");

	if(fModified)
		lstrcpy(mod, _T(" *"));

	wsprintf(ach, _T("%s - %s%s"), szFileName, g_szAppName, mod);
	SetWindowText(hwnd, ach);
}

TCHAR * EncodingName(UINT format)
{
	switch(format)
	{
	case NCP_ASCII:		return _T("ASCII");
	case NCP_UTF8:		return _T("UTF-8");
	case NCP_UTF16:		return _T("UTF-16 LE");
	case NCP_UTF16BE:	return _T("UTF-16 BE");
	case NCP_UTF32:		return _T("UTF-32 LE");
	case NCP_UTF32BE:	return _T("UTF-32 BE");
	default:			return _T("?");
	}
}

TCHAR * LineFormatName(UINT format)
{
	switch(format)
	{
	case TXL_LF:	return _T("UNIX (LF)");
	case TXL_CR:	return _T("Mac (CR)");
	case TXL_CRLF:	return _T("Windows (CRLF)");
	case TXL_ALL:	return _T("ALL");
	default:		return _T("?");
	}
}

void FormatByteSize(TCHAR *buf, size_t cch, unsigned __int64 bytes)
{
	const unsigned __int64 KB = 1024;
	const unsigned __int64 MB = 1024 * 1024;
	const unsigned __int64 GB = 1024 * 1024 * 1024;
	unsigned __int64 unit = 1;
	TCHAR *suffix = _T("bytes");

	if(bytes >= GB)
	{
		unit = GB;
		suffix = _T("GB");
	}
	else if(bytes >= MB)
	{
		unit = MB;
		suffix = _T("MB");
	}
	else if(bytes >= KB)
	{
		unit = KB;
		suffix = _T("KB");
	}

	if(unit == 1)
	{
		_sntprintf(buf, cch, _T("%I64u %s"), bytes, suffix);
	}
	else
	{
		unsigned __int64 whole = bytes / unit;
		unsigned __int64 frac = ((bytes % unit) * 10 + unit / 2) / unit;

		if(frac == 10)
		{
			whole++;
			frac = 0;
		}

		_sntprintf(buf, cch, _T("%I64u.%I64u %s"), whole, frac, suffix);
	}

	buf[cch - 1] = 0;
}

//
//	A count with the user's thousands separator, e.g. 1,234,567
//
void FormatCount(TCHAR *buf, int cch, unsigned __int64 value)
{
	TCHAR	  digits[32];
	TCHAR	  sep[8];
	NUMBERFMT fmt = { 0 };

	_sntprintf(digits, 32, _T("%I64u"), value);
	digits[31] = 0;

	if(!GetLocaleInfo(LOCALE_USER_DEFAULT, LOCALE_STHOUSAND, sep, 8))
		lstrcpy(sep, _T(","));

	fmt.Grouping		= 3;
	fmt.lpDecimalSep	= _T(".");
	fmt.lpThousandSep	= sep;

	if(!GetNumberFormat(LOCALE_USER_DEFAULT, 0, digits, &fmt, buf, cch))
		lstrcpyn(buf, digits, cch);
}

//
//	The line format, flagged when the document also has line endings of another kind
//
static void UpdateStatusBarLineFormat(UINT linebreaks_seen)
{
	UINT format = TextView_GetLineFormat(g_hwndTextView);

	SetStatusBarText(g_hwndStatusbar, STATUS_PART_LINEFMT, 0,
		(linebreaks_seen & ~format) ? _T(" %s, mixed") : _T(" %s"),
		LineFormatName(format));
}

static void UpdateStatusBarDocStats(void)
{
	TEXTVIEWDOCSTATS stats;
	TCHAR sizeText[32];
	TCHAR countText[32];
	TCHAR selText[32];

	if(g_hwndStatusbar == 0 || g_hwndTextView == 0)
		return;

	if(!TextView_GetDocStats(g_hwndTextView, &stats))
	{
		SetStatusBarText(g_hwndStatusbar, STATUS_PART_DOCSTATS, 0, _T(""));
		UpdateStatusBarLineFormat(0);
		return;
	}

	// edits and further line counting can turn up line endings of another kind
	UpdateStatusBarLineFormat(stats.linebreaks_seen);
	InfoWindowRefresh();

	// with a selection, show how much of the document it covers. UTF-8 and UTF-32
	// count characters once the file is indexed, and show bytes until then.
	if(stats.sel_byte_count != 0)
	{
		if(stats.char_count_known)
		{
			FormatCount(selText, sizeof(selText) / sizeof(selText[0]), stats.sel_char_count);
			FormatCount(countText, sizeof(countText) / sizeof(countText[0]), stats.char_count);

			SetStatusBarText(g_hwndStatusbar, STATUS_PART_DOCSTATS, 0, _T(" Selected %s of %s %s"),
				selText,
				countText,
				stats.char_count == 1 ? _T("character") : _T("characters"));
		}
		else
		{
			FormatCount(selText, sizeof(selText) / sizeof(selText[0]), stats.sel_byte_count);

			SetStatusBarText(g_hwndStatusbar, STATUS_PART_DOCSTATS, 0, _T(" Selected %s %s"),
				selText,
				stats.sel_byte_count == 1 ? _T("byte") : _T("bytes"));
		}

		return;
	}

	FormatByteSize(sizeText, sizeof(sizeText) / sizeof(sizeText[0]), stats.byte_count);

	if(stats.char_count_known)
	{
		FormatCount(countText, sizeof(countText) / sizeof(countText[0]), stats.char_count);

		SetStatusBarText(g_hwndStatusbar, STATUS_PART_DOCSTATS, 0, _T(" %s (%s %s)"),
			sizeText,
			countText,
			stats.char_count == 1 ? _T("character") : _T("characters"));
	}
	else
	{
		SetStatusBarText(g_hwndStatusbar, STATUS_PART_DOCSTATS, 0, _T(" %s"), sizeText);
	}
}

void UpdateStatusBarFileInfo(void)
{
	if(g_hwndStatusbar == 0 || g_hwndTextView == 0)
		return;

	SetStatusBarText(g_hwndStatusbar, STATUS_PART_ENCODING, 0, _T(" %s"),
		EncodingName((UINT)TextView_GetFormat(g_hwndTextView)));

	// also sets the line format pane
	UpdateStatusBarDocStats();
	UpdateLanguagePane();
}

void UpdateStatusBarCursorInfo(TVNCURSORINFO *ci)
{
	if(ci->fLineNoKnown)
	{
		SetStatusBarText(g_hwndStatusbar, STATUS_PART_CURSOR, 0, _T(" Ln %I64u, Col %I64u"),
			ci->nLineNo + 1,
			ci->nColumnNo + 1 );
	}
	else
	{
		SetStatusBarText(g_hwndStatusbar, STATUS_PART_CURSOR, 0, _T(" Ln ---, Col %I64u"),
			ci->nColumnNo + 1 );
	}
}

//
//	Show how far indexing has got: a link to start it, its progress as a link to
//	stop it, or nothing once the whole file is indexed
//
static void UpdateStatusBarIndex(const TVNINDEXINFO *info)
{
	TCHAR text[32] = _T("");

	if(g_hwndStatusbar == 0)
		return;

	if(info->fIndexing)
		wsprintf(text, _T("Indexing %u%%"), info->nPercent);
	else if(info->nPercent < 100)
		lstrcpy(text, _T("Index file"));

	SetStatusBarLink(g_hwndStatusbar, STATUS_PART_INDEX, text);
	InfoWindowRefresh();
}

//
//	Start indexing the rest of the file, or stop
//
static void ToggleIndexing(void)
{
	TVNINDEXINFO info;

	if(TextView_GetIndexInfo(g_hwndTextView, &info))
		TextView_IndexFile(g_hwndTextView, !info.fIndexing);
}

// How often to look for another program changing the open file
#define FILE_CHECK_TIMER	1
#define FILE_CHECK_MS		1000

// Line endings are converted in place up to this size: in memory, as one undo
// step. A larger file's are converted by Save As, which streams it to disk.
#define CONVERT_IN_PLACE_LIMIT	(64 * 1024 * 1024)

//
//	Make every line ending in the selection, or the whole file, nLineBreak
//
static void ConvertLineEndings(HWND hwnd, UINT nLineBreak)
{
	TEXTVIEWDOCSTATS stats;

	if(!TextView_GetDocStats(g_hwndTextView, &stats))
		return;

	if((stats.sel_byte_count ? stats.sel_byte_count : stats.byte_count) > CONVERT_IN_PLACE_LIMIT)
	{
		MessageBox(hwnd, _T("This file is too large to convert its line endings here.\r\n")
						 _T("Choose the line endings in Save As instead."), APP_TITLE, MB_ICONINFORMATION);
		NeatpadSaveFileAs(hwnd);
		return;
	}

	TextView_ConvertLineBreaks(g_hwndTextView, nLineBreak);
}

// Zooming steps by ZOOM_STEP percent, from ZOOM_MIN to ZOOM_MAX percent, as Notepad does
#define ZOOM_STEP	10
#define ZOOM_MIN	10
#define ZOOM_MAX	500

//
//	Zoom the text to nZoom percent of its font size, as near as the limits allow
//
static void SetZoom(LONG nZoom)
{
	nZoom = max(ZOOM_MIN, min(nZoom, ZOOM_MAX));

	if(nZoom != g_nZoom)
	{
		g_nZoom = nZoom;
		ApplyFonts();
		// shown only while it isn't 100%, as GNOME's: an empty pane takes no room
		if(g_nZoom == 100)
			SetStatusBarText(g_hwndStatusbar, STATUS_PART_ZOOM, 0, _T(""));
		else
			SetStatusBarText(g_hwndStatusbar, STATUS_PART_ZOOM, 0, _T(" %d%%"), g_nZoom);
	}
}

//
//	Zoom the text a step for each notch the wheel turned. A fine-grained wheel,
//	or pinching a touchpad, turns less than a notch at a time, so the rest is kept.
//
static void ZoomByWheel(int nDelta)
{
	static int nRest;

	nRest += nDelta;
	SetZoom(g_nZoom + nRest / WHEEL_DELTA * ZOOM_STEP);
	nRest %= WHEEL_DELTA;
}

//
//	About dialog-proc
//
LRESULT CALLBACK AboutDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	HICON	hIcon;
	HFONT	hFont;
	RECT	rect;
	HWND	hwndUrl;
	HWND	hwndStatic;
	
	switch(msg)
	{
	case WM_INITDIALOG:

		SendMessage(hwnd, WM_SETFONT, (WPARAM)g_hFont, 0);

		CenterWindow(hwnd);

		//
		//	Set the dialog-icon 
		//
		hIcon = (HICON)LoadImage(GetModuleHandle(0), MAKEINTRESOURCE(IDI_ICON1), IMAGE_ICON, 48, 48, 0);
		SendDlgItemMessage(hwnd, IDC_HEADER2, STM_SETIMAGE, IMAGE_ICON, (WPARAM)hIcon);

		//
		//	Get the current font for the dialog and create a BOLD version,
		//	set this as the AppName static-label's font
		//
		SetAboutVersionText(hwnd);
		hFont = CreateBoldFontFromHwnd(hwnd);
		SendDlgItemMessage(hwnd, IDC_ABOUT_APPNAME, WM_SETFONT, (WPARAM)hFont, 0);

		//
		//	Locate the existing static-control which displays our homepage
		//	Create a SysLink control right over the top of it (assuming current
		//	version of Windows supports it)
		//
		hwndStatic = GetDlgItem(hwnd, IDC_ABOUT_URL);
		GetClientRect(hwndStatic, &rect);
		MapWindowPoints(hwndStatic, hwnd, (POINT *)&rect, 2);

		hwndUrl = CreateWindow(WC_LINK, SYSLINK_STR, 
			WS_TABSTOP|WS_CHILD|WS_VISIBLE, 
			rect.left, rect.top, rect.right-rect.left, rect.bottom-rect.top,
			hwnd, 0, 0, 0
			);

		if(hwndUrl)
		{
			SendMessage(hwndUrl, WM_SETFONT, (WPARAM)hFont, 0);
			ShowWindow(hwndStatic, SW_HIDE);
		}

		return TRUE;

	case WM_NOTIFY:

		// Spawn the default web-browser when the SysLink control is clicked
		switch(((NMHDR *)lParam)->code)
		{
		case NM_CLICK: case NM_RETURN:
			ShellExecute(hwnd, _T("open"), WEBSITE_URL, 0, 0, SW_SHOWNORMAL);
			return 0;
		}

		break;

	case WM_CLOSE:

		EndDialog(hwnd, TRUE);
		return TRUE;

	case WM_COMMAND:

		if(LOWORD(wParam) == IDOK || LOWORD(wParam) == IDCANCEL)
			EndDialog(hwnd, TRUE);

		break;
	}

	return FALSE;
}

//
//	Display the About dialog-box
//
void ShowAboutDlg(HWND hwndParent)
{
	DialogBoxParam(0, MAKEINTRESOURCE(IDD_ABOUT), hwndParent, AboutDlgProc, 0);
	//DialogBoxWithFont(0, MAKEINTRESOURCE(IDD_ABOUT), hwndParent, AboutDlgProc, 0, _T("MetaCondNormal-Roman"), 9);//_T("Bell MT Bold"));
}



//
//	WM_NOTIFY handler for the TextView notification messages
//
UINT TextViewNotifyHandler(HWND hwnd, NMHDR *nmhdr)
{
	TVNINDEXINFO indexinfo;

	switch(nmhdr->code)
	{
	// document has changed due to text input / undo / redo, update
	// the main window-title to show an asterisk next to the filename
	case TVN_CHANGED:
        RecoveryChanged();

        if(g_szFileTitle[0])
		{
			BOOL fModified = TextView_GetModify(g_hwndTextView);

			if(fModified != g_fFileChanged)
			{
				SetWindowFileName(hwnd, g_szFileTitle, fModified);
				g_fFileChanged = fModified;
			}
		}

		UpdateStatusBarDocStats();

		// an edit can change how much of the file is indexed
		if(TextView_GetIndexInfo(g_hwndTextView, &indexinfo))
			UpdateStatusBarIndex(&indexinfo);

		break;

	// indexing has started, got further, or stopped
	case TVN_INDEX_CHANGE:
		UpdateStatusBarIndex((TVNINDEXINFO *)nmhdr);
		break;

	// cursor position has changed, update the statusbar info
	case TVN_CURSOR_CHANGE:

		// the caret moving also starts, extends or clears a selection
		UpdateStatusBarCursorInfo((TVNCURSORINFO *)nmhdr);
		UpdateStatusBarDocStats();
		break;

	// edit/insert mode changed
	case TVN_EDITMODE_CHANGE:
		break;

	default:
		break;
	}	

	return 0;
}

//
//	Generic WM_NOTIFY handler for all other messages
//
UINT NotifyHandler(HWND hwnd, NMHDR *nmhdr)
{
	switch(nmhdr->code)
	{
	case NM_DBLCLK:
		break;

	// the statusbar's indexing pane
	case NM_CLICK:
		if(nmhdr->hwndFrom == g_hwndStatusbar && ((NMMOUSE *)nmhdr)->dwItemSpec == STATUS_PART_INDEX)
			ToggleIndexing();
		else if(nmhdr->hwndFrom == g_hwndStatusbar)
			StatusBarClick(hwnd, (int)((NMMOUSE *)nmhdr)->dwItemSpec);
		break;

	default:
		break;
	}	

	return 0;
}

//
//	Where Ctrl+C, Ctrl+X, Ctrl+V, Del and Ctrl+A go: a bar's text box while it
//	has the focus, as the accelerators come before it sees its keys, or the text
//
static HWND EditTarget(void)
{
	HWND  hwnd = GetFocus();
	TCHAR name[16];

	if(hwnd && GetClassName(hwnd, name, ARRAYSIZE(name)) && lstrcmpi(name, _T("Edit")) == 0)
		return hwnd;

	return g_hwndTextView;
}

//
//	An empty, untitled document in place of this one
//
static void NewDocument(HWND hwnd)
{
	SetWindowFileName(hwnd, _T("Untitled"), FALSE);
	TextView_Clear(g_hwndTextView);
	RecoveryReset();
	ShowFileFormat(hwnd);

	g_szFileTitle[0] = '\0';
	g_fFileChanged   = FALSE;
	HideNotifyBar();
}

//
//	Another Neatpad, with an empty document: -new keeps it from restoring
//	the last session, which this one has
//
static void NewWindow(HWND hwnd)
{
	TCHAR exe[MAX_PATH];

	if(GetModuleFileName(0, exe, MAX_PATH) == 0)
		return;

	ShellExecute(hwnd, 0, exe, _T("-new"), 0, SW_SHOWNORMAL);
}

//
//	View > Style's palettes, in Options' order: their commands and PALETTE_* values
//
static const UINT g_paletteCommands[][2] = {
	{IDM_PALETTE_ADWAITA,	PALETTE_ADWAITA},
	{IDM_PALETTE_CLASSIC,	PALETTE_CLASSIC},
	{IDM_PALETTE_GITHUB,	PALETTE_GITHUB},
	{IDM_PALETTE_SOLARIZED,	PALETTE_SOLARIZED},
	{IDM_PALETTE_CUSTOM,	PALETTE_CUSTOM},
};

// Classic and Custom have no dark colours, so the style doesn't apply to them,
// as Options has it
static BOOL PaletteHasStyles(LONG palette)
{
	return palette == PALETTE_ADWAITA || palette == PALETTE_SOLARIZED || palette == PALETTE_GITHUB;
}

static void CheckStyleMenu(HMENU hMenu)
{
	BOOL	styles = PaletteHasStyles(GetPalette());
	UINT	id;
	int		i;

	if(!g_fHasCustomPalette)
		DeleteMenu(hMenu, IDM_PALETTE_CUSTOM, MF_BYCOMMAND);

	// with the chrome, the three styles are one row of swatches, as GNOME's;
	// without it, radio items
	if(!ChromeStyleSwitcher(hMenu, IDM_STYLE_SYSTEM, GetAppearanceStyle() - STYLE_SYSTEM, styles))
	{
		for(id = IDM_STYLE_SYSTEM; id <= IDM_STYLE_DARK; id++)
		{
			EnableMenuItem(hMenu, id, MF_BYCOMMAND | (styles ? MF_ENABLED : MF_GRAYED));
			CheckMenuItem(hMenu, id, MF_BYCOMMAND | MF_UNCHECKED);
		}

		if(styles)
			CheckMenuRadioItem(hMenu, IDM_STYLE_SYSTEM, IDM_STYLE_DARK,
				IDM_STYLE_SYSTEM + (GetAppearanceStyle() - STYLE_SYSTEM), MF_BYCOMMAND);
	}

	for(i = 0; i < ARRAYSIZE(g_paletteCommands); i++)
	{
		if((LONG)g_paletteCommands[i][1] == GetPalette())
			CheckMenuRadioItem(hMenu, IDM_PALETTE_ADWAITA,
				g_fHasCustomPalette ? IDM_PALETTE_CUSTOM : IDM_PALETTE_SOLARIZED,
				g_paletteCommands[i][0], MF_BYCOMMAND);
	}
}

//
//	WM_COMMAND message handler for main window
//
UINT CommandHandler(HWND hwnd, UINT nCtrlId, UINT nCtrlCode, HWND hwndFrom)
{
	if(nCtrlId >= IDM_RECENTFOLDER_FIRST && nCtrlId <= IDM_RECENTFOLDER_LAST)
	{
		OpenRecentFolder(nCtrlId);
		return 0;
	}

	if(nCtrlId >= IDM_RECENT_FIRST && nCtrlId <= IDM_RECENT_LAST)
	{
		OpenRecentFile(hwnd, nCtrlId);
		return 0;
	}

	switch(nCtrlId)
	{
	// Ctrl+W: this document closed, as GTK's, to an empty one, as a window keeps one
	case IDM_FILE_CLOSE:
	case IDM_FILE_NEW:

		if(!QuerySaveChanges(hwnd))
			return 0;

		NewDocument(hwnd);
		return 0;

	case IDM_FILE_NEWWINDOW:
		NewWindow(hwnd);
		return 0;

	// back to the file as saved, or an empty document, as the GTK app's
	case IDM_FILE_DISCARD:
		if(g_szFileTitle[0])
			RecoveryRevert(hwnd);
		else if(QueryDiscardChanges(hwnd))
			NewDocument(hwnd);

		return 0;

	case IDM_FILE_FOLLOW:
		if(NeatpadIsTailing())
			NeatpadStopTail(hwnd);
		else
			NeatpadTailFile(hwnd);

		return 0;
		
	case IDM_FILE_OPEN:
		{
            TCHAR filename[MAX_PATH], title[MAX_PATH];
            lstrcpy(filename, g_szFileName);
            lstrcpy(title, g_szFileTitle);
            // Commit the name only when the new document opens successfully.
            if (QuerySaveChanges(hwnd) && ShowOpenFileDlg(hwnd, filename, title))
                NeatpadOpenFile(hwnd, filename);
        }
		return 0;

	case IDM_RECENT_PREVIOUS:
		OpenPreviousFile(hwnd);
		return 0;

	case IDM_FILE_SAVE:
		NeatpadSaveFile(hwnd);
		return 0;

	case IDM_FILE_SAVEAS:
		NeatpadSaveFileAs(hwnd);
		return 0;
		
	/*case IDM_FILE_PRINT:
		
		DeleteDC(
			ShowPrintDlg(hwnd)
			);
		
		return 0;*/

	case IDM_FILE_EXIT:
		PostMessage(hwnd, WM_CLOSE, 0, 0);
		return 0;

	case IDM_RECENT_CLEAR:
		ClearRecentFiles();
		return 0;

	case IDM_EDIT_UNDO:	case WM_UNDO:
		SendMessage(g_hwndTextView, WM_UNDO, 0, 0);
		return 0;
		
	case IDM_EDIT_REDO:
		SendMessage(g_hwndTextView, TXM_REDO, 0, 0);
		return 0;
		
	case IDM_EDIT_COPY: case WM_COPY:	
		SendMessage(EditTarget(), WM_COPY, 0, 0);
		return 0;
		
	case IDM_EDIT_CUT: case WM_CUT:
		SendMessage(EditTarget(), WM_CUT, 0, 0);
		return 0;
		
	case IDM_EDIT_PASTE: case WM_PASTE:
		SendMessage(EditTarget(), WM_PASTE, 0, 0);
		return 0;
			
	case IDM_EDIT_DELETE: case WM_CLEAR:
		SendMessage(EditTarget(), WM_CLEAR, 0, 0);
		return 0;

	case IDM_EDIT_FIND:
		ToggleSearchBar(hwnd, FALSE);
		return 0;

	case IDM_EDIT_FINDNEXT:
		SearchBarFindNext(hwnd);
		return 0;

	case IDM_EDIT_FINDPREVIOUS:
		SearchBarFindPrevious(hwnd);
		return 0;
		
	case IDM_EDIT_REPLACE:

		// Ctrl+H in the folder panel shows hidden files
		if(SidebarHasFocus())
			SidebarToggleHidden();
		else
			ToggleSearchBar(hwnd, TRUE);

		return 0;

	case IDM_FILE_OPENFOLDER:
	case IDM_VIEW_FOLDERPANEL:
	case IDM_FILE_SHOWINEXPLORER:
		SidebarCommand(hwnd, nCtrlId);
		return 0;

	case IDM_EDIT_FINDINFILES:
		ShowFindInFiles(hwnd);
		return 0;

	case IDM_FILE_GOTOFILE:
		ShowGotoFile(hwnd);
		return 0;

	case IDM_EDIT_GOTO:
		ToggleGotoBar(hwnd);
		return 0;

	case IDM_EDIT_INDEXFILE:
		ToggleIndexing();
		return 0;


	case IDM_EDIT_SELECTALL:
		if(EditTarget() != g_hwndTextView)
			SendMessage(EditTarget(), EM_SETSEL, 0, -1);
		else
			TextView_SelectAll(g_hwndTextView);
		return 0;
		
	case IDM_VIEW_OPTIONS:
		ShowOptions(hwnd);
		return 0;
		
	case IDM_VIEW_LINENUMBERS:
		g_fLineNumbers = !g_fLineNumbers;
		TextView_SetStyleBool(g_hwndTextView, TXS_LINENUMBERS, g_fLineNumbers);
		return 0;
		
	// as GTK's style switcher: follow the system, light or dark
	case IDM_STYLE_SYSTEM:
	case IDM_STYLE_LIGHT:
	case IDM_STYLE_DARK:
		SetAppearanceStyle(STYLE_SYSTEM + (nCtrlId - IDM_STYLE_SYSTEM));
		SendMessage(hwnd, WM_SIZE, 0, 0);
		return 0;

	case IDM_PALETTE_ADWAITA:
	case IDM_PALETTE_CLASSIC:
	case IDM_PALETTE_GITHUB:
	case IDM_PALETTE_SOLARIZED:
	case IDM_PALETTE_CUSTOM:
		if(nCtrlId == IDM_PALETTE_CUSTOM && !g_fHasCustomPalette)
			return 0;

		SetPalette(g_paletteCommands[nCtrlId - IDM_PALETTE_ADWAITA][1]);
		SendMessage(hwnd, WM_SIZE, 0, 0);
		return 0;

	case IDM_VIEW_LONGLINES:
		g_fLongLines = !g_fLongLines;
		TextView_SetStyleBool(g_hwndTextView, TXS_LONGLINES, g_fLongLines);
		return 0;

	case ID_LINEENDINGS_ALWAYSSHOW:
	case ID_LINEENDINGS_HIGHLIGHTMALFORMED:
		g_fShowLineEndings = (nCtrlId == ID_LINEENDINGS_ALWAYSSHOW);
		TextView_SetStyleBool(g_hwndTextView, TXS_SHOWLINEENDINGS, g_fShowLineEndings);
		return 0;

	// normalizing converts stray line endings to the file's own format
	case ID_LINEENDINGS_NORMALISE:
		ConvertLineEndings(hwnd, TextView_GetLineFormat(g_hwndTextView));
		return 0;

	case ID_LINEENDINGS_CONVERTTOWINDOWS:
		ConvertLineEndings(hwnd, TXL_CRLF);
		return 0;

	case ID_LINEENDINGS_CONVERTTOLINUX:
		ConvertLineEndings(hwnd, TXL_LF);
		return 0;

	case ID_LINEENDINGS_CONVERTTOMAC:
		ConvertLineEndings(hwnd, TXL_CR);
		return 0;

	case ID_ZOOM_ZOOMIN:
		SetZoom(g_nZoom + ZOOM_STEP);
		return 0;

	case ID_ZOOM_ZOOMOUT:
		SetZoom(g_nZoom - ZOOM_STEP);
		return 0;

	case ID_ZOOM_RESTOREDEFAULTZOOM:
		SetZoom(100);
		return 0;
		
	/*case IDM_VIEW_STATUSBAR:
		g_fShowStatusbar = !g_fShowStatusbar;
		ShowWindow(g_hwndStatusbar, SW_HIDE);
		GetClientRect(hwnd, &rect);
		PostMessage(hwnd, WM_SIZE, 0, MAKEWPARAM(rect.right, rect.bottom));
		return 0;*/
		
	/*case IDM_VIEW_SAVEEXIT:
		g_fSaveOnExit = !g_fSaveOnExit;
		return 0;
		
	case IDM_VIEW_SAVENOW:
		SaveRegSettings();
		return 0;
	*/
		
	case IDM_HELP_ABOUT:
		ShowAboutDlg(hwnd);
		return 0;

	// the menu bar's (i), as the GTK app's header bar has it
	case IDM_DOCINFO:
		ShowInfoWindow(hwnd);
		return 0;

	default:
		return 0;
	}
}

//
//	Main window procedure
//
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	int width, height, heightsb, heightsrch, top = 0, left;
	HIMAGELIST hImgList;
	RECT rect;
	HDWP hdwp;
	NMHDR *nmhdr;
	TVNINDEXINFO indexinfo;

	switch(msg)
	{
	case WM_CREATE:
		SetWindowIcons(hwnd);
		g_hwndTextView  = CreateTextView(hwnd);
		g_hwndStatusbar = CreateStatusBar(hwnd);
		ChromeInit(hwnd, g_hwndStatusbar);
		ChromeMenuBarIcon(IDM_DOCINFO, 0xE946);
		ChromeStatusBarClickable(1 << STATUS_PART_ZOOM | 1 << STATUS_PART_LINEFMT | 1 << STATUS_PART_ENCODING | 1 << STATUS_PART_LANGUAGE);
		g_hwndSearchBar = CreateSearchBar(hwnd);
		g_hwndNotifyBar = CreateNotifyBar(hwnd);
		CreateSidebar(hwnd);
        LoadSyntaxDefinitions(g_hwndTextView);
		UpdateStatusBarFileInfo();

		SetTimer(hwnd, FILE_CHECK_TIMER, FILE_CHECK_MS, 0);

		TextView_SetContextMenu(g_hwndTextView, GetSubMenu(LoadMenu(GetModuleHandle(0),
			MAKEINTRESOURCE(IDR_EDITCONTEXT)), 0));

		// load the image list
		hImgList = ImageList_LoadImage(
			GetModuleHandle(0), 
			MAKEINTRESOURCE(IDB_BITMAP1), 
			16, 0, 
			RGB(255,0,255),
			IMAGE_BITMAP,
			LR_LOADTRANSPARENT|LR_CREATEDIBSECTION
			);
		
		TextView_SetImageList(g_hwndTextView, hImgList);

		// highlight specific lines with image-index "1"
		//TextView_SetLineImage(g_hwndTextView, 16, 1);
		//TextView_SetLineImage(g_hwndTextView, 5,  1);
		//TextView_SetLineImage(g_hwndTextView, 36, 1);
		//TextView_SetLineImage(g_hwndTextView, 11, 1);

		// tell windows that we can handle drag+drop'd files
		DragAcceptFiles(hwnd, TRUE);
		return 0;

	case WM_DROPFILES:
		HandleDropFiles(hwnd, (HDROP)wParam);
		return 0;

	// the TextView passes Ctrl+wheel up, to zoom
	case WM_MOUSEWHEEL:
		if(GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL)
			ZoomByWheel(GET_WHEEL_DELTA_WPARAM(wParam));

		return 0;

	case 0x02E0: // WM_DPICHANGED
		SetWindowIcons(hwnd);
		break;

	case WM_DESTROY:
        SaveWindowPosition(hwnd);
        PostQuitMessage(0);
		DeleteRuntimeFonts();
		return 0;

	//case WM_NCCALCSIZE:
	//	return NcCalcSize(hwnd, wParam, lParam);

    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
    case WM_THEMECHANGED:
        // the folder panel follows the palette
        if (g_hwndTextView)
            ApplyAppearancePalette();
        else
            SidebarThemeChanged();

        break;

	case WM_INITMENU:
		CheckMenuCommand((HMENU)wParam, IDM_VIEW_LINENUMBERS,	g_fLineNumbers);
		CheckMenuCommand((HMENU)wParam, IDM_VIEW_LONGLINES,		g_fLongLines);
		CheckMenuCommand((HMENU)wParam, IDM_VIEW_SAVEEXIT,		g_fSaveOnExit);
		CheckMenuCommand((HMENU)wParam, IDM_VIEW_STATUSBAR,		g_fShowStatusbar);
		CheckMenuCommand((HMENU)wParam, IDM_VIEW_FOLDERPANEL,	SidebarIsVisible());

		CheckStyleMenu((HMENU)wParam);

		CheckMenuRadioItem((HMENU)wParam,
			ID_LINEENDINGS_ALWAYSSHOW, ID_LINEENDINGS_HIGHLIGHTMALFORMED,
			g_fShowLineEndings ? ID_LINEENDINGS_ALWAYSSHOW : ID_LINEENDINGS_HIGHLIGHTMALFORMED,
			MF_BYCOMMAND);
		//CheckMenuCommand((HMENU)wParam, IDM_VIEW_SEARCHBAR,		g_hwndSearchBar ? TRUE : FALSE);

		EnableMenuCommand((HMENU)wParam, IDM_EDIT_UNDO,		TextView_CanUndo(g_hwndTextView));
		EnableMenuCommand((HMENU)wParam, IDM_FILE_DISCARD,	TextView_GetModify(g_hwndTextView));
		EnableMenuCommand((HMENU)wParam, IDM_FILE_FOLLOW,	g_szFileTitle[0] != '\0');
		CheckMenuCommand((HMENU)wParam, IDM_FILE_FOLLOW,	NeatpadIsTailing());

		// checked while indexing runs
		if(TextView_GetIndexInfo(g_hwndTextView, &indexinfo))
		{
			EnableMenuCommand((HMENU)wParam, IDM_EDIT_INDEXFILE, indexinfo.nPercent < 100);
			CheckMenuCommand((HMENU)wParam, IDM_EDIT_INDEXFILE, indexinfo.fIndexing);
		}

		EnableMenuCommand((HMENU)wParam, IDM_EDIT_REDO,		TextView_CanRedo(g_hwndTextView));
		EnableMenuCommand((HMENU)wParam, IDM_EDIT_PASTE,	IsClipboardFormatAvailable(CF_TEXT));
		EnableMenuCommand((HMENU)wParam, IDM_EDIT_COPY,		TextView_GetSelSize(g_hwndTextView) != 0);
		EnableMenuCommand((HMENU)wParam, IDM_EDIT_CUT,		TextView_GetSelSize(g_hwndTextView) != 0);
		EnableMenuCommand((HMENU)wParam, IDM_EDIT_DELETE,	TextView_GetSelSize(g_hwndTextView) != 0);
		UpdateRecentMenu((HMENU)wParam);

		return 0;

	case WM_TIMER:
		if(wParam == FILE_CHECK_TIMER)
        {
            CheckFileChange();
            RecoveryTick();
        }

        return 0;

	case WM_ENABLE:

		// keep the modeless find/replace dialog in the same enabled state as the main window
		EnableWindow(g_hwndSearchDlg, (BOOL)wParam);
		EnableWindow(g_hwndSearchBar, (BOOL)wParam);
		EnableWindow(g_hwndNotifyBar, (BOOL)wParam);
		return 0;

	case WM_MENUSELECT:
		StatusBarMenuSelect(hwnd, g_hwndStatusbar, wParam, lParam);
		return 0;

	case WM_NOTIFY:
		nmhdr = (NMHDR *)lParam;
		
		if(nmhdr->hwndFrom == g_hwndTextView)
			return TextViewNotifyHandler(hwnd, nmhdr);
		else
			return NotifyHandler(hwnd, nmhdr);

	case WM_COMMAND:
		return CommandHandler(hwnd, LOWORD(wParam), HIWORD(wParam), (HWND)lParam);

	case WM_DRAWITEM:

		// the statusbar's link panes
		if(((DRAWITEMSTRUCT *)lParam)->hwndItem == g_hwndStatusbar)
			return DrawStatusBarLink((DRAWITEMSTRUCT *)lParam);

		break;

	case WM_SETCURSOR:

		// a hand over the statusbar's links
		if((HWND)wParam == g_hwndStatusbar && LOWORD(lParam) == HTCLIENT)
		{
			POINT pt;

			GetCursorPos(&pt);
			ScreenToClient(g_hwndStatusbar, &pt);

			if(StatusBarLinkAt(g_hwndStatusbar, pt))
			{
				SetCursor(LoadCursor(NULL, IDC_HAND));
				return TRUE;
			}
		}

		break;

	case WM_SETFOCUS:
		SetFocus(g_hwndTextView);
		return 0;

	case WM_CLOSE:

        // Keep unsaved work for next time. A failed checkpoint asks the user
        // to save/discard/cancel instead of silently losing their last edits.
        if (!RecoveryClose() && !QuerySaveChanges(hwnd))
            return 0;

		DestroyWindow(hwnd);
        RecoveryShutdown();
        return 0;

	case WM_SIZE:

		// resize the TextView, the bars above and below it, and the StatusBar to fit within the main window's client area
		GetClientRect(hwnd, &rect);
		width  = rect.right - rect.left;
		height = rect.bottom - rect.top;
		
		GetWindowRect(g_hwndStatusbar, &rect);
		heightsb = rect.bottom-rect.top;

		hdwp = BeginDeferWindowPos(5);
		
		if(g_fShowStatusbar)
		{
			DeferWindowPos(hdwp, g_hwndStatusbar, 0, 0, height - heightsb, width, heightsb, SWP_SHOWWINDOW);
			height -= heightsb;
		}
        else
        {
            DeferWindowPos(hdwp, g_hwndStatusbar, 0, 0, 0, 0, 0,
                           SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }

		if(SearchBarIsVisible())
		{
			heightsrch = SearchBarHeight();
			DeferWindowPos(hdwp, g_hwndSearchBar, 0, 0, height - heightsrch, width, heightsrch, SWP_SHOWWINDOW);
			height -= heightsrch;
		}

		height -= GotoBarLayout(hdwp, width, height);
		height -= FindInFilesLayout(hdwp, width, height);

		// the notification bar across the top
		if(NotifyBarIsVisible())
		{
			top = NotifyBarHeight();
			DeferWindowPos(hdwp, g_hwndNotifyBar, 0, 0, 0, width, top, SWP_SHOWWINDOW);
			height -= top;
		}

		// the folder panel down the left
		left = SidebarLayout(hdwp, top, width, height);

		DeferWindowPos(hdwp, g_hwndTextView, 0, left, top, width - left, height, SWP_SHOWWINDOW);
		//MoveWindow(g_hwndTextView, 0, 0, width, height, TRUE);

		EndDeferWindowPos(hdwp);

		SetStatusBarParts(g_hwndStatusbar);

		return 0;

	}
	return DefWindowProc(hwnd, msg, wParam, lParam);
}

//
//	Register main window class
//
void InitMainWnd()
{
	WNDCLASSEX wcx;
	HANDLE hInst = GetModuleHandle(0);

	// Window class for the main application parent window
	wcx.cbSize			= sizeof(wcx);
	wcx.style			= CS_OWNDC;
	wcx.lpfnWndProc		= WndProc;
	wcx.cbClsExtra		= 0;
	wcx.cbWndExtra		= 0;
	wcx.hInstance		= hInst;
	wcx.hCursor			= LoadCursor (NULL, IDC_ARROW);
	wcx.hbrBackground	= (HBRUSH)0;
	wcx.lpszMenuName	= MAKEINTRESOURCE(IDR_MAINMENU);
	wcx.lpszClassName	= g_szAppName;
	wcx.hIcon			= LoadImage(hInst, MAKEINTRESOURCE(IDI_ICON1), IMAGE_ICON, 32, 32, LR_CREATEDIBSECTION);
	wcx.hIconSm			= LoadImage(hInst, MAKEINTRESOURCE(IDI_ICON1), IMAGE_ICON, 16, 16, LR_CREATEDIBSECTION);

	RegisterClassEx(&wcx);
}

//
//	Create a top-level window
//
HWND CreateMainWnd()
{
	return CreateWindowEx(0,
				g_szAppName,			// window class name
				g_szAppName,			// window caption
				WS_OVERLAPPEDWINDOW,//|WS_CLIPCHILDREN,
				CW_USEDEFAULT,			// initial x position
				CW_USEDEFAULT,			// initial y position
				CW_USEDEFAULT,			// initial x size
				CW_USEDEFAULT,			// initial y size
				NULL,					// parent window handle
				NULL,					// use window class menu
				GetModuleHandle(0),		// program instance handle
				NULL);					// creation parameters
}

TCHAR * GetArg(TCHAR *ptr, TCHAR *buf, int len)
{
	int i  = 0;
	int ch;

	// make sure there's something to parse
	if(ptr == 0 || *ptr == '\0')
	{
		*buf = '\0';
		return 0;
	}

	ch = *ptr++;

	// skip leading whitespace
	while(ch == ' ' || ch == '\t')
		ch = *ptr++;

	// quoted filenames
	if(ch == '\"')
	{
		ch = *ptr++;
		while(i < len - 1 && ch && ch != '\"')
		{
			buf[i++] = ch;
			if(ch = *ptr) *ptr++;
		}
	}
	// grab a token
	else
	{
		while(i < len - 1 && ch && ch != ' ' && ch != '\t')
		{
			buf[i++] = ch;
			if(ch = *ptr) *ptr++;
		}
	}

	buf[i] = '\0';

	// skip trailing whitespace
	while(*ptr == ' ' || *ptr == '\t')
		ptr++;

	return ptr;
}

//
//	Entry-point for text-editor application
//
int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR lpCmdLine, int iShowCmd)
{
	MSG			msg;
	HACCEL		hAccel;
	//TCHAR		*pszCmdlineFile = 0;
	TCHAR		arg[MAX_PATH];
	TCHAR		folder[MAX_PATH] = _T("");
	BOOL		fNewDocument = FALSE;

	//
	// get the first commandline argument
	//
	TCHAR *pszCmdline = GetArg(GetCommandLineW(), arg, MAX_PATH);

	// check if we have any options
	if(pszCmdline && *pszCmdline == '-')
	{
		pszCmdline = GetArg(pszCmdline, arg, MAX_PATH);

        // New Window's: an empty document, not the last session
        if (lstrcmpi(arg, _T("-new")) == 0)
        {
            fNewDocument = TRUE;
        }
        // a folder's New Window: an empty document, the folder in the panel
        else if (lstrcmpi(arg, _T("-folder")) == 0)
        {
            pszCmdline   = GetArg(pszCmdline, arg, MAX_PATH);
            fNewDocument = TRUE;

            if (arg[0] && GetFullPathName(arg, MAX_PATH, folder, 0) == 0)
                folder[0] = 0;
        }
        // image-file-execute-options
        else if (lstrcmpi(arg, _T("-ifeo")) == 0)
        {
			// skip notepad.exe
			pszCmdline = GetArg(pszCmdline, arg, MAX_PATH);
		}
		// unrecognised option
		else
		{
		}
	}


	// default to the built-in resources
	g_hResourceModule = hInst;

	OleInitialize(0);

	// initialize window classes
	InitMainWnd();
	InitTextView();

	LoadRegSettings();

	// no folder panel, unless a folder's given, or a plain start with
	// Remember Last Folder: the recent folders reopen one. A new window's
	// folder isn't kept for the next start; a plain start's or a file's is
	g_fSidebarKept = !fNewDocument;

	if(fNewDocument || (pszCmdline && *pszCmdline) || !g_fRememberFolder)
		lstrcpyn(g_szSidebarFolder, folder, MAX_PATH);

	g_fSidebarShown = g_szSidebarFolder[0] != 0;

	// create the main window!
	g_hwndMain = CreateMainWnd();

	// before opening a file: the settings say how it's opened
	ApplyRegSettings();

	// open file specified on commmand line
	if(pszCmdline && *pszCmdline)
	{
		// check to see if it's a quoted filename
		if(*pszCmdline == '\"')
		{
			GetArg(pszCmdline, arg, MAX_PATH);
			pszCmdline = arg;
		}

		NeatpadOpenFile(g_hwndMain, pszCmdline);
	}
	// automatically create new document if none specified
	else
	{
        SendMessage(g_hwndMain, WM_COMMAND, IDM_FILE_NEW, 0);

        if (!fNewDocument)
            RecoveryRestore(g_hwndMain);
    }

    iShowCmd = RestoreWindowPosition(g_hwndMain, iShowCmd);
    ShowWindow(g_hwndMain, iShowCmd);

	//
	// load keyboard accelerator table
	//
	hAccel = LoadAccelerators(g_hResourceModule, MAKEINTRESOURCE(IDR_ACCELERATOR1));

	
	//
	// message-loop
	//
	while(GetMessage(&msg, NULL, 0, 0) > 0)
	{
		if(!GotoFileMessage(&msg) && !SidebarMessage(&msg) && !TranslateAccelerator(g_hwndMain, hAccel, &msg))
		{
			if((!SearchBarIsVisible() || !IsDialogMessage(g_hwndSearchBar, &msg)) && !GotoBarMessage(&msg) && !FindInFilesMessage(&msg) &&
				(!IsWindow(g_hwndSearchDlg) || !IsDialogMessage(g_hwndSearchDlg, &msg)))
			{
				TranslateMessage(&msg);
				DispatchMessage(&msg);
			}
		}
	}

	if(g_fSaveOnExit)
		SaveRegSettings();

	OleUninitialize();
	ExitProcess(0);
	return 0;
}
