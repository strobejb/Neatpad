// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

// Recovery and session lifetime. TextView owns the C++ persistence boundary.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <tchar.h>
#include <stdint.h>
#include <stdlib.h>
#include "../../TextView/TextView.h"
#include "Neatpad.h"
#include "resource.h"

static TCHAR     store[MAX_PATH];
static HANDLE    lease = INVALID_HANDLE_VALUE;
static ULONGLONG revision, written, changed, attempted, pending;
static BOOL      warned, keepSession;

static BOOL RecoveryPath(TCHAR *out, const TCHAR *directory, const TCHAR *leaf)
{
    if (lstrlen(directory) + lstrlen(leaf) + 2 > MAX_PATH)
        return FALSE;

    lstrcpy(out, directory);
    lstrcat(out, _T("\\"));
    lstrcat(out, leaf);

    return TRUE;
}

static BOOL RecoveryRoot(TCHAR *out)
{
#ifdef RECOVERY_TESTS
    // Test builds isolate the real controller from the user's recovery stores.
    extern BOOL RecoveryTestRoot(TCHAR * directory);

    return RecoveryTestRoot(out);
#else
    TCHAR old[MAX_PATH];

    // as the GTK app's ~/.local/state/catch22/neatpad/recovery
    if (!AppDataFolder(out, _T(""), TRUE) || lstrlen(out) + 10 >= MAX_PATH)
        return FALSE;

    lstrcat(out, _T("\\recovery"));

    // once: what Neatpad kept in %LOCALAPPDATA%\\Neatpad\\Recovery before
    if (GetFileAttributes(out) == INVALID_FILE_ATTRIBUTES &&
        SUCCEEDED(SHGetFolderPath(0, CSIDL_LOCAL_APPDATA, 0, 0, old)) && lstrlen(old) + 20 < MAX_PATH)
    {
        lstrcat(old, _T("\\Neatpad\\Recovery"));

        if (MoveFile(old, out))
        {
            *_tcsrchr(old, '\\') = 0;
            RemoveDirectory(old);
        }
    }

    return CreateDirectory(out, 0) || GetLastError() == ERROR_ALREADY_EXISTS;
#endif
}

static HANDLE LockStore(const TCHAR *directory)
{
    TCHAR path[MAX_PATH];

    if (!RecoveryPath(path, directory, _T("lock")))
        return INVALID_HANDLE_VALUE;

    return CreateFile(path, GENERIC_READ | GENERIC_WRITE, 0, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_HIDDEN, 0);
}

static BOOL HasMarker(const TCHAR *directory, const TCHAR *name)
{
    TCHAR path[MAX_PATH];

    return RecoveryPath(path, directory, name) && GetFileAttributes(path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL RemoveMarker(const TCHAR *name)
{
    TCHAR path[MAX_PATH];

    if (!RecoveryPath(path, store, name))
        return FALSE;

    return DeleteFile(path) || GetLastError() == ERROR_FILE_NOT_FOUND;
}

static BOOL WriteMarkerIn(const TCHAR *directory, const TCHAR *name)
{
    TCHAR  path[MAX_PATH];
    HANDLE file;
    BOOL   ok;

    if (!RecoveryPath(path, directory, name))
        return FALSE;

    file = CreateFile(path, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS,
                      FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_WRITE_THROUGH, 0);

    if (file == INVALID_HANDLE_VALUE)
        return FALSE;

    ok = FlushFileBuffers(file);
    CloseHandle(file);
    return ok;
}

static BOOL WriteMarker(const TCHAR *name)
{
    return !store[0] || WriteMarkerIn(store, name);
}

// Called after the view has released its backing files. Never recurse or
// follow directory reparse points; a store contains only codec-owned files.
static void RemoveStore(const TCHAR *directory)
{
    TCHAR           pattern[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATA data;
    HANDLE          find;

    if (!RecoveryPath(pattern, directory, _T("*")))
        return;
    find = FindFirstFile(pattern, &data);

    if (find != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && RecoveryPath(path, directory, data.cFileName))
                DeleteFile(path);
        } while (FindNextFile(find, &data));

        FindClose(find);
    }
    RemoveDirectory(directory);
}

static BOOL CreateStore(void)
{
    TCHAR  root[MAX_PATH], directory[MAX_PATH], name[40];
    GUID   guid;
    HANDLE file;

    if (!RecoveryRoot(root) || FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(&guid, name, ARRAYSIZE(name)))
        return FALSE;
    if (!RecoveryPath(directory, root, name) || !CreateDirectory(directory, 0))
        return FALSE;

    file = LockStore(directory);

    if (file == INVALID_HANDLE_VALUE)
    {
        RemoveDirectory(directory);
        return FALSE;
    }

    lstrcpy(store, directory);
    lease = file;

    return TRUE;
}

static void ResetCounters(void)
{
    revision = written = changed = attempted = pending = 0;
    warned = keepSession = FALSE;
}

static BOOL Checkpoint(BOOL preserveSources)
{
    TEXTVIEWRECOVERY state    = {0};
    BOOL             modified = TextView_GetModify(g_hwndTextView);

    if (!store[0] && !CreateStore())
        return FALSE;

    state.directory       = store;
    state.preserveSources = preserveSources;

    if (g_szFileTitle[0])
        lstrcpyn(state.filename, g_szFileName, MAX_PATH);

    if (!modified && !WriteMarker(_T("clean")))
        return FALSE;

    if (!TextView_SaveState(g_hwndTextView, &state))
        return FALSE;

    if (modified && !RemoveMarker(_T("clean")))
        return FALSE;

    if (!RemoveMarker(_T("session")))
        return FALSE;

    written = revision;
    warned  = FALSE;

    return TRUE;
}

void RecoveryChanged(void)
{
    if (revision == written)
        pending = GetTickCount64();

    ++revision;
    changed = GetTickCount64();
}

BOOL RecoveryBeforeSave(void)
{
    BOOL ok = Checkpoint(TRUE);

    if (!ok)
        ShowNotifyBar(NOTIFY_RECOVERY_WRITE_FAILED);

    return ok;
}

void RecoverySaved(void)
{
    if (!WriteMarker(_T("clean")))
    {
        ShowNotifyBar(NOTIFY_RECOVERY_WRITE_FAILED);
        return;
    }

    written = revision;
}

// New/Open/Revert/Discard retire the previous document after consent.
void RecoveryReset(void)
{
    if (store[0])
    {
        WriteMarker(_T("clean"));
        CloseHandle(lease);
        lease = INVALID_HANDLE_VALUE;
        RemoveStore(store);
        store[0] = 0;
    }

    ResetCounters();
}

// Always capture the final edit, even before the idle timer has fired. FALSE
// leaves the document open so WM_CLOSE can fall back to Save/Discard/Cancel.
BOOL RecoveryClose(void)
{
    keepSession = FALSE;

    if (!TextView_GetModify(g_hwndTextView))
        return WriteMarker(_T("clean"));

    if (!Checkpoint(FALSE) || !WriteMarker(_T("session")))
    {
        ShowNotifyBar(NOTIFY_RECOVERY_WRITE_FAILED);
        return FALSE;
    }

    keepSession = TRUE;
    return TRUE;
}

// After destroying the view: retain a successfully checkpointed session, or
// clean up a saved/discarded document. Release the lease only at this point.
void RecoveryShutdown(void)
{
    if (!keepSession)
    {
        RecoveryReset();
        return;
    }

    CloseHandle(lease);
    lease    = INVALID_HANDLE_VALUE;
    store[0] = 0;
    ResetCounters();
}

void RecoveryTick(void)
{
    ULONGLONG now;

    if (!g_hwndTextView || !IsWindowEnabled(g_hwndMain))
        return;

    if (!TextView_GetModify(g_hwndTextView))
    {
        if (written != revision)
            RecoverySaved();

        return;
    }

    now = GetTickCount64();

    if (revision == written || (attempted && now - attempted < (warned ? 5000 : 1000)) ||
        (now - changed < 1500 && now - pending < 10000))
        return;

    attempted = now;

    if (Checkpoint(FALSE))
        pending = now;
    else if (!warned)
    {
        ShowNotifyBar(NOTIFY_RECOVERY_WRITE_FAILED);
        warned = TRUE;
    }
}

static int __cdecl NewestFirst(const void *a, const void *b)
{
    return -CompareFileTime(&((const RECOVERYSTORE *)a)->time, &((const RECOVERYSTORE *)b)->time);
}

// The unsaved documents kept, newest first: those no window has, with
// something to restore. A store whose file can't be read has named FALSE.
int RecoveryList(RECOVERYSTORE *stores, int max)
{
    TCHAR                     root[MAX_PATH], pattern[MAX_PATH], path[MAX_PATH];
    WIN32_FIND_DATA           data;
    WIN32_FILE_ATTRIBUTE_DATA state;
    HANDLE                    find, lock;
    int                       count = 0;

    if (!RecoveryRoot(root) || !RecoveryPath(pattern, root, _T("*")))
        return 0;

    find = FindFirstFile(pattern, &data);

    if (find == INVALID_HANDLE_VALUE)
        return 0;

    do
    {
        RECOVERYSTORE *item = &stores[count];

        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
            (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) || data.cFileName[0] != _T('{'))
            continue;

        if (!RecoveryPath(item->directory, root, data.cFileName) || HasMarker(item->directory, _T("clean")) ||
            !RecoveryPath(path, item->directory, _T("state.bin")) ||
            !GetFileAttributesEx(path, GetFileExInfoStandard, &state))
            continue;

        // a window has it
        if ((lock = LockStore(item->directory)) == INVALID_HANDLE_VALUE)
            continue;

        CloseHandle(lock);
        item->time  = state.ftLastWriteTime;
        item->named = TextViewStateFilename(item->directory, item->filename, MAX_PATH);

        if (!item->named)
            item->filename[0] = 0;

        count++;
    } while (count < max && FindNextFile(find, &data));

    FindClose(find);

    if (count > 1)
        qsort(stores, count, sizeof(*stores), NewestFirst);

    return count;
}

// The kept changes for a file, if there are any
BOOL RecoveryStoreFor(const TCHAR *filename, TCHAR *directory)
{
    RECOVERYSTORE stores[RECOVERY_LIST_MAX];
    int           count = RecoveryList(stores, RECOVERY_LIST_MAX);
    int           i;

    for (i = 0; i < count; i++)
    {
        if (stores[i].named && stores[i].filename[0] && lstrcmpi(stores[i].filename, filename) == 0)
        {
            lstrcpy(directory, stores[i].directory);
            return TRUE;
        }
    }

    return FALSE;
}

// A store's changes, in place of the window's document, whose own store goes:
// 1 if they're restored, 0 if a window has it or it was saved since, -1 if
// it can't be read (or the file it was made from has changed)
static int RestoreStore(HWND hwnd, const TCHAR *directory, BOOL *originalUnavailable)
{
    TEXTVIEWRECOVERY state = {0};
    TCHAR            restored[MAX_PATH];
    HANDLE           file = LockStore(directory);
    BOOL             session;

    if (file == INVALID_HANDLE_VALUE)
        return 0;

    if (HasMarker(directory, _T("clean")))
    {
        CloseHandle(file);
        return 0;
    }

    lstrcpy(restored, directory);
    session         = HasMarker(restored, _T("session"));
    state.directory = restored;

    if (!TextView_LoadState(g_hwndTextView, &state))
    {
        CloseHandle(file);
        *originalUnavailable = *originalUnavailable || state.originalUnavailable;
        return -1;
    }

    RecoveryReset();
    lstrcpy(store, restored);
    lease = file;
    RemoveMarker(_T("session"));
    written   = revision;
    attempted = GetTickCount64();
    ShowRecoveredFile(hwnd, state.filename);

    if (session)
        ShowNotifyBar(state.filename[0] ? NOTIFY_SESSION_RESTORED : NOTIFY_SESSION_RESTORED_UNTITLED);

    return 1;
}

// As Neatpad starts: the newest unsaved document kept
BOOL RecoveryRestore(HWND hwnd)
{
    RECOVERYSTORE stores[RECOVERY_LIST_MAX];
    int           count  = RecoveryList(stores, RECOVERY_LIST_MAX);
    BOOL          failed = FALSE, originalUnavailable = FALSE;
    int           i;

    for (i = 0; i < count; i++)
    {
        int result = RestoreStore(hwnd, stores[i].directory, &originalUnavailable);

        if (result > 0)
            return TRUE;

        failed = failed || result < 0;
    }

    if (failed)
        ShowNotifyBar(originalUnavailable ? NOTIFY_RECOVERY_ORIGINAL_CHANGED : NOTIFY_RECOVERY_READ_FAILED);

    return FALSE;
}

// One store's changes, from File > Recent or as its file opens. FALSE, with the
// notification bar saying why, if they can't be restored.
BOOL RecoveryRestoreStore(HWND hwnd, const TCHAR *directory)
{
    BOOL originalUnavailable = FALSE;
    int  result              = RestoreStore(hwnd, directory, &originalUnavailable);

    if (result < 0)
        ShowNotifyBar(originalUnavailable ? NOTIFY_RECOVERY_ORIGINAL_CHANGED : NOTIFY_RECOVERY_READ_FAILED);

    return result > 0;
}

// A store's changes thrown away, as they can't be used: its file has changed
BOOL RecoveryDiscardStore(const TCHAR *directory)
{
    HANDLE file = LockStore(directory);

    if (file == INVALID_HANDLE_VALUE)
        return FALSE;

    WriteMarkerIn(directory, _T("clean"));
    CloseHandle(file);
    RemoveStore(directory);
    return TRUE;
}

void RecoveryRevert(HWND hwnd)
{
    if (!g_szFileTitle[0])
    {
        SendMessage(hwnd, WM_COMMAND, IDM_FILE_NEW, 0);
        return;
    }

    if (GetFileAttributes(g_szFileName) == INVALID_FILE_ATTRIBUTES)
    {
        MessageBox(hwnd, _T("The saved file is unavailable. Your recovered changes are still open."), APP_TITLE,
                   MB_OK | MB_ICONINFORMATION);
        return;
    }

    NeatpadReloadFile(hwnd);
}
