// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		Sidebar.c
//
//	PURPOSE:	The folder panel, left of the text: a tree of a folder's files,
//				folders first, in name order, with hidden files and backups
//				left out unless Show Hidden Files (Ctrl+H in the panel) says.
//				A folder is read as it's opened, and the open ones are read
//				again as the folder changes. A splitter at the panel's right
//				edge sizes it. As the GTK app's sidebar.c.
//
#define STRICT

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <tchar.h>
#include <stdlib.h>
#include "../../TextView/TextView.h"
#include "chrome/OverScroll.h"
#include "Neatpad.h"
#include "resource.h"

#pragma comment(lib, "shlwapi.lib")

#define SIDEBAR_CLASS _T("NeatpadSidebar")
#define TREEBOX_CLASS _T("NeatpadSidebarTree")

// the splitter at the panel's right edge, and the least room either side of it
#define SPLITTER_WIDTH 5
#define MIN_SIDEBAR_WIDTH 100
#define MIN_TEXT_WIDTH 150

// the watching thread says the folder changed; the name of a new item was typed
#define WM_SIDEBAR_CHANGED (WM_APP + 1)
#define WM_SIDEBAR_CREATE (WM_APP + 2)

// changes are taken in once they've stopped for this long, in milliseconds
#define REFRESH_TIMER 1
#define REFRESH_DELAY 300

// the panel's context menu
enum
{
    IDM_SIDEBAR_OPEN = 1,
    IDM_SIDEBAR_NEWWINDOW,
    IDM_SIDEBAR_NEWFILE,
    IDM_SIDEBAR_NEWFOLDER,
    IDM_SIDEBAR_EXPLORER,
    IDM_SIDEBAR_COPYPATH,
    IDM_SIDEBAR_OPENFOLDER,
    IDM_SIDEBAR_HIDDEN,
    IDM_SIDEBAR_CLOSE,
    IDM_SIDEBAR_GOTOFILE,
    IDM_SIDEBAR_FINDINFILES,
};

// what a folder holds, as the tree shows it
typedef struct
{
    TCHAR name[MAX_PATH];
    BOOL  folder;
} ENTRY;

static HWND  g_hwndPanel;
static HWND  g_hwndTreeBox; // holds the tree, and cuts off its own scrollbar
static HWND  g_hwndResults; // Find in Files' matches, in the tree's place while its bar is open
static HWND  g_hwndTree;
static HFONT g_hPanelFont;
static BOOL  g_fDragging;

// the symbolic icons (SidebarIcons.c), or 0 for the system's coloured ones
static HIMAGELIST g_hIcons;

// With the symbolic icons the panel draws each row's chevron and icon itself
// (DrawRowIcons), as GNOME's are, in the room the tree leaves for its image:
// a column for the chevron, a gap, the icon, then a gap before the name. The
// tree has no buttons of its own then, and its image list is blank.
static HIMAGELIST g_hBlankIcons;
static int        g_nChevronColumn;
static int        g_nIconGap;
static int        g_nNameGap;

// the palette's colours: the panel's background, and its splitter line
static COLORREF g_rgbPanel    = RGB(255, 255, 255);
static COLORREF g_rgbSplitter = RGB(227, 227, 227);
static COLORREF g_rgbDim      = RGB(128, 128, 128); // the line numbers' colour
static COLORREF g_rgbText     = RGB(64, 64, 64);    // the tree's text
static int      g_nTreeTheme  = -1; // the tree's theme: 1 dark, 0 light, -1 not set

// the window's file, whose folders' icons are in the text's colour
static TCHAR g_szLitPath[MAX_PATH];

// the folder's watcher: its thread, the event that stops it, and the folder
static HANDLE g_hWatchThread;
static HANDLE g_hWatchStop;
static TCHAR  g_szWatchFolder[MAX_PATH];

// a new file or folder: its item while its name is typed, where it goes, and its name
static HTREEITEM g_hNewItem;
static HTREEITEM g_hNewParent;
static BOOL      g_fNewFolder;
static TCHAR     g_szNewName[MAX_PATH];

//
//	The tree's items: each one's name is its text, and its lParam says whether
//	it's a folder. The root is the folder itself.
//
static BOOL IsFolderItem(HTREEITEM item)
{
    TVITEM tvi = {0};

    tvi.mask  = TVIF_PARAM;
    tvi.hItem = item;

    return TreeView_GetItem(g_hwndTree, &tvi) && tvi.lParam != 0;
}

static void ItemText(HTREEITEM item, TCHAR *text)
{
    TVITEM tvi = {0};

    tvi.mask       = TVIF_TEXT;
    tvi.hItem      = item;
    tvi.pszText    = text;
    tvi.cchTextMax = MAX_PATH;
    text[0]        = 0;

    TreeView_GetItem(g_hwndTree, &tvi);
}

// An item's full path, in path (MAX_PATH characters): FALSE if it doesn't fit
static BOOL ItemPath(HTREEITEM item, TCHAR *path)
{
    HTREEITEM parent = TreeView_GetParent(g_hwndTree, item);
    TCHAR     name[MAX_PATH];

    if (parent == 0)
    {
        lstrcpyn(path, g_szSidebarFolder, MAX_PATH);
        return TRUE;
    }

    if (!ItemPath(parent, path))
        return FALSE;

    ItemText(item, name);
    return PathAppend(path, name);
}

static BOOL IsExpanded(HTREEITEM item)
{
    return (TreeView_GetItemState(g_hwndTree, item, TVIS_EXPANDED) & TVIS_EXPANDED) != 0;
}

static void SetHasChildren(HTREEITEM item, BOOL children)
{
    TVITEM tvi = {0};

    tvi.mask      = TVIF_CHILDREN;
    tvi.hItem     = item;
    tvi.cChildren = children ? 1 : 0;

    TreeView_SetItem(g_hwndTree, &tvi);
}

// A child of a folder's item by its name, or 0
static HTREEITEM FindChild(HTREEITEM parent, const TCHAR *name)
{
    HTREEITEM child;
    TCHAR     text[MAX_PATH];

    for (child = TreeView_GetChild(g_hwndTree, parent); child; child = TreeView_GetNextSibling(g_hwndTree, child))
    {
        ItemText(child, text);

        if (lstrcmpi(text, name) == 0)
            return child;
    }

    return 0;
}

//
//	Reading a folder
//
static BOOL IsShown(const WIN32_FIND_DATA *fd)
{
    const TCHAR *name   = fd->cFileName;
    int          length = lstrlen(name);

    if (lstrcmp(name, _T(".")) == 0 || lstrcmp(name, _T("..")) == 0)
        return FALSE;

    if (g_fSidebarHidden)
        return TRUE;

    return name[0] != '.' && name[length - 1] != '~' && (fd->dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) == 0;
}

// Folders first, then by name as Explorer orders them: file2 before file10
static int CompareEntries(const void *a, const void *b)
{
    const ENTRY *x = a;
    const ENTRY *y = b;

    if (x->folder != y->folder)
        return x->folder ? -1 : 1;

    return StrCmpLogicalW(x->name, y->name);
}

// What a folder holds that the tree shows, in order: free() it
static ENTRY *ReadFolder(const TCHAR *folder, int *count)
{
    WIN32_FIND_DATA fd;
    HANDLE          hFind;
    TCHAR           pattern[MAX_PATH];
    ENTRY          *entries  = 0;
    int             capacity = 0;

    *count = 0;

    lstrcpyn(pattern, folder, MAX_PATH);

    if (!PathAppend(pattern, _T("*")))
        return 0;

    hFind = FindFirstFileEx(pattern, FindExInfoBasic, &fd, FindExSearchNameMatch, 0, FIND_FIRST_EX_LARGE_FETCH);

    if (hFind == INVALID_HANDLE_VALUE)
        return 0;

    do
    {
        if (!IsShown(&fd))
            continue;

        if (*count == capacity)
        {
            ENTRY *more;

            capacity = capacity ? capacity * 2 : 64;
            more     = realloc(entries, capacity * sizeof(ENTRY));

            if (more == 0)
                break;

            entries = more;
        }

        lstrcpyn(entries[*count].name, fd.cFileName, MAX_PATH);
        entries[*count].folder = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        (*count)++;
    } while (FindNextFile(hFind, &fd));

    FindClose(hFind);

    if (entries)
        qsort(entries, *count, sizeof(ENTRY), CompareEntries);

    return entries;
}

// An item's place among an entry's: as CompareEntries
static int CompareItem(HTREEITEM item, const ENTRY *entry)
{
    ENTRY other;

    ItemText(item, other.name);
    other.folder = IsFolderItem(item);

    return CompareEntries(&other, entry);
}

// The system's small icon for a file or folder, by its name alone
static int IconIndex(const TCHAR *name, BOOL folder, BOOL open)
{
    SHFILEINFO sfi   = {0};
    UINT       flags = SHGFI_SYSICONINDEX | SHGFI_SMALLICON | SHGFI_USEFILEATTRIBUTES | (open ? SHGFI_OPENICON : 0);

    SHGetFileInfo(name, folder ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_NORMAL, &sfi, sizeof(sfi), flags);
    return sfi.iIcon;
}

// An item's icons, closed and open: a symbolic one, dim or bright, or the system's
static void ItemIcons(const TCHAR *name, BOOL folder, BOOL bright, int *image, int *expanded)
{
    int base = bright ? SIDEBAR_ICONS : 0;

    if (g_hIcons)
    {
        *image    = base + (folder ? SIDEBAR_ICON_FOLDER : SidebarFileIcon(name));
        *expanded = folder ? base + SIDEBAR_ICON_FOLDEROPEN : *image;
    }
    else
    {
        *image    = IconIndex(name, folder, FALSE);
        *expanded = folder ? IconIndex(name, TRUE, TRUE) : *image;
    }
}

static HTREEITEM InsertItem(HTREEITEM parent, HTREEITEM after, const TCHAR *name, BOOL folder)
{
    TVINSERTSTRUCT tvis = {0};

    tvis.hParent        = parent;
    tvis.hInsertAfter   = after;
    tvis.itemex.mask    = TVIF_TEXT | TVIF_PARAM | TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_EXPANDEDIMAGE | TVIF_CHILDREN;
    tvis.itemex.pszText = (TCHAR *)name;
    tvis.itemex.lParam  = folder;
    tvis.itemex.cChildren = folder ? 1 : 0;

    ItemIcons(name, folder, FALSE, &tvis.itemex.iImage, &tvis.itemex.iExpandedImage);
    tvis.itemex.iSelectedImage = tvis.itemex.iImage;

    return TreeView_InsertItem(g_hwndTree, &tvis);
}

// A folder's icon in the text's colour, or dim
static void SetItemBright(HTREEITEM item, BOOL bright)
{
    TVITEMEX tvi = {0};
    TCHAR    name[MAX_PATH];

    ItemText(item, name);

    tvi.mask  = TVIF_IMAGE | TVIF_SELECTEDIMAGE | TVIF_EXPANDEDIMAGE;
    tvi.hItem = item;

    ItemIcons(name, IsFolderItem(item), bright, &tvi.iImage, &tvi.iExpandedImage);
    tvi.iSelectedImage = tvi.iImage;

    TreeView_SetItem(g_hwndTree, (TVITEM *)&tvi);
}

//
//	Read a folder's item's files again, and those of its open folders, keeping
//	the items that are still there, so what's open and selected stays. A
//	closed folder forgets its files, to read them as it opens.
//
static void RefreshFolder(HTREEITEM folder)
{
    TCHAR     path[MAX_PATH];
    ENTRY    *entries;
    HTREEITEM child;
    HTREEITEM next;
    HTREEITEM prev = TVI_FIRST;
    int       count;
    int       i;

    if (!ItemPath(folder, path))
        return;

    entries = ReadFolder(path, &count);
    child   = TreeView_GetChild(g_hwndTree, folder);

    for (i = 0; i < count; i++)
    {
        // items before this entry have gone
        while (child && CompareItem(child, &entries[i]) < 0)
        {
            next = TreeView_GetNextSibling(g_hwndTree, child);
            TreeView_DeleteItem(g_hwndTree, child);
            child = next;
        }

        if (child && CompareItem(child, &entries[i]) == 0)
        {
            if (entries[i].folder && IsExpanded(child))
            {
                RefreshFolder(child);
            }
            else if (entries[i].folder && TreeView_GetChild(g_hwndTree, child))
            {
                TreeView_Expand(g_hwndTree, child, TVE_COLLAPSE | TVE_COLLAPSERESET);
                SetHasChildren(child, TRUE);
            }

            prev  = child;
            child = TreeView_GetNextSibling(g_hwndTree, child);
        }
        else
        {
            prev = InsertItem(folder, prev, entries[i].name, entries[i].folder);
        }
    }

    while (child)
    {
        next = TreeView_GetNextSibling(g_hwndTree, child);
        TreeView_DeleteItem(g_hwndTree, child);
        child = next;
    }

    SetHasChildren(folder, count > 0);
    free(entries);
}

// Read the whole tree again, now, or once a new item has its name
static void RefreshTree(void)
{
    HTREEITEM root = TreeView_GetRoot(g_hwndTree);

    if (g_hNewItem)
        SetTimer(g_hwndPanel, REFRESH_TIMER, REFRESH_DELAY, 0);
    else if (root)
        RefreshFolder(root);
}

//
//	Watching the folder: a thread waits for a change anywhere in it, and tells
//	the panel, which reads the tree again once they stop
//
static DWORD WINAPI WatchThread(void *param)
{
    HANDLE handles[2];

    (void)param;

    handles[0] = g_hWatchStop;
    handles[1] =
        FindFirstChangeNotification(g_szWatchFolder, TRUE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME);

    if (handles[1] == INVALID_HANDLE_VALUE)
        return 0;

    while (WaitForMultipleObjects(2, handles, FALSE, INFINITE) == WAIT_OBJECT_0 + 1)
    {
        PostMessage(g_hwndPanel, WM_SIDEBAR_CHANGED, 0, 0);

        if (!FindNextChangeNotification(handles[1]))
            break;
    }

    FindCloseChangeNotification(handles[1]);
    return 0;
}

static void StopWatching(void)
{
    if (g_hWatchThread)
    {
        SetEvent(g_hWatchStop);
        WaitForSingleObject(g_hWatchThread, INFINITE);
        CloseHandle(g_hWatchThread);
        CloseHandle(g_hWatchStop);
        g_hWatchThread = 0;
        g_hWatchStop   = 0;
    }
}

static void StartWatching(const TCHAR *folder)
{
    lstrcpyn(g_szWatchFolder, folder, MAX_PATH);

    g_hWatchStop   = CreateEvent(0, TRUE, FALSE, 0);
    g_hWatchThread = g_hWatchStop ? CreateThread(0, 0, WatchThread, 0, 0, 0) : 0;

    if (g_hWatchThread == 0 && g_hWatchStop)
    {
        CloseHandle(g_hWatchStop);
        g_hWatchStop = 0;
    }
}

//
//	Show a folder's files, or none for an empty name
//
static void SetFolder(const TCHAR *folder)
{
    TCHAR     path[MAX_PATH];
    HTREEITEM root;

    lstrcpyn(path, folder, MAX_PATH);
    StopWatching();

    g_hNewItem     = 0;
    g_szLitPath[0] = 0;
    TreeView_DeleteAllItems(g_hwndTree);
    lstrcpyn(g_szSidebarFolder, path, MAX_PATH);

    if (path[0] == 0)
        return;

    root = InsertItem(TVI_ROOT, TVI_LAST, PathFindFileName(path), TRUE);
    RefreshFolder(root);
    TreeView_Expand(g_hwndTree, root, TVE_EXPAND);
    TreeView_SelectItem(g_hwndTree, root);

    StartWatching(path);
    SidebarShowFile(g_szFileName);
}

//
//	The item for a path in the folder, or 0. With expand, the folders it's in
//	are opened to find it. The folders it's in (the folder too) get bright
//	icons, or dim ones, unless bright is -1.
//
static HTREEITEM WalkPath(const TCHAR *path, BOOL expand, int bright)
{
    HTREEITEM    item;
    TCHAR        name[MAX_PATH];
    const TCHAR *rest;
    BOOL         slash;
    BOOL         inside;
    int          length;
    int          i;

    if (g_hwndTree == 0 || g_szSidebarFolder[0] == 0 || path == 0)
        return 0;

    // the path after the folder's, which a drive's root ("C:\") ends with a '\'
    item   = TreeView_GetRoot(g_hwndTree);
    length = lstrlen(g_szSidebarFolder);
    slash  = g_szSidebarFolder[length - 1] == '\\';
    inside = lstrlen(path) > length + !slash &&
             CompareString(LOCALE_INVARIANT, NORM_IGNORECASE, path, length, g_szSidebarFolder, length) == CSTR_EQUAL;

    if (inside && !slash)
        inside = path[length] == '\\';

    if (item == 0 || !inside)
        return 0;

    rest = path + length + !slash;

    while (*rest && item)
    {
        for (i = 0; rest[i] && rest[i] != '\\' && i < MAX_PATH - 1; i++)
            name[i] = rest[i];

        name[i]  = 0;
        rest    += i;

        if (*rest == '\\')
            rest++;

        if (bright != -1 && g_hIcons)
            SetItemBright(item, bright);

        if (expand)
            TreeView_Expand(g_hwndTree, item, TVE_EXPAND);

        item = FindChild(item, name);
    }

    return item;
}

//
//	Highlight the window's file, if it's in the folder, opening the folders
//	it's in to show it, their icons in the text's colour
//
void SidebarShowFile(const TCHAR *path)
{
    HTREEITEM item;

    if (g_hwndTree == 0 || path == 0)
        return;

    WalkPath(g_szLitPath, FALSE, FALSE);
    item = WalkPath(path, TRUE, TRUE);
    lstrcpyn(g_szLitPath, path, MAX_PATH);

    TreeView_SelectItem(g_hwndTree, item);

    if (item)
        TreeView_EnsureVisible(g_hwndTree, item);
}

//
//	What the panel's commands do
//
static void OpenInNewWindow(const TCHAR *path)
{
    TCHAR exe[MAX_PATH];
    TCHAR args[MAX_PATH + 2];

    if (GetModuleFileName(0, exe, MAX_PATH) == 0)
        return;

    wsprintf(args, _T("\"%s\""), path);
    ShellExecute(g_hwndMain, 0, exe, args, 0, SW_SHOWNORMAL);
}

// Open a file in this window, after asking about unsaved changes, or in a new
// one. A folder opens or closes.
static void OpenItem(HTREEITEM item, BOOL newWindow)
{
    TCHAR path[MAX_PATH];

    if (item == 0 || !ItemPath(item, path))
        return;

    if (IsFolderItem(item))
    {
        if (!newWindow)
            TreeView_Expand(g_hwndTree, item, TVE_TOGGLE);
    }
    else if (newWindow)
    {
        OpenInNewWindow(path);
    }
    else if (QuerySaveChanges(g_hwndMain) && NeatpadOpenFile(g_hwndMain, path))
    {
        SetFocus(g_hwndTextView);
    }
    else
    {
        SidebarShowFile(g_szFileName);
    }
}

// Show a file in Explorer, selected in its folder, or open a folder there
static void ShowInExplorer(const TCHAR *path, BOOL folder)
{
    PIDLIST_ABSOLUTE pidl;

    if (folder)
    {
        ShellExecute(g_hwndMain, _T("open"), path, 0, 0, SW_SHOWNORMAL);
        return;
    }

    pidl = ILCreateFromPath(path);

    if (pidl)
    {
        SHOpenFolderAndSelectItems(pidl, 0, 0, 0);
        ILFree(pidl);
    }
}

static void CopyPath(const TCHAR *path)
{
    size_t  size = (lstrlen(path) + 1) * sizeof(TCHAR);
    HGLOBAL hMem;

    if (!OpenClipboard(g_hwndMain))
        return;

    EmptyClipboard();
    hMem = GlobalAlloc(GMEM_MOVEABLE, size);

    if (hMem)
    {
        memcpy(GlobalLock(hMem), path, size);
        GlobalUnlock(hMem);

        if (!SetClipboardData(CF_UNICODETEXT, hMem))
            GlobalFree(hMem);
    }

    CloseClipboard();
}

// Ask for a folder, in path (MAX_PATH characters)
static BOOL BrowseFolder(HWND hwnd, TCHAR *path)
{
    IFileOpenDialog *dialog;
    IShellItem      *item;
    IShellItem      *start;
    PWSTR            name;
    DWORD            options;
    BOOL             chosen = FALSE;

    if (FAILED(
            CoCreateInstance(&CLSID_FileOpenDialog, 0, CLSCTX_INPROC_SERVER, &IID_IFileOpenDialog, (void **)&dialog)))
        return FALSE;

    if (SUCCEEDED(dialog->lpVtbl->GetOptions(dialog, &options)))
        dialog->lpVtbl->SetOptions(dialog, options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);

    if (g_szSidebarFolder[0] &&
        SUCCEEDED(SHCreateItemFromParsingName(g_szSidebarFolder, 0, &IID_IShellItem, (void **)&start)))
    {
        dialog->lpVtbl->SetFolder(dialog, start);
        start->lpVtbl->Release(start);
    }

    if (SUCCEEDED(dialog->lpVtbl->Show(dialog, hwnd)) && SUCCEEDED(dialog->lpVtbl->GetResult(dialog, &item)))
    {
        if (SUCCEEDED(item->lpVtbl->GetDisplayName(item, SIGDN_FILESYSPATH, &name)))
        {
            lstrcpyn(path, name, MAX_PATH);
            CoTaskMemFree(name);
            chosen = TRUE;
        }

        item->lpVtbl->Release(item);
    }

    dialog->lpVtbl->Release(dialog);
    return chosen;
}

// Show or hide the panel, and lay the window out again
static void ShowPanel(BOOL show)
{
    g_fSidebarShown = show;
    SaveRegSettings();
    SendMessage(GetParent(g_hwndPanel), WM_SIZE, 0, 0);
    SetFocus(show ? g_hwndTree : g_hwndTextView);
}

static void OpenFolder(HWND hwnd)
{
    TCHAR folder[MAX_PATH];

    if (BrowseFolder(hwnd, folder))
    {
        SetFolder(folder);
        ShowPanel(TRUE);
    }
}

void SidebarToggleHidden(void)
{
    g_fSidebarHidden = !g_fSidebarHidden;
    SaveRegSettings();
    RefreshTree();
}

// Start a new file or folder in a folder: its name is typed in the tree
static void BeginNewItem(HTREEITEM parent, BOOL folder)
{
    TreeView_Expand(g_hwndTree, parent, TVE_EXPAND);

    g_fNewFolder = folder;
    g_hNewParent = parent;
    g_hNewItem   = InsertItem(parent, TVI_FIRST, _T(""), folder);

    SetHasChildren(g_hNewItem, FALSE);
    SetFocus(g_hwndTree);
    TreeView_EnsureVisible(g_hwndTree, g_hNewItem);
    TreeView_EditLabel(g_hwndTree, g_hNewItem);
}

// The new item's name was typed (or not): make it, and open a file
static void CreateNewItem(void)
{
    TCHAR     path[MAX_PATH];
    HTREEITEM item;
    BOOL      made;

    if (g_hNewItem == 0)
        return;

    TreeView_DeleteItem(g_hwndTree, g_hNewItem);
    g_hNewItem = 0;

    if (g_szNewName[0] == 0)
        return;

    if (StrPBrk(g_szNewName, _T("\\/:*?\"<>|")) || !ItemPath(g_hNewParent, path) || !PathAppend(path, g_szNewName))
    {
        MessageBox(g_hwndMain, _T("A name can't have any of these: \\ / : * ? \" < > |"), _T("Neatpad"),
                   MB_OK | MB_ICONWARNING);
        return;
    }

    if (g_fNewFolder)
    {
        made = CreateDirectory(path, 0);
    }
    else
    {
        HANDLE hFile = CreateFile(path, GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, 0);

        made = hFile != INVALID_HANDLE_VALUE;

        if (made)
            CloseHandle(hFile);
    }

    if (!made)
    {
        FmtErrorMsg(g_hwndMain, MB_OK | MB_ICONWARNING, GetLastError(), _T("Error creating '%s'\r\n\r\n"), path);
        return;
    }

    RefreshFolder(g_hNewParent);

    if (g_fNewFolder)
    {
        item = FindChild(g_hNewParent, g_szNewName);

        if (item)
            TreeView_SelectItem(g_hwndTree, item);
    }
    else if (QuerySaveChanges(g_hwndMain) && NeatpadOpenFile(g_hwndMain, path))
    {
        SetFocus(g_hwndTextView);
    }
}

//
//	The context menu: a file's, a folder's, or the folder's own with the
//	panel's commands. pt is in screen coordinates.
//
static void ShowItemMenu(HTREEITEM item, POINT pt)
{
    HMENU hMenu = CreatePopupMenu();
    TCHAR path[MAX_PATH];
    BOOL  folder = IsFolderItem(item);
    BOOL  root   = TreeView_GetParent(g_hwndTree, item) == 0;
    UINT  cmd;

    if (hMenu == 0 || !ItemPath(item, path))
        return;

    // as GTK's: the open folder's is the panel's menu, finding in it first;
    // then a folder's, or a file's; then the panel's own commands
    if (root)
    {
        AppendMenu(hMenu, MF_STRING, IDM_SIDEBAR_GOTOFILE, _T("&Go to File...\tCtrl+P"));
        AppendMenu(hMenu, MF_STRING, IDM_SIDEBAR_FINDINFILES, _T("Find in F&iles...\tCtrl+Shift+F"));
        AppendMenu(hMenu, MF_SEPARATOR, 0, 0);
    }

    if (folder)
    {
        AppendMenu(hMenu, MF_STRING, IDM_SIDEBAR_NEWFILE, _T("New &File...\tCtrl+N"));
        AppendMenu(hMenu, MF_STRING, IDM_SIDEBAR_NEWFOLDER, _T("New F&older...\tCtrl+Shift+N"));
        AppendMenu(hMenu, MF_SEPARATOR, 0, 0);
        AppendMenu(hMenu, MF_STRING, IDM_SIDEBAR_EXPLORER, _T("Open in &Explorer\tCtrl+Alt+R"));
    }
    else
    {
        AppendMenu(hMenu, MF_STRING, IDM_SIDEBAR_OPEN, _T("&Open\tEnter"));
        AppendMenu(hMenu, MF_STRING, IDM_SIDEBAR_NEWWINDOW, _T("Open in New &Window\tCtrl+Enter"));
        AppendMenu(hMenu, MF_SEPARATOR, 0, 0);
        AppendMenu(hMenu, MF_STRING, IDM_SIDEBAR_EXPLORER, _T("Show in &Explorer\tCtrl+Alt+R"));
    }

    AppendMenu(hMenu, MF_STRING, IDM_SIDEBAR_COPYPATH, _T("&Copy Path\tCtrl+Shift+C"));

    if (root)
    {
        AppendMenu(hMenu, MF_SEPARATOR, 0, 0);
        AppendMenu(hMenu, MF_STRING, IDM_SIDEBAR_OPENFOLDER, _T("Op&en Folder...\tCtrl+Shift+O"));
        AppendMenu(hMenu, MF_STRING | (g_fSidebarHidden ? MF_CHECKED : 0), IDM_SIDEBAR_HIDDEN,
                   _T("Show &Hidden Files\tCtrl+H"));
        AppendMenu(hMenu, MF_STRING, IDM_SIDEBAR_CLOSE, _T("Clo&se Folder"));
    }

    cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, g_hwndPanel, 0);
    DestroyMenu(hMenu);

    switch (cmd)
    {
    case IDM_SIDEBAR_OPEN:
        OpenItem(item, FALSE);
        break;

    case IDM_SIDEBAR_NEWWINDOW:
        OpenItem(item, TRUE);
        break;

    case IDM_SIDEBAR_NEWFILE:
    case IDM_SIDEBAR_NEWFOLDER:
        BeginNewItem(item, cmd == IDM_SIDEBAR_NEWFOLDER);
        break;

    case IDM_SIDEBAR_EXPLORER:
        ShowInExplorer(path, folder);
        break;

    case IDM_SIDEBAR_COPYPATH:
        CopyPath(path);
        break;

    case IDM_SIDEBAR_OPENFOLDER:
        OpenFolder(g_hwndMain);
        break;

    case IDM_SIDEBAR_HIDDEN:
        SidebarToggleHidden();
        break;

    case IDM_SIDEBAR_GOTOFILE:
        ShowGotoFile(g_hwndMain);
        break;

    case IDM_SIDEBAR_FINDINFILES:
        ShowFindInFiles(g_hwndMain);
        break;

    case IDM_SIDEBAR_CLOSE:
        SetFolder(_T(""));
        ShowPanel(FALSE);
        break;
    }
}

// The context menu, for the item at a point (screen coordinates), or for the
// selected item when the keyboard asked for it (-1, -1)
static void OnContextMenu(LPARAM lParam)
{
    TVHITTESTINFO ht = {0};
    HTREEITEM     item;
    POINT         pt;
    RECT          rect;

    pt.x = GET_X_LPARAM(lParam);
    pt.y = GET_Y_LPARAM(lParam);

    if (pt.x == -1 && pt.y == -1)
    {
        item = TreeView_GetSelection(g_hwndTree);

        if (item && TreeView_GetItemRect(g_hwndTree, item, &rect, TRUE))
        {
            pt.x = rect.left;
            pt.y = rect.bottom;
        }
        else
        {
            pt.x = pt.y = 0;
        }

        ClientToScreen(g_hwndTree, &pt);
    }
    else
    {
        ht.pt = pt;
        ScreenToClient(g_hwndTree, &ht.pt);
        item = TreeView_HitTest(g_hwndTree, &ht);
    }

    if (item == 0)
        item = TreeView_GetRoot(g_hwndTree);

    if (item)
        ShowItemMenu(item, pt);
}

//
//	A row's chevron and icon, drawn once the tree's drawn the row (its
//	selection or hover fill, and its name), before its name.
//
static LRESULT DrawRowIcons(NMTVCUSTOMDRAW *draw)
{
    TVITEMEX item = {0};
    RECT     label;
    int      image;
    int      cx;
    int      cy;
    int      x;
    int      y;

    switch (draw->nmcd.dwDrawStage)
    {
    case CDDS_PREPAINT:
        return g_hBlankIcons ? CDRF_NOTIFYITEMDRAW : CDRF_DODEFAULT;

    case CDDS_ITEMPREPAINT:
        return CDRF_NOTIFYPOSTPAINT;

    case CDDS_ITEMPOSTPAINT:
        item.mask      = TVIF_IMAGE | TVIF_EXPANDEDIMAGE | TVIF_STATE | TVIF_CHILDREN;
        item.stateMask = TVIS_EXPANDED | TVIS_SELECTED;
        item.hItem     = (HTREEITEM)draw->nmcd.dwItemSpec;

        if (!TreeView_GetItem(g_hwndTree, (TVITEM *)&item) || !TreeView_GetItemRect(g_hwndTree, item.hItem, &label, TRUE))
            return CDRF_DODEFAULT;

        image = (item.state & TVIS_EXPANDED) ? item.iExpandedImage : item.iImage;

        // on the selection's or the pointer's fill, in the text's colour, so it
        // stands out from it as the name does
        if (((item.state & TVIS_SELECTED) || (draw->nmcd.uItemState & (CDIS_SELECTED | CDIS_HOT))) &&
            image < SIDEBAR_ICONS)
            image += SIDEBAR_ICONS;

        ImageList_GetIconSize(g_hIcons, &cx, &cy);
        x = label.left - g_nNameGap - cx - g_nIconGap - g_nChevronColumn;
        y = (draw->nmcd.rc.top + draw->nmcd.rc.bottom - cy) / 2;

        // the chevron, centred in its column, for a folder with anything in it:
        // in the text's colour, as GTK's expander is
        if (item.cChildren)
            ImageList_Draw(g_hIcons,
                           SIDEBAR_ICONS +
                               ((item.state & TVIS_EXPANDED) ? SIDEBAR_ICON_EXPANDED : SIDEBAR_ICON_COLLAPSED),
                           draw->nmcd.hdc, x + (g_nChevronColumn - cx) / 2, y, ILD_TRANSPARENT);

        ImageList_Draw(g_hIcons, image, draw->nmcd.hdc, x + g_nChevronColumn + g_nIconGap, y, ILD_TRANSPARENT);
        return CDRF_DODEFAULT;
    }

    return CDRF_DODEFAULT;
}

static LRESULT OnNotify(NMHDR *nmhdr)
{
    TVHITTESTINFO ht = {0};
    DWORD         pos;

    switch (nmhdr->code)
    {
    case NM_CUSTOMDRAW:
        return nmhdr->hwndFrom == g_hwndTree ? DrawRowIcons((NMTVCUSTOMDRAW *)nmhdr) : CDRF_DODEFAULT;

    // a click on a file opens it, Ctrl+click in a new window; on a folder opens or closes it
    case NM_CLICK:
        pos     = GetMessagePos();
        ht.pt.x = GET_X_LPARAM(pos);
        ht.pt.y = GET_Y_LPARAM(pos);
        ScreenToClient(g_hwndTree, &ht.pt);

        // anywhere on the row, its indent too, as GNOME's
        if (TreeView_HitTest(g_hwndTree, &ht) && (ht.flags & (TVHT_ONITEM | TVHT_ONITEMRIGHT | TVHT_ONITEMINDENT)) &&
            (ht.flags & TVHT_ONITEMBUTTON) == 0)
        {
            OpenItem(ht.hItem, GetKeyState(VK_CONTROL) < 0);
        }

        return 0;

    // the click before it already opened or closed it
    case NM_DBLCLK:
        return TRUE;

    case NM_RETURN:
        OpenItem(TreeView_GetSelection(g_hwndTree), GetKeyState(VK_CONTROL) < 0);
        return TRUE;

    case TVN_KEYDOWN:
        if (((NMTVKEYDOWN *)nmhdr)->wVKey == VK_ESCAPE)
            SetFocus(g_hwndTextView);

        return 0;

    // a folder's files are read as it opens
    case TVN_ITEMEXPANDING:
    {
        NMTREEVIEW *nmtv = (NMTREEVIEW *)nmhdr;

        if ((nmtv->action & TVE_EXPAND) && TreeView_GetChild(g_hwndTree, nmtv->itemNew.hItem) == 0)
            RefreshFolder(nmtv->itemNew.hItem);

        return FALSE;
    }

    // only a new item's name is typed
    case TVN_BEGINLABELEDIT:
        return ((NMTVDISPINFO *)nmhdr)->item.hItem != g_hNewItem;

    case TVN_ENDLABELEDIT:
    {
        NMTVDISPINFO *di = (NMTVDISPINFO *)nmhdr;

        if (di->item.hItem == g_hNewItem)
        {
            lstrcpyn(g_szNewName, di->item.pszText ? di->item.pszText : _T(""), MAX_PATH);
            StrTrim(g_szNewName, _T(" "));
            PostMessage(g_hwndPanel, WM_SIDEBAR_CREATE, 0, 0);
        }

        return FALSE;
    }
    }

    return 0;
}

static LRESULT CALLBACK SidebarProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    RECT rect;

    switch (msg)
    {
    // the splitter's painted afresh where it is now: Windows keeps the panel's old
    // pixels as it's resized, old lines and all
    case WM_SIZE:
        MoveWindow(g_hwndTreeBox, 0, 0, max(0, LOWORD(lParam) - SPLITTER_WIDTH), HIWORD(lParam), TRUE);

        if (g_hwndResults)
            MoveWindow(g_hwndResults, 0, 0, max(0, LOWORD(lParam) - SPLITTER_WIDTH), HIWORD(lParam), TRUE);

        SetRect(&rect, max(0, LOWORD(lParam) - SPLITTER_WIDTH), 0, LOWORD(lParam), HIWORD(lParam));
        InvalidateRect(hwnd, &rect, FALSE);
        return 0;

    case WM_NOTIFY:
        return OnNotify((NMHDR *)lParam);

    // the splitter is a line at the panel's edge
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC         hdc = BeginPaint(hwnd, &ps);

        GetClientRect(hwnd, &rect);
        SetDCBrushColor(hdc, g_rgbPanel);
        FillRect(hdc, &rect, GetStockObject(DC_BRUSH));
        rect.left = rect.right - 1;
        SetDCBrushColor(hdc, g_rgbSplitter);
        FillRect(hdc, &rect, GetStockObject(DC_BRUSH));
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_CONTEXTMENU:
        OnContextMenu(lParam);
        return 0;

    // the splitter: everything the tree doesn't cover
    case WM_SETCURSOR:
        if ((HWND)wParam == hwnd && LOWORD(lParam) == HTCLIENT)
        {
            SetCursor(LoadCursor(0, IDC_SIZEWE));
            return TRUE;
        }

        break;

    case WM_LBUTTONDOWN:
        SetCapture(hwnd);
        g_fDragging = TRUE;
        return 0;

    case WM_MOUSEMOVE:
        if (g_fDragging)
        {
            int width = GET_X_LPARAM(lParam) + SPLITTER_WIDTH / 2;

            GetClientRect(GetParent(hwnd), &rect);
            width = min(width, rect.right - MIN_TEXT_WIDTH);
            width = max(width, MIN_SIDEBAR_WIDTH);

            // laid out and painted now, as the pointer moves: painting waits
            // for the mouse to stop otherwise
            if (width != g_nSidebarWidth)
            {
                g_nSidebarWidth = width;
                SendMessage(GetParent(hwnd), WM_SIZE, 0, 0);
                RedrawWindow(GetParent(hwnd), 0, 0, RDW_UPDATENOW | RDW_ALLCHILDREN);
            }
        }

        return 0;

    case WM_LBUTTONUP:
        ReleaseCapture();
        return 0;

    case WM_CAPTURECHANGED:
        if (g_fDragging)
        {
            g_fDragging = FALSE;
            SaveRegSettings();
        }

        return 0;

    case WM_SIDEBAR_CHANGED:
        SetTimer(hwnd, REFRESH_TIMER, REFRESH_DELAY, 0);
        return 0;

    case WM_TIMER:
        if (wParam == REFRESH_TIMER)
        {
            KillTimer(hwnd, REFRESH_TIMER);
            RefreshTree();
        }

        return 0;

    case WM_SIDEBAR_CREATE:
        CreateNewItem();
        return 0;

    case WM_DESTROY:
        StopWatching();

        if (g_hPanelFont)
            DeleteObject(g_hPanelFont);

        if (g_hIcons)
            ImageList_Destroy(g_hIcons);

        if (g_hBlankIcons)
            ImageList_Destroy(g_hBlankIcons);

        g_hPanelFont  = 0;
        g_hIcons      = 0;
        g_hBlankIcons = 0;
        g_hwndPanel   = 0;
        g_hwndTreeBox = 0;
        g_hwndTree    = 0;
        return 0;
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

//
//	The tree's box: the tree fills it, a scrollbar wider while it has one, so
//	the overlay bar (OverScroll) is all that shows. The tree's notifications
//	go to the panel; its context menu goes there by itself.
//
static LRESULT CALLBACK TreeBoxProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_NOTIFY:
        if (((NMHDR *)lParam)->hwndFrom == g_hwndTree)
            return OnNotify((NMHDR *)lParam);

        return 0;

    case WM_ERASEBKGND:
    {
        RECT rect;

        GetClientRect(hwnd, &rect);
        SetDCBrushColor((HDC)wParam, g_rgbPanel);
        FillRect((HDC)wParam, &rect, GetStockObject(DC_BRUSH));
        return 1;
    }
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// colour a, percent of the way to colour b
static COLORREF Mix(COLORREF a, COLORREF b, int percent)
{
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * percent / 100,
               GetGValue(a) + (GetGValue(b) - GetGValue(a)) * percent / 100,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * percent / 100);
}

//
//	The panel in the text's palette, as the GTK app's: its background the
//	palette's sidebar colour, or the text's background; its icons the line
//	numbers' colour, and its text (and the icons of the folders the window's
//	file is in) halfway from that to the text's, or the palette's sidebar-text.
//	The tree's theme is dark on a dark background, for its chevrons and hover:
//	DarkMode_Explorer, Explorer's own dark theme, isn't documented but is what
//	dark Win32 apps use. The overlay scrollbar's thumb is the line numbers'
//	colour, and the text's under the pointer. The colours for the icons are
//	returned.
//
static void ColourPanel(COLORREF *dim, COLORREF *bright)
{
    COLORREF     back    = GetSysColor(COLOR_WINDOW);
    COLORREF     text    = GetSysColor(COLOR_WINDOWTEXT);
    COLORREF     numbers = GetSysColor(COLOR_GRAYTEXT);
    COLORREF     given;
    OVERSBCOLORS bars;
    int          dark;

    if (g_hwndTextView)
    {
        back    = TextView_GetColor(g_hwndTextView, TXC_BACKGROUND);
        numbers = TextView_GetColor(g_hwndTextView, TXC_LINENUMBERTEXT);
        text    = Mix(numbers, TextView_GetColor(g_hwndTextView, TXC_FOREGROUND), 50);

        if (TextView_GetWindowColour(g_hwndTextView, "sidebar", &given))
            back = given;

        if (TextView_GetWindowColour(g_hwndTextView, "sidebar-text", &given))
            text = given;
    }

    dark = GetRValue(back) * 2126 + GetGValue(back) * 7152 + GetBValue(back) * 722 < 128 * 10000;

    // the theme first: setting it sends WM_THEMECHANGED, which the tree's colours mustn't precede
    if (dark != g_nTreeTheme)
    {
        g_nTreeTheme = dark;
        SetWindowTheme(g_hwndTree, dark ? L"DarkMode_Explorer" : L"Explorer", 0);
    }

    TreeView_SetBkColor(g_hwndTree, back);
    TreeView_SetTextColor(g_hwndTree, text);

    bars.crTrack        = back;
    bars.crThumb        = numbers;
    bars.crThumbHot     = text;
    bars.crThumbPressed = text;
    OverSB_SetColors(g_hwndTree, &bars);

    g_rgbPanel    = back;
    g_rgbSplitter = Mix(back, numbers, 35);
    g_rgbDim      = numbers;
    g_rgbText     = text;
    InvalidateRect(g_hwndPanel, 0, TRUE);

    *dim    = numbers;
    *bright = text;
}

//
//	The colours, the icons and the rows' spacing, for the palette and the
//	screen's DPI: when the panel is made, and as they change. The symbolic
//	icons are the tree's text colour, or dim; without an icon font, the
//	system's coloured icons are used (which the tree mustn't destroy).
//
//
//	count clear images, width by height: the tree's, to lay its rows out by,
//	while the panel draws the chevrons and icons. They have masks, as the image
//	list takes a 32-bit image with no alpha at all as opaque.
//
static HIMAGELIST BlankImages(int width, int height, int count)
{
    HIMAGELIST hBlank = ImageList_Create(width, height, ILC_COLOR32 | ILC_MASK, count, 0);
    HBITMAP    hMask  = CreateBitmap(width, height, 1, 1, 0);
    HDC        hdc    = CreateCompatibleDC(0);
    HGDIOBJ    hOld   = SelectObject(hdc, hMask);
    int        i;

    PatBlt(hdc, 0, 0, width, height, WHITENESS);
    SelectObject(hdc, hOld);
    DeleteDC(hdc);

    for (i = 0; hBlank && i < count; i++)
    {
        HBITMAP hbm = CreateBitmap(width, height, 1, 32, 0);

        ImageList_Add(hBlank, hbm, hMask);
        DeleteObject(hbm);
    }

    DeleteObject(hMask);
    return hBlank;
}

// The tree's own chevrons: only with the system's icons, as the panel draws its own
static void SetTreeButtons(BOOL show)
{
    LONG_PTR style = GetWindowLongPtr(g_hwndTree, GWL_STYLE);
    LONG_PTR want  = show ? (style | TVS_HASBUTTONS | TVS_LINESATROOT) : (style & ~(TVS_HASBUTTONS | TVS_LINESATROOT));

    if (want != style)
    {
        SetWindowLongPtr(g_hwndTree, GWL_STYLE, want);
        InvalidateRect(g_hwndTree, 0, TRUE);
    }
}

void SidebarThemeChanged(void)
{
    SHFILEINFO sfi = {0};
    HIMAGELIST hIcons;
    TEXTMETRIC tm = {0};
    COLORREF   dim;
    COLORREF   bright;
    HDC        hdc;
    HFONT      hOld;
    int        dpi;
    int        size;

    if (g_hwndTree == 0)
        return;

    ColourPanel(&dim, &bright);

    hdc  = GetDC(g_hwndTree);
    dpi  = GetDeviceCaps(hdc, LOGPIXELSY);
    hOld = SelectObject(hdc, g_hPanelFont ? g_hPanelFont : GetStockObject(DEFAULT_GUI_FONT));
    GetTextMetrics(hdc, &tm);
    SelectObject(hdc, hOld);
    ReleaseDC(g_hwndTree, hdc);

    // icons the text's em high (12px for 9pt at 96 DPI), so they sit with it
    size = tm.tmHeight - tm.tmInternalLeading;

    hIcons = CreateSidebarIcons(size, dim, bright);

    if (hIcons)
    {
        HIMAGELIST hBlank;
        int        indent = MulDiv(16, dpi, 96);
        int        name;
        int        width;

        // GNOME's: a 16px column for the chevron, 4px to the icon, and 6px from
        // it to the name, which starts a little into its rectangle
        g_nChevronColumn = MulDiv(16, dpi, 96);
        g_nIconGap       = MulDiv(4, dpi, 96);
        g_nNameGap       = MulDiv(4, dpi, 96);
        name             = MulDiv(4, dpi, 96) + g_nChevronColumn + g_nIconGap + size + g_nNameGap;

        // where a top-level name starts, after a 4px margin. Without buttons
        // the tree puts it 6px past its image, and an image wider than the
        // indent a further (width - indent) in.
        width  = (name - 6 + indent + 1) / 2;
        width  = width > indent ? width : name - 6;
        hBlank = BlankImages(width, size, ImageList_GetImageCount(hIcons));

        TreeView_SetImageList(g_hwndTree, hBlank ? hBlank : hIcons, TVSIL_NORMAL);
        SetTreeButtons(hBlank == 0);

        if (g_hIcons)
            ImageList_Destroy(g_hIcons);

        if (g_hBlankIcons)
            ImageList_Destroy(g_hBlankIcons);

        g_hIcons      = hIcons;
        g_hBlankIcons = hBlank;
    }
    else if (g_hIcons == 0)
    {
        hIcons = (HIMAGELIST)SHGetFileInfo(_T("C:\\"), 0, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX | SHGFI_SMALLICON);
        TreeView_SetImageList(g_hwndTree, hIcons, TVSIL_NORMAL);
        SetTreeButtons(TRUE);
    }

    // GNOME's roomier rows, as high as for 16px icons whatever size they are,
    // and its 16px indent for each level
    TreeView_SetItemHeight(g_hwndTree, max(tm.tmHeight, MulDiv(16, dpi, 96)) + MulDiv(8, dpi, 96));
    TreeView_SetIndent(g_hwndTree, g_hBlankIcons ? MulDiv(16, dpi, 96) : size + MulDiv(6, dpi, 96));

    // Find in Files' matches, in the same colours
    FindInFilesThemeChanged();
}

//
//	Find in Files: its matches in the tree's place while its bar is open
//	(hwndResults), or the tree again (0)
//
void SidebarShowResults(HWND hwndResults)
{
    RECT rect;

    if (g_hwndPanel == 0)
        return;

    if (g_hwndResults && g_hwndResults != hwndResults)
        ShowWindow(g_hwndResults, SW_HIDE);

    g_hwndResults = hwndResults;

    if (hwndResults)
    {
        GetClientRect(g_hwndPanel, &rect);
        SetParent(hwndResults, g_hwndPanel);
        MoveWindow(hwndResults, 0, 0, max(0, rect.right - SPLITTER_WIDTH), rect.bottom, TRUE);
        ShowWindow(hwndResults, SW_SHOW);
    }

    ShowWindow(g_hwndTreeBox, hwndResults ? SW_HIDE : SW_SHOW);
}

// The panel's colours: its background, the dim text (the line numbers'), and its text
void SidebarColours(COLORREF *back, COLORREF *dim, COLORREF *text)
{
    *back = g_rgbPanel;
    *dim  = g_rgbDim;
    *text = g_rgbText;
}

//
//	Create the panel, hidden until a folder is open: the last one, if it was
//	shown when Neatpad closed
//
HWND CreateSidebar(HWND hwndParent)
{
    WNDCLASSEX       wcx = {0};
    NONCLIENTMETRICS ncm = {0};
    TCHAR            folder[MAX_PATH];

    wcx.cbSize        = sizeof(wcx);
    wcx.lpfnWndProc   = SidebarProc;
    wcx.hInstance     = GetModuleHandle(0);
    wcx.hCursor       = LoadCursor(0, IDC_ARROW);
    wcx.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wcx.lpszClassName = SIDEBAR_CLASS;
    RegisterClassEx(&wcx);

    wcx.lpfnWndProc   = TreeBoxProc;
    wcx.lpszClassName = TREEBOX_CLASS;
    RegisterClassEx(&wcx);

    g_hwndPanel   = CreateWindowEx(0, SIDEBAR_CLASS, 0, WS_CHILD | WS_CLIPCHILDREN, 0, 0, 0, 0, hwndParent, 0,
                                   GetModuleHandle(0), 0);
    g_hwndTreeBox = CreateWindowEx(0, TREEBOX_CLASS, 0, WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 0, 0,
                                   g_hwndPanel, 0, GetModuleHandle(0), 0);

    g_hwndTree =
        CreateWindowEx(0, WC_TREEVIEW, 0,
                       WS_CHILD | WS_VISIBLE | WS_TABSTOP | TVS_HASBUTTONS | TVS_LINESATROOT | TVS_SHOWSELALWAYS |
                           TVS_EDITLABELS | TVS_FULLROWSELECT | TVS_TRACKSELECT | TVS_NOHSCROLL,
                       0, 0, 0, 0, g_hwndTreeBox, (HMENU)1, GetModuleHandle(0), 0);

    if (g_hwndPanel == 0 || g_hwndTree == 0)
        return g_hwndPanel;

    // an overlay scrollbar in place of its own, which the box cuts off
    OverSB_AttachControl(g_hwndTree);

    // Explorer's look (SidebarThemeChanged sets it): chevrons, and a highlight as the pointer is over a row
    TreeView_SetExtendedStyle(g_hwndTree, TVS_EX_DOUBLEBUFFER, TVS_EX_DOUBLEBUFFER);

    ncm.cbSize = sizeof(ncm);

    if (SystemParametersInfo(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0))
    {
        g_hPanelFont = CreateFontIndirect(&ncm.lfMessageFont);
        SendMessage(g_hwndTree, WM_SETFONT, (WPARAM)g_hPanelFont, FALSE);
    }

    SidebarThemeChanged();

    if (g_nSidebarWidth < MIN_SIDEBAR_WIDTH)
        g_nSidebarWidth = MIN_SIDEBAR_WIDTH;

    // the last folder, unless it's gone
    lstrcpyn(folder, g_szSidebarFolder, MAX_PATH);

    if (PathIsDirectory(folder))
        SetFolder(folder);
    else
        g_szSidebarFolder[0] = 0;

    return g_hwndPanel;
}

BOOL SidebarIsVisible(void)
{
    return g_hwndPanel && g_fSidebarShown && g_szSidebarFolder[0];
}

//
//	In the message loop, before the main window's shortcuts: the tree's own
//	keys, as its context menu shows them, while it has the focus. Ctrl+N and
//	Ctrl+Shift+N make a file or folder here, not a document or a window.
//
BOOL SidebarMessage(MSG *msg)
{
    HTREEITEM item;
    TCHAR     path[MAX_PATH];
    BOOL      ctrl  = GetKeyState(VK_CONTROL) < 0;
    BOOL      shift = GetKeyState(VK_SHIFT) < 0;
    BOOL      alt   = GetKeyState(VK_MENU) < 0;
    BOOL      folder;

    if ((msg->message != WM_KEYDOWN && msg->message != WM_SYSKEYDOWN) || msg->hwnd != g_hwndTree || !ctrl)
        return FALSE;

    item = TreeView_GetSelection(g_hwndTree);

    if (item == 0)
        item = TreeView_GetRoot(g_hwndTree);

    if (item == 0 || !ItemPath(item, path))
        return FALSE;

    folder = IsFolderItem(item);

    switch (msg->wParam)
    {
    // Ctrl+Enter: in a new window
    case VK_RETURN:
        if (shift || alt)
            return FALSE;

        OpenItem(item, TRUE);
        return TRUE;

    // in the folder, or the file's folder
    case 'N':
        if (alt)
            return FALSE;

        if (!folder && TreeView_GetParent(g_hwndTree, item))
            item = TreeView_GetParent(g_hwndTree, item);

        BeginNewItem(item, shift);
        return TRUE;

    case 'C':
        if (!shift || alt)
            return FALSE;

        CopyPath(path);
        return TRUE;

    // the selected item, where the main window's shows the window's file
    case 'R':
        if (!alt || shift)
            return FALSE;

        ShowInExplorer(path, folder);
        return TRUE;
    }

    return FALSE;
}

BOOL SidebarHasFocus(void)
{
    HWND hwndFocus = GetFocus();

    return g_hwndTree && hwndFocus && (hwndFocus == g_hwndTree || IsChild(g_hwndTree, hwndFocus));
}

//
//	Place the panel down the left of the main window's area from top, height
//	high, of a window width wide: returns how wide it is, 0 if it's hidden
//
int SidebarLayout(HDWP hdwp, int top, int width, int height)
{
    int panelWidth;

    if (g_hwndPanel == 0)
        return 0;

    if (!SidebarIsVisible())
    {
        DeferWindowPos(hdwp, g_hwndPanel, 0, 0, 0, 0, 0,
                       SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }

    panelWidth = min(g_nSidebarWidth, width - MIN_TEXT_WIDTH);
    panelWidth = max(panelWidth, 0);

    DeferWindowPos(hdwp, g_hwndPanel, 0, 0, top, panelWidth, height, SWP_SHOWWINDOW | SWP_NOZORDER | SWP_NOACTIVATE);
    return panelWidth;
}

//
//	The main window's commands for the panel
//
void SidebarCommand(HWND hwnd, UINT id)
{
    switch (id)
    {
    case IDM_FILE_OPENFOLDER:
        OpenFolder(hwnd);
        break;

    // no folder yet: choose one
    case IDM_VIEW_FOLDERPANEL:
        if (g_szSidebarFolder[0] == 0)
            OpenFolder(hwnd);
        else
            ShowPanel(!g_fSidebarShown);

        break;

    case IDM_FILE_SHOWINEXPLORER:
        if (g_szFileName[0])
            ShowInExplorer(g_szFileName, FALSE);

        break;
    }
}
