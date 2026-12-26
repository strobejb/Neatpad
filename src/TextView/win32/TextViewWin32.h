// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

#pragma once

#ifndef NEATPAD_TEXTVIEW_WIN32_INCLUDED
#define NEATPAD_TEXTVIEW_WIN32_INCLUDED

#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>

#include <map>
#include <string>
#include <vector>

#include "../TextViewHost.h"
#include "../TextView.h"
#include "UspLib/usplib.h"

class TextView;
class UspTextLayout;

//
//	The engine's notification structures as the Win32 API's, for TVN_*
//	notifications and the TXM_* messages that fill them
//
inline void ToWin32(const TextViewCursorInfo &from, TVNCURSORINFO *to)
{
    to->nLineNo      = from.nLineNo;
    to->nColumnNo    = from.nColumnNo;
    to->nOffset      = from.nOffset;
    to->fLineNoKnown = from.fLineNoKnown;
    to->fOffsetKnown = from.fOffsetKnown;
}

inline void ToWin32(const TextViewIndexInfo &from, TVNINDEXINFO *to)
{
    to->nPercent   = from.nPercent;
    to->fIndexing  = from.fIndexing;
    to->nLineCount = from.nLineCount;
}

//
//	TextViewWin32 - the TextView window. The window holds it, and it holds the
//	engine: it turns the window's messages into calls to the engine, and does
//	what the engine asks of its host.
//
class TextViewWin32 : public TextViewHost
{
  public:
    explicit TextViewWin32(HWND hwnd);
    ~TextViewWin32() override;

    LRESULT WndProc(UINT msg, WPARAM wParam, LPARAM lParam);

    TextView *View() const
    {
        return m_pView;
    }

    // What the margin is drawn with
    HFONT MainFont() const
    {
        return m_fonts[0].hFont;
    }

    HIMAGELIST Images() const
    {
        return m_hImageList;
    }

    void Invalidate() override;
    void InvalidateRect(int left, int top, int right, int bottom) override;
    void UpdateNow() override;

    void     ScrollPixels(int dx, int dy, int clipLeft, int clipTop, int clipRight, int clipBottom) override;
    void     SetVScroll(uint64_t max, uint64_t pos, uint64_t page) override;
    uint64_t VScrollTrackPos(uint64_t max) override;
    void     SetHScroll(int max, int pos, int page) override;
    int      HScrollTrackPos() override;

    void CreateCaret(int width, int height) override;
    void DestroyCaret() override;
    void ShowCaret() override;
    void HideCaret() override;
    void SetCaretPos(int x, int y) override;

    bool StartTimer(unsigned id, unsigned milliseconds) override;
    void StopTimer(unsigned id) override;
    void MousePosition(int *x, int *y) override;
    void CaptureMouse() override;
    void ReleaseMouse() override;
    void SetCursor(Cursor cursor) override;

    void ClientSize(int *width, int *height) override;
    bool HasFocus() override;
    bool IsActive() override;
    int  CaretWidth() override;
    int  WheelScrollLines() override;

    uint32_t    SystemColour(int index) override;
    unsigned    Modifiers() override;
    int         FontCount() override;
    void        GetFontMetrics(int font, FontMetrics *metrics) override;
    int         TextWidth(const tchar_t *text, int length) override;
    bool        MarginImageSize(int *width, int *height) override;
    TextLayout *CreateLayout() override;

    bool ReadClipboard(const std::function<void(const tchar_t *text, size_t length, bool lines)> &use) override;
    bool WriteClipboard(size_t length, const std::function<size_t(tchar_t *buffer)> &fill, bool lines) override;

    intptr_t Notify(unsigned code, void *info) override;

  private:
    friend class UspTextLayout;

    LONG  OnPaint();
    LONG  OnPrintClient(HDC hdc);
    int   RightPadding();
    void  PaintPadding(HDC hdc);
    void  Resized(int width, int height);
    void  SetFont(int idx, HFONT hFont);
    int   StyledFont(int idx, bool bold, bool italic, HDC hdc);
    void  ClearStyledFonts(int idx);
    LONG  AddFont(HFONT hFont);
    LONG  AddFontFallback(int slot, HFONT hFont);
    LONG  ClearFontFallbacks(int slot);
    LONG  OnNcPaint(HRGN hrgnUpdate);
    void  ColourScrollbars();
    LONG  OnContextMenu(HWND hwndParam, int x, int y);
    HMENU CreateContextMenu();

    void SetSyntaxResources(const UINT *ids, UINT count);
    void SetSyntaxDefinitions(const char *const *texts, UINT count);
    void ChooseSyntax(const WCHAR *filename, bool keepPicked = false);
    BOOL PickSyntax(int index);
    BOOL SyntaxName(int index, TCHAR *name);

    HWND      m_hWnd;
    TextView *m_pView;
    HTHEME    m_hTheme;
    HMENU     m_hUserMenu;     // the context menu the parent gave, if any
    HCURSOR   m_hMarginCursor; // the margin's right-pointing arrow
    int       m_nCaretHeight;  // for the keyboard's context menu, below the caret

    // fonts, the first the main one, and the margin's images
    static const int MAX_FONTS   = 32;
    static const int FONT_STYLES = 4;

    USPFONT    m_fonts[MAX_FONTS * FONT_STYLES];
    int        m_nNumFonts;
    HIMAGELIST m_hImageList;

    std::vector<std::string> m_syntaxDefinitions;
    int                      m_nSyntax       = -1;    // the definition in use, -1 for none
    bool                     m_fSyntaxPicked = false; // the user picked it (TXM_SETSYNTAX)

    std::map<std::string, uint32_t> m_windowColours; // the palette's sidebar colours, if it gives them
    int                             m_nDark = -1;    // the background's dark (1) or light (0), -1 not yet known

    int m_nWidth  = 0; // the client area's size, as WM_SIZE last gave it
    int m_nHeight = 0;
};

#endif
