// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextViewWndProc.cpp
//
//	PURPOSE:	The TextView window: its class, its window procedure, and the
//				messages that turn into calls to the engine
//
//	NOTES:		www.catch22.net
//
#define _WIN32_WINNT 0x501
#define STRICT
#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <tchar.h>
#include <uxtheme.h>
#include <vssym32.h>

// for the EM_xxx message constants
#include <richedit.h>

#include "TextViewWin32.h"
#include "../TextView.h"
#include "../TextViewInternal.h"
#include "../../Neatpad/win32/chrome/OverScroll.h"

#if !defined(UNICODE)
#error "Please build as Unicode only!"
#endif

#pragma comment(lib, "comctl32.lib")

//
//	A 64-bit value as a message result: exact wherever it fits (always on x64),
//	otherwise the largest positive result, so it never reads as 0 or -1
//
static LRESULT ResultFromSize(size_w value)
{
    return value > (size_w)MAXLONG_PTR ? MAXLONG_PTR : (LRESULT)value;
}

// A TEXTVIEWFIND as the engine's TextViewFind, or 0 for none
static const TextViewFind *FindFrom(const TEXTVIEWFIND *from, TextViewFind *to)
{
    if (from == 0)
        return 0;

    to->text          = from->text;
    to->length        = from->length;
    to->backwards     = from->backwards != FALSE;
    to->wrap          = from->wrap != FALSE;
    to->matchcase     = from->matchcase != FALSE;
    to->wholeword     = from->wholeword != FALSE;
    to->regex         = from->regex != FALSE;
    to->replace       = from->replace;
    to->replacelength = from->replacelength;
    return to;
}

static BOOL DocStatsMessage(TextView *view, TEXTVIEWDOCSTATS *to)
{
    TextViewDocStats stats;

    if (to == 0 || !view->GetDocStats(&stats))
        return FALSE;

    to->byte_count       = stats.byte_count;
    to->char_count       = stats.char_count;
    to->char_count_known = stats.char_count_known;
    to->sel_byte_count   = stats.sel_byte_count;
    to->sel_char_count   = stats.sel_char_count;
    to->linebreaks_seen  = stats.linebreaks_seen;
    return TRUE;
}

//
//	Save or restore recovery state through a TEXTVIEWRECOVERY: its file name
//	goes to the engine and, after a restore, comes back
//
static BOOL RecoveryState(TextView *view, TEXTVIEWRECOVERY *state, bool save)
{
    TextViewRecovery recovery;
    size_t           length = 0;
    bool             done;

    if (state == 0 || state->directory == 0)
        return FALSE;

    while (length < MAX_PATH && state->filename[length])
        ++length;

    recovery.directory           = state->directory;
    recovery.filename.assign(state->filename, length);
    recovery.originalUnavailable = false;
    recovery.preserveSources     = state->preserveSources != FALSE;

    done = save ? view->SaveState(&recovery) : view->LoadState(&recovery);

    state->originalUnavailable = recovery.originalUnavailable;

    // a restored name always fits: recovery keeps no longer one
    if (done && !save)
    {
        for (size_t i = 0; i < recovery.filename.size(); ++i)
            state->filename[i] = recovery.filename[i];

        state->filename[recovery.filename.size()] = 0;
    }

    return done;
}

static std::string ResourceText(UINT id)
{
    HMODULE     module   = GetModuleHandle(0);
    HRSRC       resource = FindResource(module, MAKEINTRESOURCE(id), RT_RCDATA);
    DWORD       size     = resource ? SizeofResource(module, resource) : 0;
    HGLOBAL     data     = size ? LoadResource(module, resource) : 0;
    const char *text     = data ? static_cast<const char *>(LockResource(data)) : 0;

    return text ? std::string(text, size) : std::string();
}

static BOOL SetPaletteText(TextView *view, const TEXTVIEWPALETTE *settings,
                           std::map<std::string, uint32_t> *windowColours)
{
    if (!settings)
        return FALSE;

    std::vector<std::string> palettes;
    TextPalette              palette;

    palettes.push_back(settings->base ? settings->base : "");
    if (settings->overlay)
        palettes.push_back(settings->overlay);

    for (const std::string &text : palettes)
    {
        if (PaletteName(text).empty())
            return FALSE;
    }

    ResolvePalette(palettes, settings->dark != FALSE, settings->accent, &palette);

    if (settings->legacyColours)
    {
        for (int i = 0; i < TXC_MAX_COLOURS; ++i)
            palette.colours[i] = settings->legacyColours[i];

        // Classic's emphasis and punctuation use the document's foreground, including a custom one.
        palette.syntax[(int)SyntaxKind::Strong].colour = palette.colours[TXC_FOREGROUND];
        palette.syntax[(int)SyntaxKind::Emphasis].colour = palette.colours[TXC_FOREGROUND];
        palette.syntax[(int)SyntaxKind::Punctuation].colour = palette.colours[TXC_FOREGROUND];
    }

    view->SetPalette(palette);
    *windowColours = palette.window;
    return TRUE;
}

// Text in the build's units (UTF-16) from UTF-8, cut to fit size characters
static void Utf8ToText(const std::string &from, TCHAR *to, int size)
{
    int length = MultiByteToWideChar(CP_UTF8, 0, from.c_str(), -1, to, size);

    if (length == 0)
    {
        // too long, or not UTF-8: as much as fits
        to[0] = 0;
        MultiByteToWideChar(CP_UTF8, 0, from.c_str(), (int)from.size(), to, size - 1);
        to[size - 1] = 0;
    }
}

void TextViewWin32::SetSyntaxResources(const UINT *ids, UINT count)
{
    m_syntaxDefinitions.clear();

    for (UINT i = 0; i < count; ++i)
    {
        std::string text = ResourceText(ids[i]);

        if (!text.empty())
            m_syntaxDefinitions.push_back(std::move(text));
    }

    m_nSyntax       = -1;
    m_fSyntaxPicked = false;
    m_pView->SetSyntax(0);
}

void TextViewWin32::SetSyntaxDefinitions(const char *const *texts, UINT count)
{
    m_syntaxDefinitions.clear();

    for (UINT i = 0; i < count; ++i)
    {
        if (texts[i] && texts[i][0])
            m_syntaxDefinitions.push_back(texts[i]);
    }

    m_nSyntax       = -1;
    m_fSyntaxPicked = false;
    m_pView->SetSyntax(0);
}

//
//	Colour the document by the first definition its file's name matches, if
//	any. With keepPicked (a save), a language the user picked stays, unless
//	the new name is one a definition is for.
//
void TextViewWin32::ChooseSyntax(const WCHAR *filename, bool keepPicked)
{
    int chosen = -1;

    if (m_syntaxDefinitions.empty())
        return;

    if (filename && filename[0])
    {
        int         length = WideCharToMultiByte(CP_UTF8, 0, filename, -1, 0, 0, 0, 0);
        std::string name(length, '\0');

        if (length && WideCharToMultiByte(CP_UTF8, 0, filename, -1, &name[0], length, 0, 0))
        {
            std::vector<const char *> definitions;

            for (const std::string &definition : m_syntaxDefinitions)
                definitions.push_back(definition.c_str());

            chosen = m_pView->ChooseSyntax(definitions.data(), (int)definitions.size(), name.c_str());
        }
        else
        {
            m_pView->SetSyntax(0);
        }
    }
    else
    {
        m_pView->SetSyntax(0);
    }

    if (chosen < 0 && keepPicked && m_fSyntaxPicked)
    {
        if (m_nSyntax >= 0)
            m_pView->SetSyntax(m_syntaxDefinitions[m_nSyntax].c_str());

        return;
    }

    m_nSyntax       = chosen;
    m_fSyntaxPicked = false;
}

// The user picks a definition, or -1 for plain text
BOOL TextViewWin32::PickSyntax(int index)
{
    if (index >= (int)m_syntaxDefinitions.size())
        return FALSE;

    if (index < 0)
    {
        m_pView->SetSyntax(0);
        index = -1;
    }
    else if (!m_pView->SetSyntax(m_syntaxDefinitions[index].c_str()))
    {
        return FALSE;
    }

    m_nSyntax       = index;
    m_fSyntaxPicked = true;
    return TRUE;
}

// A definition's language, in name (TV_MAX_LANGUAGE_NAME characters)
BOOL TextViewWin32::SyntaxName(int index, TCHAR *name)
{
    SyntaxDefinition definition;

    if (index < 0 || index >= (int)m_syntaxDefinitions.size() || name == 0)
        return FALSE;

    name[0] = 0;

    if (ParseSyntax(m_syntaxDefinitions[index], &definition, 0))
        Utf8ToText(definition.language, name, TV_MAX_LANGUAGE_NAME);

    return TRUE;
}

// Whether a definition reads, and if not, what's wrong in error (TV_MAX_SYNTAX_ERROR characters)
static BOOL CheckSyntax(const char *text, TCHAR *error)
{
    SyntaxDefinition definition;
    std::string      problem;

    if (error)
        error[0] = 0;

    if (text == 0)
        return FALSE;

    if (ParseSyntax(text, &definition, &problem))
        return TRUE;

    if (error)
        Utf8ToText(problem, error, TV_MAX_SYNTAX_ERROR);

    return FALSE;
}

//
//	The window's own messages, and the TXM_* and EM_* messages of its API
//
LRESULT TextViewWin32::WndProc(UINT msg, WPARAM wParam, LPARAM lParam)
{
    TextView *view = m_pView;

    switch (msg)
    {
    // Draw contents of TextView whenever window needs updating
    case WM_ERASEBKGND:
        return 1;

    // Need to custom-draw the border for XP/Vista themes
    case WM_NCPAINT:
        return OnNcPaint((HRGN)wParam);

    case WM_PAINT:
        return OnPaint();

    // overlay scrollbars, in place of its own (OverScroll.h)
    case WM_CREATE:
        InitializeOverSB(m_hWnd);
        ColourScrollbars();
        break;

    // the border's theme, again, as the system's changes
    case WM_THEMECHANGED:
        CloseThemeData(m_hTheme);
        m_hTheme = OpenThemeData(m_hWnd, L"edit");
        break;

    case WM_PRINTCLIENT:
        return OnPrintClient((HDC)wParam);

    // Set a new font: the default font is always #0
    case WM_SETFONT:
        SetFont(0, (HFONT)wParam);
        view->FontsChanged();
        return 0;

    // the engine's size is less the padding at the right (ClientSize)
    case WM_SIZE:
        Resized(LOWORD(lParam), HIWORD(lParam));
        return view->OnSize((UINT)wParam, max(LOWORD(lParam) - RightPadding(), 0), HIWORD(lParam));

    case WM_VSCROLL:
        return view->OnVScroll(LOWORD(wParam), HIWORD(wParam));

    case WM_HSCROLL:
        return view->OnHScroll(LOWORD(wParam), HIWORD(wParam));

    // Grab the keyboard focus on a click
    case WM_MOUSEACTIVATE:
        SetFocus(m_hWnd);
        return MA_ACTIVATE;

    case WM_CONTEXTMENU:
        return OnContextMenu((HWND)wParam, (short)LOWORD(lParam), (short)HIWORD(lParam));

    // the parent's context menu: the parent enables its items, as for its own menus
    case WM_INITMENU:
        if (m_hUserMenu && (HMENU)wParam != 0)
            return SendMessage(GetParent(m_hWnd), WM_INITMENU, wParam, lParam);

        break;

    // Ctrl+wheel is left to DefWindowProc, which passes it to the parent to zoom
    case WM_MOUSEWHEEL:
        if (GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL)
        {
            break;
        }

        return view->OnMouseWheel((short)HIWORD(wParam));

    case WM_SETFOCUS:
        return view->OnSetFocus();

    case WM_KILLFOCUS:
        return view->OnKillFocus();

    // make sure we get arrow-keys, enter, tab, etc when hosted inside a dialog
    case WM_GETDLGCODE:
        return DLGC_WANTALLKEYS;

    case WM_LBUTTONDOWN:
        return view->OnLButtonDown((UINT)wParam, (short)LOWORD(lParam), (short)HIWORD(lParam));

    case WM_LBUTTONUP:
        return view->OnLButtonUp((UINT)wParam, (short)LOWORD(lParam), (short)HIWORD(lParam));

    case WM_LBUTTONDBLCLK:
        return view->OnLButtonDblClick((UINT)wParam, (short)LOWORD(lParam), (short)HIWORD(lParam));

    case WM_MOUSEMOVE:
        return view->OnMouseMove((UINT)wParam, (short)LOWORD(lParam), (short)HIWORD(lParam));

    case WM_KEYDOWN:
        return view->OnKeyDown((UINT)wParam, (UINT)lParam);

    case WM_UNDO:
    case TXM_UNDO:
    case EM_UNDO:
        return view->Undo();

    case TXM_REDO:
    case EM_REDO:
        return view->Redo();

    case TXM_CANUNDO:
    case EM_CANUNDO:
        return view->CanUndo();

    case TXM_CANREDO:
    case EM_CANREDO:
        return view->CanRedo();

    // whether the text differs from its file, as an edit control reports it
    case EM_GETMODIFY:
        return view->FileDoc()->modified();

    case WM_CHAR:
        return view->OnChar((UINT)wParam, (UINT)lParam);

    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT)
        {
            return TRUE;
        }

        break;

    case WM_COPY:
        return view->OnCopy();

    case WM_CUT:
        return view->OnCut();

    case WM_PASTE:
        return view->OnPaste();

    case WM_CLEAR:
        return view->OnClear();

    // the Win32 EDIT control messages (win32/TextViewEdit.cpp)
    case WM_GETTEXT:
    case WM_GETTEXTLENGTH:
    case EM_GETLINE:
    case EM_GETLINECOUNT:
    case EM_GETFIRSTVISIBLELINE:
    case EM_GETSEL:
    case EM_SETSEL:
    case EM_LINEFROMCHAR:
    case EM_LINEINDEX:
    case EM_LINELENGTH:
    case EM_POSFROMCHAR:
    case EM_CHARFROMPOS:
    case EM_REPLACESEL:
    case EM_SCROLLCARET:
    case EM_LINESCROLL:
        return view->EditMessage(msg, wParam, lParam);

    case WM_TIMER:
        return view->OnTimer((UINT_PTR)wParam);

    case TXM_SETSYNTAXRESOURCES:
        SetSyntaxResources((const UINT *)lParam, (UINT)wParam);
        return 0;

    case TXM_SETSYNTAXDEFINITIONS:
        SetSyntaxDefinitions((const char *const *)lParam, (UINT)wParam);
        return 0;

    case TXM_CHECKSYNTAX:
        return CheckSyntax((const char *)lParam, (TCHAR *)wParam);

    case TXM_GETSYNTAX:
        return m_nSyntax;

    case TXM_SETSYNTAX:
        return PickSyntax((int)wParam);

    case TXM_GETSYNTAXNAME:
        return SyntaxName((int)wParam, (TCHAR *)lParam);

    case TXM_SETSYNTAXRESOURCE:
    {
        std::string definition = ResourceText((UINT)wParam);

        return !definition.empty() && view->SetSyntax(definition.c_str());
    }

    case TXM_SETPALETTE:
    {
        BOOL done = SetPaletteText(view, (const TEXTVIEWPALETTE *)lParam, &m_windowColours);

        // the border too, on a dark palette, is in its colours
        ColourScrollbars();
        RedrawWindow(m_hWnd, 0, 0, RDW_FRAME | RDW_INVALIDATE);
        return done;
    }

    case TXM_JUMPTOBRACKET:
        return view->JumpToBracket();

    case TXM_FORMAT:
        return view->Format((uint32_t)wParam);

    case TXM_CANFORMAT:
        return view->CanFormat((uint32_t)wParam);

    case TXM_GETWINDOWCOLOUR:
    {
        auto found = m_windowColours.find((const char *)wParam);

        if (found == m_windowColours.end() || lParam == 0)
            return FALSE;

        *(COLORREF *)lParam = found->second;
        return TRUE;
    }

    case TXM_OPENFILE:
    case TXM_TAILFILE:
    case TXM_SAVEFILE:
    {
        const TCHAR *filename = (const TCHAR *)lParam;
        bool         done;

        if (msg == TXM_OPENFILE)
            done = view->OpenFile(filename, -1, false);
        else if (msg == TXM_TAILFILE)
            done = view->TailFile(filename);
        else
            done = view->SaveFile(filename, LOBYTE(LOWORD(wParam)), HIWORD(wParam), HIBYTE(LOWORD(wParam)));

        if (done)
            ChooseSyntax(filename, msg == TXM_SAVEFILE);

        return done;
    }

    case TXM_SAVESTATE:
        return RecoveryState(view, (TEXTVIEWRECOVERY *)lParam, true);

    case TXM_LOADSTATE:
    {
        TEXTVIEWRECOVERY *state = (TEXTVIEWRECOVERY *)lParam;

        if (!RecoveryState(view, state, false))
            return FALSE;

        ChooseSyntax(state->filename);
        return TRUE;
    }

    case TXM_UPDATETAIL:
        return view->UpdateTail();

    case TXM_CLEAR:
        ChooseSyntax(0);
        return view->ClearFile();

    case TXM_SETLINESPACING:
        return view->SetLineSpacing((int)wParam, (int)lParam);

    case TXM_ADDFONT:
        return AddFont((HFONT)wParam);

    case TXM_ADDFONTFALLBACK:
        return AddFontFallback((int)wParam, (HFONT)lParam);

    case TXM_CLEARFONTFALLBACKS:
        return ClearFontFallbacks((int)wParam);

    case TXM_SETCOLOR:
    {
        LRESULT old = view->SetColour((UINT)wParam, (COLORREF)lParam);

        ColourScrollbars();
        return old;
    }

    case TXM_GETCOLOR:
        return view->GetColour((UINT)wParam);

    case TXM_SETSTYLE:
        return view->SetStyle((ULONG)wParam, (ULONG)lParam);

    case TXM_SETCARETWIDTH:
        return view->SetCaretWidth((int)wParam);

    case TXM_SETIMAGELIST:
        m_hImageList = (HIMAGELIST)wParam;
        return TRUE;

    case TXM_SETLONGLINE:
        return view->SetLongLine((int)lParam);

    case TXM_SETLINEIMAGE:
        return view->SetLineImage((ULONG)wParam, (ULONG)lParam);

    case TXM_GETFORMAT:
        return view->FileDoc()->getformat();

    case TXM_GETBOM:
        return view->FileDoc()->has_bom();

    case TXM_GETLINEFORMAT:
        return view->LineFormat();

    case TXM_SETTABWIDTH:
        return view->SetTabWidth((UINT)wParam);

    case TXM_SETFILTERCONTEXT:
        return view->SetFilterContext((UINT)wParam);

    case TXM_SETINMEMORYLIMIT:
        view->FileDoc()->set_in_memory_limit(wParam);
        return 0;

    case TXM_CONVERTLINEBREAKS:
        return view->ConvertLineBreaks((UINT)wParam);

    case TXM_GETSELSIZE:
        return ResultFromSize(view->SelectionSize());

    case TXM_SETSELALL:
        return view->SelectAll();

    // -1 while the caret is past the indexed part of a UTF-8 or UTF-32 document
    case TXM_GETCURPOS:
    {
        size_w offset_chars;

        return view->CursorOffset(&offset_chars) == TDR_OK ? ResultFromSize(offset_chars) : -1;
    }

    case TXM_GETCURLINE:
    {
        size_w lineno = 0;

        view->CursorLine(&lineno);
        return ResultFromSize(lineno);
    }

    case TXM_GETCURCOL:
        return ResultFromSize(view->CursorColumn());

    // filtered, the view is read-only, but the document may not be
    case TXM_GETEDITMODE:
        return view->GetEditMode();

    case TXM_GETCURLINEKNOWN:
    {
        size_w lineno;

        return view->CursorLine(&lineno) == TDR_OK;
    }

    case TXM_GETDOCSTATS:
        return DocStatsMessage(view, (TEXTVIEWDOCSTATS *)lParam);

    case TXM_GETCURSORINFO:
    {
        TextViewCursorInfo info;

        if (lParam == 0)
        {
            return FALSE;
        }

        view->FillCursorInfo(&info);
        ToWin32(info, (TVNCURSORINFO *)lParam);
        return TRUE;
    }

    case TXM_INDEXFILE:
        return view->IndexFile((BOOL)wParam);

    // the line number comes in two halves
    case TXM_GOTOLINE:
    case TXM_CANGOTOLINE:
        return view->GotoLine((size_w)(DWORD)wParam | ((size_w)(DWORD)lParam << 32), msg == TXM_GOTOLINE);

    case TXM_GETINDEXINFO:
    {
        TextViewIndexInfo info;

        if (lParam == 0)
        {
            return FALSE;
        }

        view->FillIndexInfo(&info);
        ToWin32(info, (TVNINDEXINFO *)lParam);
        return TRUE;
    }

    case TXM_FINDTEXT:
    {
        TextViewFind find;

        return view->FindText(FindFrom((TEXTVIEWFIND *)lParam, &find));
    }

    case TXM_SHOWMATCHES:
    {
        TextViewFind find;

        return view->ShowMatches(FindFrom((TEXTVIEWFIND *)lParam, &find), (BOOL)wParam);
    }

    case TXM_REPLACETEXT:
    {
        TextViewFind find;

        return ResultFromSize(view->ReplaceText(FindFrom((TEXTVIEWFIND *)lParam, &find), (BOOL)wParam));
    }

    case TXM_SETEDITMODE:
        return view->SetEditMode((UINT)wParam);

    case TXM_SETCONTEXTMENU:
        m_hUserMenu = (HMENU)wParam;
        return 0;

    default:
        break;
    }

    return DefWindowProc(m_hWnd, msg, wParam, lParam);
}

//
//	The overlay scrollbars in the palette's colours: the track the text's
//	background, the thumb the line numbers' colour, and the text's colour at
//	60% (75% dragged) under the pointer. Whether the background's dark says how
//	the border is drawn.
//
static COLORREF Mix(COLORREF a, COLORREF b, int percent)
{
    return RGB(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * percent / 100,
               GetGValue(a) + (GetGValue(b) - GetGValue(a)) * percent / 100,
               GetBValue(a) + (GetBValue(b) - GetBValue(a)) * percent / 100);
}

void TextViewWin32::ColourScrollbars()
{
    COLORREF     back = m_pView->GetColour(TXC_BACKGROUND);
    COLORREF     text = m_pView->GetColour(TXC_FOREGROUND);
    OVERSBCOLORS colours;

    colours.crTrack        = back;
    colours.crThumb        = m_pView->GetColour(TXC_LINENUMBERTEXT);
    colours.crThumbHot     = Mix(back, text, 60);
    colours.crThumbPressed = Mix(back, text, 75);
    OverSB_SetColors(m_hWnd, &colours);

    m_nDark = GetRValue(back) * 2126 + GetGValue(back) * 7152 + GetBValue(back) * 722 < 128 * 10000;
}

//
//	Need to custom-draw the non-client area when using XP/Vista themes,
//	otherwise the border looks old-style. On a dark palette the edit theme's
//	light border would glare, so it's the text's background, edged in the
//	line numbers' colour. Without WS_EX_CLIENTEDGE there's no border.
//
LONG TextViewWin32::OnNcPaint(HRGN hrgnUpdate)
{
    HRGN hrgnClip = hrgnUpdate;

    if (m_hTheme != 0 && (GetWindowLongPtr(m_hWnd, GWL_EXSTYLE) & WS_EX_CLIENTEDGE))
    {
        HDC   hdc = GetWindowDC(m_hWnd);
        RECT  rc;
        RECT  rcWindow;
        DWORD state = ETS_NORMAL;

        if (!IsWindowEnabled(m_hWnd))
        {
            state = ETS_DISABLED;
        }
        else if (GetFocus() == m_hWnd)
        {
            state = ETS_HOT;
        }
        else
        {
            state = ETS_NORMAL;
        }

        GetWindowRect(m_hWnd, &rcWindow);
        GetClientRect(m_hWnd, &rc);
        ClientToScreen(m_hWnd, (POINT *)&rc.left);
        ClientToScreen(m_hWnd, (POINT *)&rc.right);
        rc.right  = rcWindow.right - (rc.left - rcWindow.left);
        rc.bottom = rcWindow.bottom - (rc.top - rcWindow.top);

        hrgnClip = CreateRectRgn(rc.left, rc.top, rc.right, rc.bottom);

        if (hrgnUpdate != (HRGN)1)
        {
            CombineRgn(hrgnClip, hrgnClip, hrgnUpdate, RGN_AND);
        }

        OffsetRect(&rc, -rcWindow.left, -rcWindow.top);

        ExcludeClipRect(hdc, rc.left, rc.top, rc.right, rc.bottom);
        OffsetRect(&rcWindow, -rcWindow.left, -rcWindow.top);

        if (m_nDark == 1)
        {
            COLORREF back = m_pView->GetColour(TXC_BACKGROUND);
            COLORREF edge = m_pView->GetColour(TXC_LINENUMBERTEXT);
            COLORREF frame =
                RGB((GetRValue(back) * 2 + GetRValue(edge)) / 3, (GetGValue(back) * 2 + GetGValue(edge)) / 3,
                    (GetBValue(back) * 2 + GetBValue(edge)) / 3);

            SetDCBrushColor(hdc, back);
            FillRect(hdc, &rcWindow, (HBRUSH)GetStockObject(DC_BRUSH));
            SetDCBrushColor(hdc, frame);
            FrameRect(hdc, &rcWindow, (HBRUSH)GetStockObject(DC_BRUSH));
        }
        else
        {
            DrawThemeBackground(m_hTheme, hdc, 6, state, &rcWindow, NULL);
        }

        ReleaseDC(m_hWnd, hdc);
    }

    return (LONG)DefWindowProc(m_hWnd, WM_NCPAINT, (WPARAM)hrgnClip, 0);
}

//
//	The view's own context menu: what it can do now
//
HMENU TextViewWin32::CreateContextMenu()
{
    HMENU hMenu = CreatePopupMenu();

    // do we have a selection?
    UINT fSelection = m_pView->SelectionSize() > 0 ? MF_ENABLED : MF_DISABLED | MF_GRAYED;

    // is there text on the clipboard?
    UINT fClipboard = (IsClipboardFormatAvailable(CF_TEXT) || IsClipboardFormatAvailable(CF_UNICODETEXT))
                          ? MF_ENABLED
                          : MF_GRAYED | MF_DISABLED;

    UINT fCanUndo = m_pView->CanUndo() ? MF_ENABLED : MF_GRAYED | MF_DISABLED;
    UINT fCanRedo = m_pView->CanRedo() ? MF_ENABLED : MF_GRAYED | MF_DISABLED;

    // as GTK's text views: editing, then undo, then Select All
    AppendMenu(hMenu, MF_STRING | fSelection, WM_CUT, _T("Cu&t"));
    AppendMenu(hMenu, MF_STRING | fSelection, WM_COPY, _T("&Copy"));
    AppendMenu(hMenu, MF_STRING | fClipboard, WM_PASTE, _T("&Paste"));
    AppendMenu(hMenu, MF_STRING | fSelection, WM_CLEAR, _T("&Delete"));
    AppendMenu(hMenu, MF_SEPARATOR, 0, 0);
    AppendMenu(hMenu, MF_STRING | fCanUndo, WM_UNDO, _T("&Undo"));
    AppendMenu(hMenu, MF_STRING | fCanRedo, TXM_REDO, _T("&Redo"));
    AppendMenu(hMenu, MF_SEPARATOR, 0, 0);
    AppendMenu(hMenu, MF_STRING | MF_ENABLED, TXM_SETSELALL, _T("Select &All"));

    return hMenu;
}

//
//	WM_CONTEXTMENU
//
//	Respond to right-click message
//
LONG TextViewWin32::OnContextMenu(HWND hwndParam, int x, int y)
{
    // Shift+F10 or the Menu key: below the caret, as GTK's text views, kept in the view
    if (x == -1 && y == -1)
    {
        POINT pt;
        RECT  client;

        GetClientRect(m_hWnd, &client);
        GetCaretPos(&pt);
        pt.y += m_nCaretHeight;
        pt.x = max(client.left, min(pt.x, client.right - 1));
        pt.y = max(client.top, min(pt.y, client.bottom - 1));
        ClientToScreen(m_hWnd, &pt);
        x = pt.x;
        y = pt.y;
    }

    if (m_hUserMenu == 0)
    {
        HMENU hMenu = CreateContextMenu();
        UINT  uCmd  = TrackPopupMenu(hMenu, TPM_RETURNCMD, x, y, 0, m_hWnd, 0);

        if (uCmd != 0)
        {
            PostMessage(m_hWnd, uCmd, 0, 0);
        }

        return 0;
    }
    else
    {
        UINT uCmd = TrackPopupMenu(m_hUserMenu, TPM_RETURNCMD, x, y, 0, m_hWnd, 0);

        if (uCmd != 0)
        {
            PostMessage(GetParent(m_hWnd), WM_COMMAND, MAKEWPARAM(uCmd, 0), (LPARAM)GetParent(m_hWnd));
        }

        return 0;
    }
}

//
//	Win32 TextView window procedure stub
//
static LRESULT WINAPI TextViewWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    TextViewWin32 *ptv = (TextViewWin32 *)GetWindowLongPtr(hwnd, 0);

    switch (msg)
    {
    // First message received by any window - make a new TextView object
    // and store pointer to it in our extra-window-bytes
    case WM_NCCREATE:

        if ((ptv = new TextViewWin32(hwnd)) == 0)
        {
            return FALSE;
        }

        SetWindowLongPtr(hwnd, 0, (LONG_PTR)ptv);
        return TRUE;

    // Last message received by any window - delete the TextView object
    case WM_NCDESTROY:
        delete ptv;
        SetWindowLongPtr(hwnd, 0, 0);
        return 0;

    // Pass everything to the TextView window procedure
    default:
        if (ptv)
        {
            return ptv->WndProc(msg, wParam, lParam);
        }
        else
        {
            return 0;
        }
    }
}

//
//	Register the TextView window class
//
BOOL InitTextView()
{
    WNDCLASSEX wcx;

    // Window class for the main application parent window
    wcx.cbSize        = sizeof(wcx);
    wcx.style         = CS_DBLCLKS;
    wcx.lpfnWndProc   = TextViewWndProc;
    wcx.cbClsExtra    = 0;
    wcx.cbWndExtra    = sizeof(TextViewWin32 *);
    wcx.hInstance     = GetModuleHandle(0);
    wcx.hIcon         = 0;
    wcx.hCursor       = LoadCursor(NULL, IDC_IBEAM);
    wcx.hbrBackground = (HBRUSH)0; // NO FLICKERING FOR US!!
    wcx.lpszMenuName  = 0;
    wcx.lpszClassName = TEXTVIEW_CLASS;
    wcx.hIconSm       = 0;

    return RegisterClassEx(&wcx) ? TRUE : FALSE;
}

//
//	Create a TextView control! It has no border, so it meets what's round it:
//	give it WS_EX_CLIENTEDGE for one, as the Options dialog's preview has.
//
HWND CreateTextView(HWND hwndParent)
{
    return CreateWindowEx(0, TEXTVIEW_CLASS, _T(""), WS_CHILD | WS_VISIBLE | WS_CLIPCHILDREN, 0, 0, 0, 0, hwndParent, 0,
                          GetModuleHandle(0), 0);
}
