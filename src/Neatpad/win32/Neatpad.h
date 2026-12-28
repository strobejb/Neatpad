// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

#ifndef NEATPAD_INCLUDED
#define NEATPAD_INCLUDED

#ifdef __cplusplus
extern "C" {
#endif


#define APP_TITLE   _T("Neatpad")

#define WEBSITE_STR _T("www.catch22.net")
#define WEBSITE_URL _T("https://") WEBSITE_STR
#define SYSLINK_STR _T("<A HREF=\"") WEBSITE_URL _T("\">") WEBSITE_STR _T("</A>")


//
//	Global variables used for Neatpad settings
//
extern BOOL		g_fLineNumbers;
extern BOOL		g_fLongLines;
extern BOOL     g_fChangeIndicators;
extern BOOL     g_fHighlightChanges;
extern BOOL     g_fMatchBrackets;
extern BOOL     g_fMismatchedWhitespace;
extern BOOL     g_fSelectedWhitespace;
extern BOOL		g_fRestoreSession;
extern int		g_nLongLineLimit;
extern BOOL		g_nHLCurLine;
extern BOOL		g_fShowLineEndings;
extern BOOL		g_fShowStatusbar;
extern BOOL		g_fSearchMatchCase;
extern BOOL		g_fSearchWholeWord;
extern BOOL		g_fSearchRegex;			// a search starting with '/' is a regular expression
extern LONG     g_nFilterContext;
extern LONG     g_nTabWidth;
extern TCHAR    g_szSidebarFolder[];
extern LONG     g_nSidebarWidth;
extern BOOL     g_fSidebarShown;
extern BOOL     g_fSidebarHidden;
extern BOOL     g_fRememberFolder;
extern BOOL     g_fDiscoverSettings;
extern BOOL     g_fSidebarKept;
extern BOOL     g_fSidebarUsed;
extern BOOL     g_fInsertSpaces;
extern BOOL     g_fAutoIndent;

#define MAX_LINE_SPACING 40
#define DEFAULT_EDITOR_FONT _T("Courier New")
#define DEFAULT_EDITOR_FONT_SIZE 10

enum
{
    STYLE_SYSTEM,
    STYLE_LIGHT,
    STYLE_DARK
};

extern BOOL g_fHasCustomPalette;

// the editor's font and line spacing (Options.c), as Preferences changes them
extern LONG  g_nFontSize;
extern BOOL  g_fFontBold;
extern BOOL  g_fFontItalic;
extern TCHAR g_szFontName[LF_FACESIZE];
extern LONG  g_nLineSpacing;

//	Global runtime variables
extern HWND		g_hwndTextView;
extern HWND		g_hwndMain;
extern HFONT	g_hFont;
extern LONG		g_nZoom;		// the text's zoom, in percent of the font size
extern TCHAR	g_szFileName[];
extern TCHAR	g_szFileTitle[];
extern BOOL		g_fFileChanged;
extern HINSTANCE g_hResourceModule;

//
//	Global functions
//
void	SetWindowFileName(HWND hwnd, TCHAR *szFileName, BOOL fModified);
HFONT	EasyCreateFont(int nPointSize, BOOL fBold, DWORD dwQuality, TCHAR *szFace);
HDC		ShowPrintDlg(HWND hwndParent);

//
//	Options.c functions
//
void ApplyRegSettings();
void RestoreDefaultSettings(void);
void ApplyAppearancePalette();
void ApplyEditorPalette(HWND view, const TCHAR *palette, LONG style);
HFONT CreateEditorFont(const TCHAR *face, int points, BOOL bold, BOOL italic, int zoom);
void ApplyFonts();
LONG GetAppearanceStyle(void);
void SetAppearanceStyle(LONG style);
const TCHAR *GetPalette(void);
void SetPalette(const TCHAR *palette);
// Options.c: the settings file, settings.ini, opened and closed (IniFile.h)
BOOL AppDataFolder(TCHAR *out, const TCHAR *sub, BOOL fCreate);
struct INIFILE *SettingsOpen(void);
void SettingsClose(struct INIFILE *ini, BOOL fSave);
void LoadRegSettings();
void SaveRegSettings();
void DeleteRuntimeFonts();
void AddRecentFile(TCHAR *szFileName);
BOOL OpenRecentFile(HWND hwnd, UINT nCommandId);
BOOL OpenRecentStore(HWND hwnd, UINT nCommandId);
BOOL OpenPreviousFile(HWND hwnd);
void ClearRecentFiles();
void UpdateRecentMenu(HMENU hMenu);
void AddRecentFolder(const TCHAR *path);
void OpenRecentFolder(UINT nCommandId);
const TCHAR *LastRecentFolder(void);
BOOL SetExplorerContextMenu(BOOL fAddToMenu);
BOOL IsExplorerContextMenuEnabled(void);

//
//	OpenSave.c functions
//
// How to save: as the file is now, or as chosen in the Save As dialog
typedef struct
{
	UINT	nEncoding;		// NCP_*
	BOOL	fBom;			// write the encoding's byte-order mark
	UINT	nLineBreak;		// TXL_CR, TXL_LF or TXL_CRLF; 0 keeps them as they are
} SAVEOPTIONS;

BOOL DoOpenFile(HWND hwndMain, TCHAR *szFileName, TCHAR *szFileTitle);
BOOL DoSaveFile(HWND hwndMain, TCHAR *szFileName, TCHAR *szFileTitle, const SAVEOPTIONS *pOptions);
BOOL ShowOpenFileDlg(HWND hwnd, TCHAR *pstrFileName, TCHAR *pstrTitleName);
BOOL ShowSaveFileDlg(HWND hwnd, TCHAR *pstrFileName, TCHAR *pstrTitleName, SAVEOPTIONS *pOptions);
void HandleDropFiles(HWND hwnd, HDROP hDrop);
BOOL NeatpadOpenFile(HWND hwnd, TCHAR *szFile);
void ShowFileFormat(HWND hwndMain);
BOOL NeatpadSaveFile(HWND hwnd);
BOOL NeatpadSaveFileAs(HWND hwnd);
BOOL NeatpadSaveFileAsWith(HWND hwnd, const SAVEOPTIONS *initial);
BOOL NeatpadReloadFile(HWND hwnd);
BOOL NeatpadTailFile(HWND hwnd);
BOOL NeatpadStopTail(HWND hwnd);
BOOL NeatpadIsTailing(void);
BOOL QueryDiscardChanges(HWND hwnd);
BOOL QuerySaveChanges(HWND hwnd);
UINT FmtErrorMsg(HWND hwnd, DWORD dwMsgBoxType, DWORD dwError, TCHAR *szFmt, ...);
void CheckFileChange(void);
void ShowRecoveredFile(HWND hwnd, const TCHAR *filename);

void RecoveryChanged(void);
void RecoveryTick(void);
void RecoveryReset(void);
void RecoverySaved(void);
BOOL RecoveryBeforeSave(void);
BOOL RecoveryClose(void);
void RecoveryShutdown(void);
BOOL RecoveryRestore(HWND hwnd);

// An unsaved document kept: its store, and the file it's for ("" untitled)
#define RECOVERY_LIST_MAX 64

typedef struct
{
    TCHAR    directory[MAX_PATH];
    TCHAR    filename[MAX_PATH];
    FILETIME time;
    BOOL     named; // its file could be read from the store
} RECOVERYSTORE;

int  RecoveryList(RECOVERYSTORE *stores, int max);
BOOL RecoveryStoreFor(const TCHAR *filename, TCHAR *directory);
BOOL RecoveryRestoreStore(HWND hwnd, const TCHAR *directory);
BOOL RecoveryDiscardStore(const TCHAR *directory);
void RecoveryRevert(HWND hwnd);

//
//	NeatUtils.c functions
//
BOOL ResolveShortcut(TCHAR *pszShortcut, TCHAR *pszFilePath, int nPathLen);
void SaveWindowPosition(HWND hwnd);
int  RestoreWindowPosition(HWND hwnd, int showCmd);

BOOL CheckMenuCommand(HMENU hMenu, int nCommandId, BOOL fChecked);
BOOL EnableMenuCommand(HMENU hmenu, int nCommandId, BOOL fEnable);
BOOL EnableDlgItem(HWND hDlg, UINT nCommandId, BOOL fEnable);
void CenterWindow(HWND hwnd);
BOOL EnableDialogTheme(HWND hwnd);


HFONT EasyCreateFont(int nPointSize, BOOL fBold, DWORD dwQuality, TCHAR *szFace);
int	  PointsToLogical(int nPointSize);
HFONT CreateBoldFontFromHwnd(HWND hwnd);

//
//	Search.c functions
//
#define FIND_PAGE 0
#define REPLACE_PAGE 1
#define GOTO_PAGE 2
HWND ShowFindDlg(HWND hwndParent, UINT nPage);

//
//	SearchBar.c functions
//
HWND CreateSearchBar(HWND hwndParent);
HWND ShowSearchBar(HWND hwndParent);
void ToggleSearchBar(HWND hwndParent, BOOL fReplace);
void HideSearchBar(void);
int  SearchBarHeight(void);
BOOL SearchBarIsVisible(void);
UINT SearchBarFindNext(HWND hwndParent);
UINT SearchBarFindPrevious(HWND hwndParent);

//
//	GotoBar.c functions
//
void ToggleGotoBar(HWND hwndParent);
void HideGotoBar(void);
int  GotoBarLayout(HDWP hdwp, int width, int bottom);
BOOL GotoBarMessage(MSG *msg);

//
//	GotoFile.c functions: Go to File (Ctrl+P), the folder's files found by name
//
void ShowGotoFile(HWND hwndMain);
BOOL GotoFileMessage(MSG *msg);

//
//	FindInFiles.c functions: Find in Files (Ctrl+Shift+F), a bar like the search bar
//
void ShowFindInFiles(HWND hwndMain);
void HideFindInFiles(void);
int  FindInFilesLayout(HDWP hdwp, int width, int bottom);
BOOL FindInFilesMessage(MSG *msg);
void FindInFilesThemeChanged(void);

//
//	Syntax.c functions
//
void LoadSyntaxDefinitions(HWND hwndTextView);

//
//	Language.c functions
//
void UpdateLanguagePane(void);
void ShowLanguageMenu(HWND hwnd);
void CurrentLanguageName(TCHAR *name);

//
//	StatusMenus.c functions: the status bar's panes, clicked
//
void StatusBarClick(HWND hwnd, int part);
void StatusMenuAt(HWND hwnd, int part, const RECT *below);
UINT TrackPaneMenu(HWND hwnd, HMENU menu, int part);

//
//	About.c functions: Help > About, as GNOME's
//
void ShowAboutDlg(HWND hwndParent);

//
//	Preferences.c functions: View > Preferences, as GNOME's
//
void ShowPreferences(HWND hwndParent);

//
//	Shortcuts.c functions: Help > Keyboard Shortcuts, as GNOME's
//
void ShowShortcutsDlg(HWND hwndParent);

//
//	InfoWindow.c functions: the document's information, from the menu bar's (i)
//
void ShowInfoWindow(HWND hwndMain);
void InfoWindowRefresh(void);

//
//	Utf8.c functions: text and paths for FileSearch, which has them in UTF-8
//
BOOL Utf8FromText(const WCHAR *text, char *utf8, int size);
BOOL TextFromUtf8(const char *utf8, WCHAR *text, int cch);
BOOL Utf8FromPath(const WCHAR *path, char *utf8, int size);
BOOL PathFromUtf8(const char *utf8, WCHAR *path, int cch);

//
//	Sidebar.c functions: the folder panel
//
HWND CreateSidebar(HWND hwndParent);
int  SidebarLayout(HDWP hdwp, int top, int width, int height);
void SidebarShowFile(const TCHAR *path);
void SidebarCommand(HWND hwnd, UINT id);
void SidebarToggleHidden(void);
BOOL SidebarOpenFolder(const TCHAR *path);
BOOL SidebarIsVisible(void);
BOOL SidebarHasFocus(void);
BOOL SidebarMessage(MSG *msg);
void SidebarShowResults(HWND hwndResults);
void SidebarColours(COLORREF *back, COLORREF *dim, COLORREF *text);
void SidebarThemeChanged(void);

//
//	SidebarIcons.c functions: the folder panel's symbolic icons
//
enum
{
    SIDEBAR_ICON_FOLDER,
    SIDEBAR_ICON_FOLDEROPEN,
    SIDEBAR_ICON_FILE,
    SIDEBAR_ICON_CODE,
    SIDEBAR_ICON_IMAGE,
    SIDEBAR_ICON_COLLAPSED, // the chevrons, drawn by the panel
    SIDEBAR_ICON_EXPANDED,
    SIDEBAR_ICON_MORE, // a row's menu button, as GNOME's view-more
    SIDEBAR_ICONS
};

// a HIMAGELIST, without needing commctrl.h here
struct _IMAGELIST *CreateSidebarIcons(int size, COLORREF dim, COLORREF bright);
int                SidebarFileIcon(const TCHAR *name);

//
//	NotifyBar.c functions
//
#define NOTIFY_CHANGED	1	// another program has changed the open file
#define NOTIFY_DELETED	2	// or deleted it
#define NOTIFY_READONLY	3	// or is writing it, so it opened read-only
#define NOTIFY_TAILING	4	// the file is being followed as it grows
#define NOTIFY_RECOVERED 5
#define NOTIFY_RECOVERED_UNTITLED 6
#define NOTIFY_RECOVERY_WRITE_FAILED 7
#define NOTIFY_RECOVERY_READ_FAILED 8
#define NOTIFY_RECOVERY_ORIGINAL_CHANGED 9
#define NOTIFY_SESSION_RESTORED 10
#define NOTIFY_SESSION_RESTORED_UNTITLED 11
#define NOTIFY_RECOVERY_DISCARDED 12 // a file's kept changes, made to it as it was

    HWND CreateNotifyBar(HWND hwndParent);
    void ShowNotifyBar(UINT nNotice);
    void HideNotifyBar(void);
    int  NotifyBarHeight(void);
    BOOL NotifyBarIsVisible(void);

    //
    //	Toolbars.c functions
    //
    HWND  CreateStatusBar(HWND hwndParent);
    HFONT StatusBarFont(void);
    void  SetStatusBarParts(HWND hwndSB);
    int   StatusBarMenuSelect(HWND hwnd, HWND hwndSB, WPARAM wParam, LPARAM lParam);
    void  SetStatusBarText(HWND hwndSB, UINT nPart, UINT uStyle, TCHAR *fmt, ...);
    void  SetStatusBarLink(HWND hwndSB, UINT nPart, TCHAR *text);
    void  FormatCount(TCHAR *buf, int cch, unsigned __int64 value);
    void  FormatByteSize(TCHAR *buf, size_t cch, unsigned __int64 bytes);
    TCHAR *EncodingName(UINT format);
    TCHAR *LineFormatName(UINT format);
    void  SetWindowIcons(HWND hwnd);
    BOOL  DrawStatusBarLink(const DRAWITEMSTRUCT *dis);
    BOOL  StatusBarLinkAt(HWND hwndSB, POINT pt);
    void  UpdateStatusBarFileInfo(void);

#define STATUS_PART_CURSOR		0
#define STATUS_PART_DOCSTATS	1
#define STATUS_PART_MESSAGE		2
#define STATUS_PART_EDITMODE	STATUS_PART_DOCSTATS
#define STATUS_PART_INDEX		3
#define STATUS_PART_ZOOM		4
#define STATUS_PART_LINEFMT		5
#define STATUS_PART_ENCODING	6
#define STATUS_PART_LANGUAGE	7

#ifdef __cplusplus
}
#endif

#endif
