// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	TextView tests: the EDIT control messages, compared with the answers of a
//	real edit control, and the commands that change the text. The windows are
//	never shown.
//
#include "tests.h"
#include "../src/TextView/TextView.h"
#include "../src/TextDocument/sequence_state.h"
#include "../src/TextView/TextViewInternal.h"
#include "../src/TextView/win32/Win32Canvas.h"
#include "../src/TextView/win32/TextViewWin32.h"
#include <tchar.h>
#include <shellapi.h>
#include "../src/Neatpad/win32/Neatpad.h"
#include "../src/Neatpad/win32/resource.h"

// Minimal host for the real C recovery controller. Controls remain hidden,
// and RECOVERY_TESTS routes all store I/O to a disposable test directory.
HWND         g_hwndTextView, g_hwndMain;
TCHAR        g_szFileName[MAX_PATH], g_szFileTitle[MAX_PATH];
static TCHAR recovery_test_root[MAX_PATH];
static UINT  recovery_notice;

extern "C" BOOL RecoveryTestRoot(TCHAR *directory)
{
    if (!recovery_test_root[0])
        return FALSE;
    lstrcpy(directory, recovery_test_root);
    return TRUE;
}

void ShowNotifyBar(UINT notice)
{
    recovery_notice = notice;
}

BOOL NeatpadReloadFile(HWND)
{
    return FALSE;
}

void ShowRecoveredFile(HWND, const TCHAR *filename)
{
    const TCHAR *title = _tcsrchr(filename, _T('\\'));
    lstrcpy(g_szFileName, filename);
    lstrcpy(g_szFileTitle, title ? title + 1 : filename);
    ShowNotifyBar(filename[0] ? NOTIFY_RECOVERED : NOTIFY_RECOVERED_UNTITLED);
}

// Draw the actual gutter into a memory bitmap; controls are never shown.
class TextViewMarginProbe
{
  public:
    static TextView *view_of(HWND hwnd)
    {
        return ((TextViewWin32 *)GetWindowLongPtr(hwnd, 0))->View();
    }

    static COLORREF colour(HWND hwnd, int index)
    {
        return view_of(hwnd)->GetColour(index);
    }

    static std::vector<TextRun> attributes(HWND hwnd, size_w lineno)
    {
        TextView *view = view_of(hwnd);
        TextCoord line;

        CHECK(view->m_pTextDoc->coord_from_lineno(lineno, &line) == TDR_OK);

        std::vector<TCHAR> text((size_t)(line.line_next - line.line_begin) + 1);
        int                length = view->m_pTextDoc->getline(line, text.data(), (uint32_t)text.size());
        std::vector<TextRun>  attr(length + 1);
        uint32_t           column = 0;

        length = view->ApplyTextAttributes(&line, column, text.data(), length, attr.data());
        attr.resize(length);
        return attr;
    }

    static size_t marker_pixels(HWND hwnd, size_w lineno, int colour_index = TXC_CHANGEDLINE)
    {
        TextView             *view   = view_of(hwnd);
        std::vector<uint32_t> pixels = paint(hwnd, lineno);
        COLORREF              colour = view->GetColour(colour_index);
        uint32_t              pixel  = (GetRValue(colour) << 16) | (GetGValue(colour) << 8) | GetBValue(colour);

        return std::count(pixels.begin(), pixels.end(), pixel);
    }

    static bool deletion_triangle(HWND hwnd, size_w lineno, bool bottom)
    {
        TextView             *view      = view_of(hwnd);
        std::vector<uint32_t> pixels    = paint(hwnd, lineno);
        COLORREF              colour    = view->GetColour(TXC_CHANGEDTEXT);
        uint32_t              pixel     = (GetRValue(colour) << 16) | (GetGValue(colour) << 8) | GetBValue(colour);
        int                   width     = view->LeftMarginWidth();
        int                   height    = view->m_nLineHeight;
        int                   first     = bottom ? height / 2 : 0;
        int                   last      = bottom ? height : height / 2;
        int                   widest    = 0;
        int                   narrowest = 9;
        int                   rows      = 0;

        for (int y = first; y < last; ++y)
        {
            int count = 0;

            for (int x = width - 17; x < width - 8; ++x)
            {
                count += pixels[(size_t)y * width + x] == pixel;
            }

            if (count)
            {
                widest    = max(widest, count);
                narrowest = min(narrowest, count);
                ++rows;
            }
        }

        return widest == 9 && narrowest == 1 && rows >= 3;
    }

    static bool outlined_marker(HWND hwnd, size_w lineno)
    {
        TextView             *view   = view_of(hwnd);
        std::vector<uint32_t> pixels = paint(hwnd, lineno);
        COLORREF              colour = view->GetColour(TXC_CHANGEDLINE);
        uint32_t              pixel  = (GetRValue(colour) << 16) | (GetGValue(colour) << 8) | GetBValue(colour);
        int                   width  = view->LeftMarginWidth();
        int                   middle = view->m_nLineHeight / 2;

        return pixels[(size_t)middle * width + width - 16] == pixel &&
               pixels[(size_t)middle * width + width - 9] == pixel &&
               pixels[(size_t)middle * width + width - 12] != pixel;
    }

    static int margin_width(HWND hwnd)
    {
        return view_of(hwnd)->LeftMarginWidth();
    }

    static bool continuous_background(HWND hwnd, size_w lineno, bool numbered)
    {
        std::vector<uint32_t> pixels   = paint(hwnd, lineno);
        int                   width    = margin_width(hwnd);
        int                   height   = (int)(pixels.size() / width);
        COLORREF              colour   = view_of(hwnd)->GetColour(TXC_LINENUMBER);
        uint32_t              expected = (GetRValue(colour) << 16) | (GetGValue(colour) << 8) | GetBValue(colour);

        for (int y = 0; y < height; ++y)
        {
            // Include the old separator as well as the whole indicator area.
            for (int x = numbered ? width - 21 : 0; x < width; ++x)
            {
                uint32_t reference = numbered ? expected : pixels[(size_t)y * width + x % 2];

                if (pixels[(size_t)y * width + x] != reference)
                {
                    return false;
                }
            }
        }

        return numbered || pixels[0] != pixels[1];
    }

    static bool marker_cap(HWND hwnd, size_w lineno, bool bottom)
    {
        TextView             *view   = view_of(hwnd);
        std::vector<uint32_t> pixels = paint(hwnd, lineno);
        COLORREF              colour = view->GetColour(TXC_CHANGEDLINE);
        uint32_t              pixel  = (GetRValue(colour) << 16) | (GetGValue(colour) << 8) | GetBValue(colour);
        int                   width  = view->LeftMarginWidth();
        int                   row    = bottom ? view->m_nLineHeight - 1 : 0;

        for (int x = width - 16; x < width - 8; ++x)
        {
            if (pixels[(size_t)row * width + x] != pixel)
            {
                return false;
            }
        }

        return true;
    }

    static bool marker_has_right_padding(HWND hwnd, size_w lineno)
    {
        TextView             *view   = view_of(hwnd);
        std::vector<uint32_t> pixels = paint(hwnd, lineno);
        int                   width  = view->LeftMarginWidth();

        for (int index : {TXC_CHANGEDLINE, TXC_CHANGEDTEXT})
        {
            COLORREF colour = view->GetColour(index);
            uint32_t pixel  = (GetRValue(colour) << 16) | (GetGValue(colour) << 8) | GetBValue(colour);

            for (int y = 0; y < view->m_nLineHeight; ++y)
            {
                for (int x = width - 8; x < width; ++x)
                {
                    if (pixels[(size_t)y * width + x] == pixel)
                    {
                        return false;
                    }
                }
            }
        }

        return true;
    }

    static void cache_line(HWND hwnd, size_w lineno)
    {
        TextView *view = view_of(hwnd);
        TextCoord line;

        CHECK(view->m_pTextDoc->coord_from_lineno(lineno, &line) == TDR_OK);
        CHECK(view->GetLineCache(&line) != 0);
    }

    static bool has_cache(HWND hwnd)
    {
        TextView *view = view_of(hwnd);

        for (int i = 0; i < LINE_CACHE_SIZE; ++i)
        {
            if (view->m_lineCache[i].usage)
            {
                return true;
            }
        }

        return false;
    }

    static std::vector<uint32_t> paint(HWND hwnd, size_w lineno)
    {
        TextView  *view   = view_of(hwnd);
        int        width  = view->LeftMarginWidth();
        int        height = view->m_nLineHeight;
        BITMAPINFO info   = {};
        void      *pixels = 0;

        info.bmiHeader.biSize     = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth    = width;
        info.bmiHeader.biHeight   = -height;
        info.bmiHeader.biPlanes   = 1;
        info.bmiHeader.biBitCount = 32;
        HDC     dc                = CreateCompatibleDC(0);
        HBITMAP bitmap            = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, 0, 0);
        CHECK(dc && bitmap && pixels);
        if (!dc || !bitmap || !pixels)
        {
            DeleteObject(bitmap);
            DeleteDC(dc);
            return {};
        }

        HGDIOBJ   previous = SelectObject(dc, bitmap);
        TextCoord line;
        bool      haveLine = lineno != UINT64_MAX && view->m_pTextDoc->coord_from_lineno(lineno, &line) == TDR_OK;
        CHECK(lineno == UINT64_MAX || haveLine);
        memset(pixels, 0, width * height * sizeof(uint32_t));
        TextViewWin32 *host = (TextViewWin32 *)GetWindowLongPtr(hwnd, 0);
        Win32Canvas    canvas(dc, host->MainFont(), host->Images());

        view->PaintMargin(canvas, haveLine ? &line : 0, 0, 0);
        GdiFlush();
        std::vector<uint32_t> result((uint32_t *)pixels, (uint32_t *)pixels + width * height);

        SelectObject(dc, previous);
        DeleteObject(bitmap);
        DeleteDC(dc);
        return result;
    }
};

namespace
{
// The last index notification a TextView sent its parent, and how many times
// it has said its text changed
TVNINDEXINFO g_index_notified;
int          g_changes_notified;

LRESULT CALLBACK HiddenParentProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if(msg == WM_NOTIFY && reinterpret_cast<NMHDR *>(lParam)->code == TVN_INDEX_CHANGE)
        g_index_notified = *reinterpret_cast<TVNINDEXINFO *>(lParam);

    if(msg == WM_NOTIFY && reinterpret_cast<NMHDR *>(lParam)->code == TVN_CHANGED)
    {
        g_changes_notified++;
        if (reinterpret_cast<NMHDR *>(lParam)->hwndFrom == g_hwndTextView)
            RecoveryChanged();
    }

    return DefWindowProc(hwnd, msg, wParam, lParam);
}

// A window to hold controls under test. It's never shown, so neither are they.
HWND create_hidden_parent()
{
    static ATOM registered = 0;

    if(registered == 0)
    {
        WNDCLASS wc = { 0 };

        wc.lpfnWndProc   = HiddenParentProc;
        wc.hInstance     = GetModuleHandle(0);
        wc.lpszClassName = TEXT("SequenceTestsParent");
        registered = RegisterClass(&wc);
    }

    return CreateWindowEx(0, TEXT("SequenceTestsParent"), TEXT(""), WS_POPUP, 0, 0, 640, 480, 0, 0, GetModuleHandle(0), 0);
}

HWND create_textview(HWND parent)
{
    static bool registered = InitTextView() != FALSE;
    HWND view = registered ? CreateTextView(parent) : 0;

    if(view)
        MoveWindow(view, 0, 0, 640, 480, FALSE);

    return view;
}

// A TextView and a standard EDIT control holding the same text, to compare
// their answers to the edit messages
struct EditPair
{
    HWND   parent;
    HWND   view;
    HWND   edit;
    TCHAR  path[MAX_PATH];
};

bool open_edit_pair(EditPair *pair, const wchar_t *text, TEXT_ENCODING encoding)
{
    std::string bytes = encode_text(text, encoding);

    pair->parent = create_hidden_parent();
    pair->view   = create_textview(pair->parent);
    pair->edit   = CreateWindowEx(0, TEXT("EDIT"), TEXT(""), WS_CHILD | WS_HSCROLL | WS_VSCROLL | ES_MULTILINE | ES_AUTOHSCROLL | ES_AUTOVSCROLL,
                                  0, 0, 640, 480, pair->parent, 0, GetModuleHandle(0), 0);

    if(pair->view == 0 || pair->edit == 0 || !write_temp_file(bytes.data(), bytes.size(), pair->path))
        return false;

    SetWindowTextW(pair->edit, text);
    return TextView_OpenFile(pair->view, pair->path) != 0;
}

void close_edit_pair(EditPair *pair)
{
    DestroyWindow(pair->parent);
    DeleteFile(pair->path);
}

// One message sent to both controls, and their answers compared
void expect_same_answer(const EditPair &pair, UINT msg, WPARAM wParam, const char *name)
{
    LRESULT view = SendMessage(pair.view, msg, wParam, 0);
    LRESULT edit = SendMessage(pair.edit, msg, wParam, 0);

    if(view != edit)
    {
        printf("%s(%d): TextView %lld, EDIT %lld\n", name, static_cast<int>(wParam), static_cast<long long>(view), static_cast<long long>(edit));
        g_failures++;
    }
}

// The text one message copies into a buffer of size characters, from both
// controls: their counts and what they copy
void expect_same_text(const EditPair &pair, UINT msg, WPARAM wParam, size_t size, const char *name)
{
    std::vector<wchar_t> view(size + 2, L'#');
    std::vector<wchar_t> edit(size + 2, L'#');
    LRESULT view_len;
    LRESULT edit_len;

    // EM_GETLINE takes the buffer's size in its first WORD
    if(msg == EM_GETLINE)
    {
        view[0] = static_cast<wchar_t>(size);
        edit[0] = static_cast<wchar_t>(size);
    }

    view_len = SendMessage(pair.view, msg, wParam, (LPARAM)&view[0]);
    edit_len = SendMessage(pair.edit, msg, wParam, (LPARAM)&edit[0]);

    // the EDIT control can stop between the halves of a surrogate pair, where
    // a TextView stops before the pair
    if(edit_len > 0 && edit[edit_len - 1] >= 0xd800 && edit[edit_len - 1] <= 0xdbff)
        edit_len--;

    if(view_len != edit_len || wmemcmp(&view[0], &edit[0], static_cast<size_t>(edit_len)) != 0)
    {
        printf("%s(%d, size %d): TextView %lld, EDIT %lld\n", name, static_cast<int>(wParam), static_cast<int>(size),
               static_cast<long long>(view_len), static_cast<long long>(edit_len));
        g_failures++;
    }

    // WM_GETTEXT ends what it copies with a null
    if(msg == WM_GETTEXT && size > 0)
        CHECK(view[static_cast<size_t>(view_len)] == 0);
}

// The selection set on both, and read back from both
void expect_same_selection(const EditPair &pair, int start, int end)
{
    DWORD view_start = 0, view_end = 0;
    DWORD edit_start = 0, edit_end = 0;

    SendMessage(pair.view, EM_SETSEL, start, end);
    SendMessage(pair.edit, EM_SETSEL, start, end);

    CHECK(SendMessage(pair.view, EM_GETSEL, (WPARAM)&view_start, (LPARAM)&view_end) ==
          SendMessage(pair.edit, EM_GETSEL, (WPARAM)&edit_start, (LPARAM)&edit_end));
    CHECK(view_start == edit_start && view_end == edit_end);

    // and the messages that look at the caret or the selection
    expect_same_answer(pair, EM_LINEFROMCHAR, (WPARAM)-1, "EM_LINEFROMCHAR");
    expect_same_answer(pair, EM_LINEINDEX, (WPARAM)-1, "EM_LINEINDEX");
    expect_same_answer(pair, EM_LINELENGTH, (WPARAM)-1, "EM_LINELENGTH");
}

void textview_edit_messages_match_an_edit_control()
{
    // lines with characters of one, two and three UTF-8 bytes, a surrogate
    // pair (at 23 and 24), and an empty line
    const wchar_t text[] = L"Hello\r\ncaf\x00e9 \x20ac\r\n\r\nemoji \xd83d\xde00 end\r\nlast";
    const wchar_t *texts[] = { text, L"one\r\ntwo\r\n", L"" };
    const TEXT_ENCODING encodings[] = { NCP_UTF8, NCP_UTF16, NCP_UTF32 };
    const int selections[][2] =
    {
        { 0, 0 }, { 2, 5 }, { 5, 2 }, { 0, -1 }, { 3, 3 }, { 7, 22 }, { 22, 7 }, { -1, 4 },
        { 12, 23 }, { 25, 17 }, { 31, 100 }, { 100, 31 },
    };

    for(size_t t = 0; t < sizeof(texts) / sizeof(texts[0]); t++)
    {
        for(size_t e = 0; e < sizeof(encodings) / sizeof(encodings[0]); e++)
        {
            EditPair pair;
            size_t length = wcslen(texts[t]);
            LRESULT lines;

            CHECK(open_edit_pair(&pair, texts[t], encodings[e]));

            expect_same_answer(pair, WM_GETTEXTLENGTH, 0, "WM_GETTEXTLENGTH");
            expect_same_answer(pair, EM_GETLINECOUNT, 0, "EM_GETLINECOUNT");
            expect_same_answer(pair, EM_GETFIRSTVISIBLELINE, 0, "EM_GETFIRSTVISIBLELINE");

            // every character, and past the end: the screen positions only
            // where there's one, as fonts differ
            for(size_t i = 0; i <= length + 2; i++)
            {
                expect_same_answer(pair, EM_LINEFROMCHAR, i, "EM_LINEFROMCHAR");
                expect_same_answer(pair, EM_LINELENGTH, i, "EM_LINELENGTH");

                CHECK((SendMessage(pair.view, EM_POSFROMCHAR, i, 0) == -1) == (SendMessage(pair.edit, EM_POSFROMCHAR, i, 0) == -1));
            }

            // every line, and past the last
            lines = SendMessage(pair.edit, EM_GETLINECOUNT, 0, 0);

            for(LRESULT line = 0; line <= lines + 1; line++)
                expect_same_answer(pair, EM_LINEINDEX, (WPARAM)line, "EM_LINEINDEX");

            // the text, and every line, at every buffer size
            for(size_t size = 0; size <= length + 2; size++)
            {
                expect_same_text(pair, WM_GETTEXT, size, size, "WM_GETTEXT");

                for(LRESULT line = 0; line <= lines; line++)
                    expect_same_text(pair, EM_GETLINE, (WPARAM)line, size, "EM_GETLINE");
            }

            for(size_t s = 0; s < sizeof(selections) / sizeof(selections[0]); s++)
                expect_same_selection(pair, selections[s][0], selections[s][1]);

            close_edit_pair(&pair);
        }
    }
}

void textview_edit_selection_covers_whole_characters()
{
    // U+1F600 is the units at 7 and 8
    const TEXT_ENCODING encodings[] = { NCP_UTF8, NCP_UTF16, NCP_UTF32 };

    for(size_t e = 0; e < sizeof(encodings) / sizeof(encodings[0]); e++)
    {
        EditPair pair;
        DWORD start = 0, end = 0;

        CHECK(open_edit_pair(&pair, L"abc\r\nde\xd83d\xde00 f", encodings[e]));

        // the caret moves back to the start of the character
        SendMessage(pair.view, EM_SETSEL, 8, 8);
        SendMessage(pair.view, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
        CHECK(start == 7 && end == 7);

        // and a selection's far end forward past it, whichever way round
        SendMessage(pair.view, EM_SETSEL, 5, 8);
        SendMessage(pair.view, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
        CHECK(start == 5 && end == 9);

        SendMessage(pair.view, EM_SETSEL, 8, 5);
        SendMessage(pair.view, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
        CHECK(start == 5 && end == 9);

        CHECK(SendMessage(pair.view, EM_LINEFROMCHAR, 8, 0) == 1);

        close_edit_pair(&pair);
    }
}

// All of a control's text
std::wstring window_text(HWND hwnd)
{
    std::vector<wchar_t> buf(static_cast<size_t>(SendMessage(hwnd, WM_GETTEXTLENGTH, 0, 0)) + 1);

    SendMessage(hwnd, WM_GETTEXT, buf.size(), (LPARAM)&buf[0]);
    return std::wstring(&buf[0]);
}

void textview_edit_positions_round_trip()
{
    // 100 lines of 20 UTF-16 units: one, two, three and four-byte UTF-8
    // characters, with U+1F600's second half at 13 and the LF at 19
    const wchar_t line_text[] = L"line caf\x00e9 \x20ac \xd83d\xde00 end\r\n";
    const size_t  line_units = 20;
    std::wstring  text;
    EditPair      pair;
    RECT          client;

    for(int i = 0; i < 100; i++)
        text += line_text;

    CHECK(open_edit_pair(&pair, text.c_str(), NCP_UTF8));
    GetClientRect(pair.view, &client);

    // first at the top, then scrolled down ten lines, so the first lines are above the window
    for(int scroll = 0; scroll <= 10; scroll += 10)
    {
        size_t top;
        int    height;
        int    prev_x = 0;

        SendMessage(pair.view, EM_LINESCROLL, 0, scroll);
        top = static_cast<size_t>(SendMessage(pair.view, EM_GETFIRSTVISIBLELINE, 0, 0));
        CHECK(top == static_cast<size_t>(scroll));

        height = (short)HIWORD(SendMessage(pair.view, EM_POSFROMCHAR, (top + 1) * line_units, 0)) -
                 (short)HIWORD(SendMessage(pair.view, EM_POSFROMCHAR, top * line_units, 0));
        CHECK(height > 0);

        for(size_t i = 0; i < text.size(); i++)
        {
            size_t  line = i / line_units;
            size_t  column = i % line_units;
            LRESULT pos;
            int     x, y;

            // a character's second half, or the LF of a CRLF, starts nowhere of its own
            if(column == 13 || column == 19)
                continue;

            pos = SendMessage(pair.view, EM_POSFROMCHAR, i, 0);
            x = (short)LOWORD(pos);
            y = (short)HIWORD(pos);

            CHECK(y == ((int)line - (int)top) * height);
            CHECK(column == 0 || x > prev_x);
            prev_x = x;

            // where it's in the window, the point gives the character back, and its line
            if(y >= 0 && y + height <= client.bottom)
            {
                LRESULT at = SendMessage(pair.view, EM_CHARFROMPOS, 0, MAKELPARAM(x, y));

                CHECK(LOWORD(at) == i && HIWORD(at) == line);
            }
        }
    }

    // no character at or past the end
    CHECK(SendMessage(pair.view, EM_POSFROMCHAR, text.size(), 0) == -1);
    CHECK(SendMessage(pair.view, EM_POSFROMCHAR, text.size() + 1, 0) == -1);

    close_edit_pair(&pair);
}

void textview_edit_replacesel_matches_an_edit_control()
{
    const wchar_t text[] = L"Hello\r\ncaf\x00e9 \x20ac\r\n\r\nemoji \xd83d\xde00 end\r\nlast";
    const TEXT_ENCODING encodings[] = { NCP_UTF8, NCP_UTF16, NCP_UTF32 };
    const UINT modes[] = { MODE_INSERT, MODE_OVERWRITE, MODE_READONLY };

    // insert at the start, replace both ways round, insert at a caret,
    // delete, break a line, add after the caret alone, and replace everything
    struct { int start; int end; const wchar_t *with; } edits[] =
    {
        { 0, 0, L">" }, { 3, 6, L"XY\x00e9" }, { 12, 4, L"\xd83d\xde00" }, { 9, 9, L"z" },
        { 2, 8, L"" }, { 5, 5, L"A\r\nB" }, { -1, 0, L"!" }, { 0, -1, L"all\r\nnew" },
    };

    for(size_t e = 0; e < sizeof(encodings) / sizeof(encodings[0]); e++)
    {
        for(size_t m = 0; m < sizeof(modes) / sizeof(modes[0]); m++)
        {
            EditPair pair;

            CHECK(open_edit_pair(&pair, text, encodings[e]));

            // a program replaces the text whatever the user could type
            TextView_SetEditMode(pair.view, modes[m]);
            SendMessage(pair.edit, EM_SETREADONLY, modes[m] == MODE_READONLY, 0);

            for(size_t i = 0; i < sizeof(edits) / sizeof(edits[0]); i++)
            {
                DWORD view_start = 0, view_end = 0;
                DWORD edit_start = 0, edit_end = 0;

                SendMessage(pair.view, EM_SETSEL, edits[i].start, edits[i].end);
                SendMessage(pair.edit, EM_SETSEL, edits[i].start, edits[i].end);
                SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)edits[i].with);
                SendMessage(pair.edit, EM_REPLACESEL, TRUE, (LPARAM)edits[i].with);

                // the same text, and the caret after what went in
                CHECK(window_text(pair.view) == window_text(pair.edit));

                SendMessage(pair.view, EM_GETSEL, (WPARAM)&view_start, (LPARAM)&view_end);
                SendMessage(pair.edit, EM_GETSEL, (WPARAM)&edit_start, (LPARAM)&edit_end);
                CHECK(view_start == edit_start && view_end == edit_end);
            }

            // undo takes back the last replacement
            if(modes[m] != MODE_READONLY)
            {
                SendMessage(pair.view, EM_UNDO, 0, 0);
                SendMessage(pair.edit, EM_UNDO, 0, 0);
                CHECK(window_text(pair.view) == window_text(pair.edit));
            }

            close_edit_pair(&pair);
        }
    }

    // typed text then a replacement: undo takes back just the replacement
    {
        EditPair pair;

        CHECK(open_edit_pair(&pair, L"abc", NCP_UTF8));

        for(HWND hwnd : { pair.view, pair.edit })
        {
            SendMessage(hwnd, EM_SETSEL, 3, 3);
            SendMessage(hwnd, WM_CHAR, 'd', 0);
            SendMessage(hwnd, WM_CHAR, 'e', 0);
            SendMessage(hwnd, EM_REPLACESEL, TRUE, (LPARAM)L"X");
            SendMessage(hwnd, EM_UNDO, 0, 0);
        }

        CHECK(window_text(pair.view) == L"abcde");
        CHECK(window_text(pair.edit) == L"abcde");

        close_edit_pair(&pair);
    }
}

void textview_edit_scrolling_matches_an_edit_control()
{
    // 100 lines of six UTF-16 units
    const int    steps[] = { 5, -2, -1000, 30 };
    std::wstring text;
    EditPair     pair;

    for(int i = 0; i < 100; i++)
        text += L"line\r\n";

    CHECK(open_edit_pair(&pair, text.c_str(), NCP_UTF8));

    // the same lines scrolled through, up and down, and stopped at the top
    for(size_t s = 0; s < sizeof(steps) / sizeof(steps[0]); s++)
    {
        SendMessage(pair.view, EM_LINESCROLL, 0, steps[s]);
        SendMessage(pair.edit, EM_LINESCROLL, 0, steps[s]);
        expect_same_answer(pair, EM_GETFIRSTVISIBLELINE, 0, "EM_GETFIRSTVISIBLELINE");
    }

    // a caret on line 80, scrolled away from, comes back into view. A hidden
    // EDIT control doesn't scroll to its caret, so only the TextView shows it.
    {
        LRESULT first;

        SendMessage(pair.view, EM_SETSEL, 80 * 6, 80 * 6);
        SendMessage(pair.view, EM_LINESCROLL, 0, -1000);
        CHECK(SendMessage(pair.view, EM_GETFIRSTVISIBLELINE, 0, 0) == 0);

        SendMessage(pair.view, EM_SCROLLCARET, 0, 0);
        first = SendMessage(pair.view, EM_GETFIRSTVISIBLELINE, 0, 0);
        CHECK(first > 0 && first <= 80);
    }

    close_edit_pair(&pair);
}

void textview_edit_messages_index_as_they_need()
{
    // whole 12-byte patterns, so the text ends with a line break, and its
    // last line is empty
    std::string text = utf8_text((static_cast<size_t>(TextDocumentLineIndexProbe::open_index_length()) + 2 * 1024 * 1024) / 12 * 12);
    size_w chars = utf8_chars(text, text.size());
    size_w last_line_chars = utf8_chars(text, text.rfind('\n', text.size() - 2) + 1);
    size_t lines = std::count(text.begin(), text.end(), '\n') + 1;
    HWND parent = create_hidden_parent();
    HWND view = create_textview(parent);
    TVNINDEXINFO info = { 0 };
    TCHAR path[MAX_PATH];

    CHECK(write_temp_file(text.data(), text.size(), path));
    CHECK(view != 0 && TextView_OpenFile(view, path));

    // opening indexes only the start
    CHECK(TextView_GetIndexInfo(view, &info) && info.nPercent < 100);
    g_index_notified.nPercent = 0;

    // reading from the start needs no more of it: 1000 characters are 142
    // patterns of 7 UTF-16 units, and 6 more
    {
        std::wstring expected(1000, 0);
        std::vector<wchar_t> head(1001);
        UINT percent = info.nPercent;

        MultiByteToWideChar(CP_UTF8, 0, text.data(), 143 * 12, &expected[0], 1000);
        CHECK(SendMessage(view, WM_GETTEXT, head.size(), (LPARAM)&head[0]) == 1000);
        CHECK(std::wstring(&head[0]) == expected);
        CHECK(TextView_GetIndexInfo(view, &info) && info.nPercent == percent);
    }

    // a message about the last line with text on it indexes as far as it
    // needs, answers exactly, and says how far indexing has got, as the timer would
    CHECK(SendMessage(view, EM_LINEFROMCHAR, (WPARAM)(last_line_chars + 1), 0) == static_cast<LRESULT>(lines - 2));
    CHECK(TextView_GetIndexInfo(view, &info) && info.nPercent == 100);
    CHECK(g_index_notified.nPercent == 100);

    CHECK(SendMessage(view, EM_LINEINDEX, lines - 2, 0) == static_cast<LRESULT>(last_line_chars));
    CHECK(SendMessage(view, EM_LINEFROMCHAR, (WPARAM)chars, 0) == static_cast<LRESULT>(lines - 1));

    // its text, the pattern without the line break: a, e-acute, the euro sign and U+1F600
    {
        wchar_t line[16] = { 16 };

        CHECK(SendMessage(view, EM_GETLINE, lines - 2, (LPARAM)line) == 5);
        CHECK(wmemcmp(line, L"a\x00e9\x20ac\xd83d\xde00", 5) == 0);
    }
    CHECK(SendMessage(view, EM_GETLINECOUNT, 0, 0) == static_cast<LRESULT>(lines));
    CHECK(SendMessage(view, WM_GETTEXTLENGTH, 0, 0) == static_cast<LRESULT>(chars));

    DestroyWindow(parent);
    DeleteFile(path);
}

void textview_goto_line_reports_indexing()
{
    std::string text = utf8_text(static_cast<size_t>(TextDocumentLineIndexProbe::open_index_length()) + 2 * 1024 * 1024);
    size_t indexed_lines = static_cast<size_t>(TextDocumentLineIndexProbe::open_index_length()) / 12;
    HWND parent = create_hidden_parent();
    HWND view = create_textview(parent);
    TVNINDEXINFO before = { 0 };
    TVNINDEXINFO after = { 0 };
    TCHAR path[MAX_PATH];

    CHECK(write_temp_file(text.data(), text.size(), path));
    CHECK(view != 0 && TextView_OpenFile(view, path));
    CHECK(TextView_GetIndexInfo(view, &before) && before.nPercent < 100);
    g_index_notified.nPercent = 0;

    // a line a little past the indexed part is indexed there and then, and the
    // parent hears how far indexing has got
    CHECK(TextView_GotoLine(view, indexed_lines + 1000) == TDR_OK);
    CHECK(TextView_GetIndexInfo(view, &after) && after.nPercent > before.nPercent);
    CHECK(g_index_notified.nPercent == after.nPercent);

    DestroyWindow(parent);
    DeleteFile(path);
}

void textview_converts_line_breaks()
{
    // CRLF from its first line, with an LF and a CR mixed in
    const wchar_t mixed[] = L"one\r\ntwo\nthree\rfour\r\nfive";
    EditPair pair;
    DWORD    start = 0, end = 0;
    int      changes;

    CHECK(open_edit_pair(&pair, mixed, NCP_UTF8));
    CHECK(TextView_GetLineFormat(pair.view) == TXL_CRLF);

    // normalize the whole file with the caret on the line "four", at its 'u'
    SendMessage(pair.view, EM_SETSEL, 17, 17);
    changes = g_changes_notified;

    CHECK(TextView_ConvertLineBreaks(pair.view, TXL_CRLF));
    CHECK(window_text(pair.view) == L"one\r\ntwo\r\nthree\r\nfour\r\nfive");
    CHECK(g_changes_notified > changes);

    // the caret stays on its line and column, which are now two characters on
    CHECK(SendMessage(pair.view, EM_LINEFROMCHAR, (WPARAM)-1, 0) == 3);
    SendMessage(pair.view, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
    CHECK(start == 19 && end == 19);

    // one undo brings the mix back
    SendMessage(pair.view, EM_UNDO, 0, 0);
    CHECK(window_text(pair.view) == mixed);

    // the whole file converted to UNIX takes that line format
    SendMessage(pair.view, EM_SETSEL, 0, 0);
    CHECK(TextView_ConvertLineBreaks(pair.view, TXL_LF));
    CHECK(window_text(pair.view) == L"one\ntwo\nthree\nfour\nfive");
    CHECK(TextView_GetLineFormat(pair.view) == TXL_LF);

    // a selection, made right to left, converts only its own line breaks, stays
    // selected as it grows, and leaves the format alone: "two\nthree\n" here
    SendMessage(pair.view, EM_SETSEL, 14, 4);
    CHECK(TextView_ConvertLineBreaks(pair.view, TXL_CRLF));
    CHECK(window_text(pair.view) == L"one\ntwo\r\nthree\r\nfour\nfive");
    CHECK(TextView_GetLineFormat(pair.view) == TXL_LF);
    SendMessage(pair.view, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
    CHECK(start == 4 && end == 16);

    // a read-only view converts nothing
    TextView_SetEditMode(pair.view, MODE_READONLY);
    CHECK(!TextView_ConvertLineBreaks(pair.view, TXL_CR));
    CHECK(window_text(pair.view) == L"one\ntwo\r\nthree\r\nfour\nfive");

    // and a program's replacement says the text changed, as typing does
    changes = g_changes_notified;
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"x");
    CHECK(g_changes_notified > changes);

    close_edit_pair(&pair);
}

void textview_filters_lines_and_goes_back_to_them()
{
    HWND         parent = create_hidden_parent();
    HWND         view   = create_textview(parent);
    TCHAR        path[MAX_PATH];
    TCHAR        error[] = TEXT("error");
    TEXTVIEWFIND find    = {0};
    const char   more[]  = "\r\nerror three\r\n";
    HANDLE       writer;
    DWORD        written = 0;

    TextView_SetStyleBool(view, TXS_LINENUMBERS, TRUE);

    // a log being followed, filtered for its errors
    CHECK(write_textdocument_file("start\r\nerror one\r\nfine\r\nerror two\r\nlast", DOC_ASCII, path));
    CHECK(TextView_TailFile(view, path));

    find.text   = error;
    find.length = 5;
    TextView_SetFilterContext(view, 0);
    TextView_ShowMatches(view, &find, TRUE);
    CHECK(window_text(view) == L"error one\r\nerror two\r\n");

    // what's appended, and matches, is added
    writer = CreateFile(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0,
                        OPEN_EXISTING, 0, 0);
    CHECK(writer != INVALID_HANDLE_VALUE);
    CHECK(WriteFile(writer, more, (DWORD)strlen(more), &written, 0));
    CloseHandle(writer);

    CHECK(TextView_UpdateTail(view));
    CHECK(window_text(view) == L"error one\r\nerror two\r\nerror three\r\n");

    HWND reference = create_textview(parent);
    CHECK(TextView_OpenFile(reference, path));
    TextView_SetStyleBool(reference, TXS_LINENUMBERS, TRUE);
    CHECK(TextViewMarginProbe::paint(view, 0) == TextViewMarginProbe::paint(reference, 1));
    CHECK(TextViewMarginProbe::paint(view, 1) == TextViewMarginProbe::paint(reference, 3));
    CHECK(TextViewMarginProbe::paint(view, 2) == TextViewMarginProbe::paint(reference, 5));

    // back to the whole file, on the line picked
    SendMessage(view, EM_SETSEL, 11, 11);
    TextView_ShowMatches(view, &find, FALSE);
    CHECK(window_text(view) == L"start\r\nerror one\r\nfine\r\nerror two\r\nlast\r\nerror three\r\n");
    CHECK(SendMessage(view, EM_LINEFROMCHAR, (WPARAM)-1, 0) == 3);

    DestroyWindow(parent);
    DeleteFile(path);
}

void textview_filtered_gutter_uses_original_numbers()
{
    for (TEXT_ENCODING encoding : {NCP_UTF8, NCP_UTF16BE})
    {
        std::wstring text;

        for (unsigned i = 0; i < 200; ++i)
            text += i == 97 || i == 199 ? L"needle \x03bb\r\n" : L"skip\r\n";

        EditPair pair = {};
        CHECK(open_edit_pair(&pair, text.c_str(), encoding));
        HWND reference = create_textview(pair.parent);
        CHECK(TextView_OpenFile(reference, pair.path));
        TextView_SetStyleBool(pair.view, TXS_LINENUMBERS, TRUE);
        TextView_SetStyleBool(reference, TXS_LINENUMBERS, TRUE);

        // Numbers follow the current document, including an unsaved extra line.
        SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"extra\r\n");
        SendMessage(reference, EM_REPLACESEL, TRUE, (LPARAM)L"extra\r\n");
        TCHAR        needle[] = TEXT("needle"), absent[] = TEXT("absent");
        TEXTVIEWFIND find = {};
        find.text         = needle;
        find.length       = 6;
        TextView_SetFilterContext(pair.view, 0);
        TextView_ShowMatches(pair.view, &find, TRUE);
        CHECK(window_text(pair.view) == L"needle \x03bb\r\nneedle \x03bb\r\n");
        CHECK(TextViewMarginProbe::paint(pair.view, 0) == TextViewMarginProbe::paint(reference, 98));
        CHECK(TextViewMarginProbe::paint(pair.view, 1) == TextViewMarginProbe::paint(reference, 200));
        CHECK(TextViewMarginProbe::paint(pair.view, 2) == TextViewMarginProbe::paint(pair.view, UINT64_MAX));

        TextView_ShowMatches(pair.view, &find, FALSE);
        CHECK(TextViewMarginProbe::paint(pair.view, 98) == TextViewMarginProbe::paint(reference, 98));
        CHECK(window_text(pair.view) == L"extra\r\n" + text);

        find.text = absent;
        TextView_ShowMatches(pair.view, &find, TRUE);
        CHECK(window_text(pair.view).empty());
        CHECK(TextViewMarginProbe::paint(pair.view, 0) == TextViewMarginProbe::paint(pair.view, UINT64_MAX));
        close_edit_pair(&pair);
    }
}

void textview_filtered_gutter_waits_for_source_index()
{
    size_t      bytes = (size_t)TextDocumentLineIndexProbe::open_index_length() + 2 * 1024 * 1024;
    std::string text(bytes, 'x');

    for (size_t at = 127; at < text.size(); at += 128)
        text[at] = '\n';
    text += "needle\n";

    HWND         parent = create_hidden_parent();
    HWND         view   = create_textview(parent);
    TCHAR        path[MAX_PATH], needle[] = TEXT("needle");
    TEXTVIEWFIND find   = {};
    TVNINDEXINFO before = {}, after = {};
    CHECK(write_temp_file(text.data(), text.size(), path));
    CHECK(TextView_OpenFile(view, path));
    TextView_SetStyleBool(view, TXS_LINENUMBERS, TRUE);
    find.text   = needle;
    find.length = 6;
    TextView_SetFilterContext(view, 0);
    TextView_ShowMatches(view, &find, TRUE);
    for (unsigned tick = 0; tick < 1000 && window_text(view).empty(); ++tick)
        SendMessage(view, WM_TIMER, FILTER_TIMER, 0);
    CHECK(window_text(view) == L"needle\n");
    CHECK(TextView_GetIndexInfo(view, &before) && before.nPercent < 100 && before.fIndexing);

    // A pending source number is blank; drawing it does not scan the source.
    CHECK(TextViewMarginProbe::paint(view, 0) == TextViewMarginProbe::paint(view, UINT64_MAX));
    CHECK(TextView_GetIndexInfo(view, &after) && after.nPercent == before.nPercent);

    // Filtering must still respect the existing stop-indexing command.
    CHECK(TextView_IndexFile(view, FALSE));
    SendMessage(view, WM_TIMER, FILTER_TIMER, 0);
    CHECK(TextView_GetIndexInfo(view, &after) && !after.fIndexing);
    CHECK(TextView_IndexFile(view, TRUE));

    for (unsigned tick = 0; tick < 1000 && after.nPercent < 100; ++tick)
    {
        SendMessage(view, WM_TIMER, INDEX_TIMER, 0);
        CHECK(TextView_GetIndexInfo(view, &after));
    }
    CHECK(after.nPercent == 100 && !after.fIndexing);

    // Compare the real pixels with the same line in an unfiltered control.
    HWND reference = create_textview(parent);
    CHECK(TextView_OpenFile(reference, path));
    TextView_SetStyleBool(reference, TXS_LINENUMBERS, TRUE);
    SendMessage(reference, EM_GETLINECOUNT, 0, 0);
    CHECK(TextViewMarginProbe::paint(view, 0) == TextViewMarginProbe::paint(reference, bytes / 128));
    DestroyWindow(parent);
    DeleteFile(path);
}

void textview_filter_context_merges_ranges_and_applies_settings()
{
    const wchar_t *text = L"zero\none\nneedle needle\nthree\nfour\nfive\nsix\nneedle\neight\nnine\n";
    EditPair       pair = {};
    CHECK(open_edit_pair(&pair, text, NCP_UTF8));
    TCHAR        needle[] = TEXT("needle");
    TEXTVIEWFIND find     = {};
    find.text             = needle;
    find.length           = 6;

    // Default two-line ranges touch, so every source line appears just once.
    TextView_ShowMatches(pair.view, &find, TRUE);
    CHECK(window_text(pair.view) == text);
    CHECK(!TextView_GetModify(pair.view));
    CHECK(TextView_SetFilterContext(pair.view, 0) == 2);
    CHECK(window_text(pair.view) == L"needle needle\nneedle\n");
    CHECK(TextView_SetFilterContext(pair.view, 1) == 0);
    CHECK(window_text(pair.view) == L"one\nneedle needle\nthree\nsix\nneedle\neight\n");

    // A context row retains its source position when filtering is switched off.
    SendMessage(pair.view, EM_SETSEL, 0, 0);
    TextView_ShowMatches(pair.view, &find, FALSE);
    CHECK(window_text(pair.view) == text);
    CHECK(SendMessage(pair.view, EM_LINEFROMCHAR, (WPARAM)-1, 0) == 1);
    CHECK(TextView_SetFilterContext(pair.view, 1000) == 1);
    CHECK(TextView_SetFilterContext(pair.view, 100) == TV_MAX_FILTER_CONTEXT);
    TextView_ShowMatches(pair.view, &find, TRUE);
    CHECK(window_text(pair.view) == text);
    close_edit_pair(&pair);
}

void textview_filter_context_preserves_encodings_and_source_numbers()
{
    for (TEXT_ENCODING encoding : {NCP_UTF8, NCP_UTF16, NCP_UTF16BE, NCP_UTF32, NCP_UTF32BE})
    {
        EditPair pair = {};
        CHECK(open_edit_pair(&pair, L"zero\r\none\rtwo\nneedle \x03bb\r\nfour\nfive\rsix", encoding));
        HWND reference = create_textview(pair.parent);
        CHECK(TextView_OpenFile(reference, pair.path));
        TextView_SetStyleBool(pair.view, TXS_LINENUMBERS, TRUE);
        TextView_SetStyleBool(reference, TXS_LINENUMBERS, TRUE);
        TCHAR        needle[] = TEXT("needle");
        TEXTVIEWFIND find     = {};
        find.text             = needle;
        find.length           = 6;
        TextView_ShowMatches(pair.view, &find, TRUE);
        CHECK(window_text(pair.view) == L"one\rtwo\nneedle \x03bb\r\nfour\nfive\r");
        CHECK(TextViewMarginProbe::paint(pair.view, 0) == TextViewMarginProbe::paint(reference, 1));
        CHECK(TextViewMarginProbe::paint(pair.view, 2) == TextViewMarginProbe::paint(reference, 3));
        CHECK(TextViewMarginProbe::paint(pair.view, 4) == TextViewMarginProbe::paint(reference, 5));
        CHECK(TextViewMarginProbe::paint(pair.view, 5) == TextViewMarginProbe::paint(pair.view, UINT64_MAX));
        close_edit_pair(&pair);
    }
}

void textview_filter_context_clips_at_document_ends()
{
    EditPair pair = {};
    CHECK(open_edit_pair(&pair, L"needle first\none\ntwo\nskip\na\nb\nneedle last", NCP_UTF8));
    TCHAR        needle[] = TEXT("needle"), absent[] = TEXT("absent");
    TEXTVIEWFIND find = {};
    find.text         = needle;
    find.length       = 6;
    TextView_ShowMatches(pair.view, &find, TRUE);
    CHECK(window_text(pair.view) == L"needle first\none\ntwo\na\nb\nneedle last\n");
    find.text = absent;
    TextView_ShowMatches(pair.view, &find, TRUE);
    CHECK(window_text(pair.view).empty());
    close_edit_pair(&pair);
}

void textview_filter_context_merges_across_scan_chunks()
{
    const size_t chunk = 0x100000, width = 128;
    std::string  text(2 * chunk, 'x');

    for (size_t at = width - 1; at < text.size(); at += width)
        text[at] = '\n';
    text.replace(chunk - width, 6, "needle");
    text.replace(chunk + 2 * width, 6, "needle");
    std::string  included = text.substr(chunk - 3 * width, 8 * width);
    std::wstring expected(included.begin(), included.end());
    TCHAR        path[MAX_PATH], needle[] = TEXT("needle");
    HWND         parent = create_hidden_parent(), view = create_textview(parent);
    CHECK(write_temp_file(text.data(), text.size(), path));
    CHECK(TextView_OpenFile(view, path));
    TEXTVIEWFIND find = {};
    find.text         = needle;
    find.length       = 6;
    TextView_ShowMatches(view, &find, TRUE);
    for (unsigned tick = 0; tick < 1000 && window_text(view) != expected; ++tick)
        SendMessage(view, WM_TIMER, FILTER_TIMER, 0);
    CHECK(window_text(view) == expected);
    DestroyWindow(parent);
    DeleteFile(path);
}

void textview_filter_context_follows_new_surrounding_lines()
{
    TCHAR path[MAX_PATH], needle[] = TEXT("needle");
    HWND  parent = create_hidden_parent(), view = create_textview(parent);
    CHECK(write_textdocument_file("head\nneedle\n", DOC_UTF8_BOM, path));
    CHECK(TextView_TailFile(view, path));
    TEXTVIEWFIND find = {};
    find.text         = needle;
    find.length       = 6;
    TextView_ShowMatches(view, &find, TRUE);
    CHECK(window_text(view) == L"head\nneedle\n");

    const char    *appends[]  = {"after one\n", "after two\noutside\n", "before\nneedle again\npost\n"};
    const wchar_t *expected[] = {L"head\nneedle\nafter one\n", L"head\nneedle\nafter one\nafter two\n",
                                 L"head\nneedle\nafter one\nafter two\noutside\nbefore\nneedle again\npost\n"};
    for (unsigned i = 0; i < ARRAYSIZE(appends); ++i)
    {
        HANDLE writer  = CreateFile(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0,
                                    OPEN_EXISTING, 0, 0);
        DWORD  written = 0;
        CHECK(writer != INVALID_HANDLE_VALUE);
        CHECK(WriteFile(writer, appends[i], (DWORD)strlen(appends[i]), &written, 0));
        CloseHandle(writer);
        CHECK(TextView_UpdateTail(view));
        CHECK(window_text(view) == expected[i]);
    }
    DestroyWindow(parent);
    DeleteFile(path);
}

void textview_tab_width_changes_layout_without_changing_text()
{
    EditPair pair = {};
    CHECK(open_edit_pair(&pair, L"a\tX", NCP_UTF8));
    int four = LOWORD(SendMessage(pair.view, EM_POSFROMCHAR, 2, 0));
    CHECK(TextView_SetTabWidth(pair.view, 8) == 4);
    int eight = LOWORD(SendMessage(pair.view, EM_POSFROMCHAR, 2, 0));
    CHECK(eight > four);
    CHECK(TextView_SetTabWidth(pair.view, 2) == 8);
    CHECK(LOWORD(SendMessage(pair.view, EM_POSFROMCHAR, 2, 0)) < four);
    CHECK(TextView_SetTabWidth(pair.view, 0) == 2);
    CHECK(TextView_SetTabWidth(pair.view, UINT_MAX) == 1);
    CHECK(TextView_SetTabWidth(pair.view, 4) == TV_MAX_TAB_WIDTH);
    CHECK(window_text(pair.view) == L"a\tX");
    CHECK(!TextView_GetModify(pair.view));
    close_edit_pair(&pair);
}

void textview_tab_inserts_spaces_to_the_next_stop()
{
    for (TEXT_ENCODING encoding : {NCP_UTF8, NCP_UTF16BE, NCP_UTF32})
    {
        struct TabCase
        {
            const wchar_t *before;
            int            start, end;
            const wchar_t *after;
        };

        const TabCase cases[] = {
            {L"ab", 1, 1, L"a   b"},
            {L" \tXYZ", 2, 2, L" \t    XYZ"},
            {L" \tXYZ", 4, 2, L" \t    Z"},
            {L"\x03bb\tX", 2, 2, L"\x03bb\t    X"},
            {L"\xd83d\xde00X", 2, 2, L"\xd83d\xde00  X"},
        };
        for (const TabCase &item : cases)
        {
            EditPair pair = {};
            CHECK(open_edit_pair(&pair, item.before, encoding));
            TextView_SetStyleBool(pair.view, TXS_INSERTSPACES, TRUE);
            SendMessage(pair.view, EM_SETSEL, item.start, item.end);
            SendMessage(pair.view, WM_CHAR, '\t', 0);
            CHECK(window_text(pair.view) == item.after);
            CHECK(TextView_Undo(pair.view));
            CHECK(window_text(pair.view) == item.before);
            CHECK(TextView_Redo(pair.view));
            CHECK(window_text(pair.view) == item.after);
            close_edit_pair(&pair);
        }
    }

    EditPair pair = {};
    CHECK(open_edit_pair(&pair, L"a\tX", NCP_UTF8));
    TextView_SetTabWidth(pair.view, 3);
    TextView_SetStyleBool(pair.view, TXS_INSERTSPACES, TRUE);
    SendMessage(pair.view, EM_SETSEL, 3, 3);
    SendMessage(pair.view, WM_CHAR, '\t', 0);
    CHECK(window_text(pair.view) == L"a\tX  ");
    TextView_SetStyleBool(pair.view, TXS_INSERTSPACES, FALSE);
    SendMessage(pair.view, WM_CHAR, '\t', 0);
    CHECK(window_text(pair.view) == L"a\tX  \t");
    close_edit_pair(&pair);
}

void textview_auto_indent_preserves_line_format_and_undo()
{
    for (TEXT_ENCODING encoding : {NCP_UTF8, NCP_UTF16, NCP_UTF16BE, NCP_UTF32, NCP_UTF32BE})
    {
        for (const wchar_t *linebreak : {L"\r\n", L"\n", L"\r"})
        {
            for (BOOL spaces : {FALSE, TRUE})
            {
                std::wstring before = std::wstring(L"head") + linebreak + L"\t  \x03bb";
                EditPair     pair   = {};
                CHECK(open_edit_pair(&pair, before.c_str(), encoding));
                TextView_SetStyleBool(pair.view, TXS_AUTOINDENT, TRUE);
                TextView_SetStyleBool(pair.view, TXS_INSERTSPACES, spaces);
                SendMessage(pair.view, EM_SETSEL, before.size(), before.size());
                SendMessage(pair.view, WM_CHAR, 'x', 0);
                SendMessage(pair.view, WM_CHAR, '\r', 0);
                std::wstring expected = before + L"x" + linebreak + (spaces ? L"      " : L"\t  ");
                CHECK(window_text(pair.view) == expected);
                CHECK(TextView_Undo(pair.view));
                CHECK(window_text(pair.view) == before + L"x");
                CHECK(TextView_Redo(pair.view));
                CHECK(window_text(pair.view) == expected);
                close_edit_pair(&pair);
            }
        }
    }
}

void textview_auto_indent_uses_the_selection_start_and_can_be_disabled()
{
    struct IndentCase
    {
        const wchar_t *before;
        int            start, end;
        const wchar_t *after;
    };

    const IndentCase cases[] = {
        {L"    body", 2, 2, L"  \r\n    body"},
        {L"\talpha\r\n  beta", 5, 2, L"\ta\r\n    a\r\n  beta"},
        {L"plain", 5, 5, L"plain\r\n"},
    };
    for (const IndentCase &item : cases)
    {
        EditPair pair = {};
        CHECK(open_edit_pair(&pair, item.before, NCP_UTF8));
        TextView_SetStyleBool(pair.view, TXS_AUTOINDENT, TRUE);
        TextView_SetStyleBool(pair.view, TXS_INSERTSPACES, TRUE);
        SendMessage(pair.view, EM_SETSEL, item.start, item.end);
        SendMessage(pair.view, WM_CHAR, '\r', 0);
        CHECK(window_text(pair.view) == item.after);
        CHECK(TextView_Undo(pair.view));
        CHECK(window_text(pair.view) == item.before);
        close_edit_pair(&pair);
    }

    EditPair pair = {};
    CHECK(open_edit_pair(&pair, L"  body", NCP_UTF8));
    TextView_SetStyleBool(pair.view, TXS_AUTOINDENT, FALSE);
    SendMessage(pair.view, EM_SETSEL, 6, 6);
    SendMessage(pair.view, WM_CHAR, '\r', 0);
    CHECK(window_text(pair.view) == L"  body\r\n");
    close_edit_pair(&pair);

    // Leading whitespace can span multiple TextReader blocks.
    std::wstring longIndent(300, L' ');
    std::wstring before = longIndent + L"x";
    CHECK(open_edit_pair(&pair, before.c_str(), NCP_UTF8));
    TextView_SetStyleBool(pair.view, TXS_AUTOINDENT, TRUE);
    SendMessage(pair.view, EM_SETSEL, before.size(), before.size());
    SendMessage(pair.view, WM_CHAR, '\r', 0);
    CHECK(window_text(pair.view) == before + L"\r\n" + longIndent);
    close_edit_pair(&pair);
}

void textview_tab_and_auto_indent_respect_edit_modes()
{
    EditPair pair = {};
    CHECK(open_edit_pair(&pair, L"  abcd", NCP_UTF8));
    TextView_SetStyleBool(pair.view, TXS_AUTOINDENT, TRUE);
    TextView_SetStyleBool(pair.view, TXS_INSERTSPACES, TRUE);
    TextView_SetEditMode(pair.view, MODE_READONLY);
    int changes = g_changes_notified;
    SendMessage(pair.view, WM_CHAR, '\t', 0);
    SendMessage(pair.view, WM_CHAR, '\r', 0);
    CHECK(window_text(pair.view) == L"  abcd");
    CHECK(g_changes_notified == changes && !TextView_GetModify(pair.view));

    // Enter splits the line without overwriting the following text.
    TextView_SetEditMode(pair.view, MODE_OVERWRITE);
    SendMessage(pair.view, EM_SETSEL, 4, 4);
    SendMessage(pair.view, WM_CHAR, '\r', 0);
    CHECK(window_text(pair.view) == L"  ab\r\n  cd");
    CHECK(TextView_GetEditMode(pair.view) == MODE_OVERWRITE);
    CHECK(TextView_Undo(pair.view));
    CHECK(window_text(pair.view) == L"  abcd");
    SendMessage(pair.view, EM_SETSEL, 1, 1);
    SendMessage(pair.view, WM_CHAR, '\t', 0);
    CHECK(window_text(pair.view) == L"    cd");
    close_edit_pair(&pair);
}

// Recovery tests use the same hidden controls as the other view tests.
struct RecoveryStore
{
    TCHAR path[MAX_PATH];

    RecoveryStore()
    {
        CHECK(write_temp_file("", 0, path));
        CHECK(DeleteFile(path));
        CHECK(CreateDirectory(path, 0));
    }

    ~RecoveryStore()
    {
        TCHAR           pattern[MAX_PATH], file[MAX_PATH];
        WIN32_FIND_DATA data;
        wsprintf(pattern, TEXT("%s\\*"), path);
        HANDLE find = FindFirstFile(pattern, &data);
        if (find != INVALID_HANDLE_VALUE)
        {
            do
            {
                if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                {
                    wsprintf(file, TEXT("%s\\%s"), path, data.cFileName);
                    DeleteFile(file);
                }
            } while (FindNextFile(find, &data));
            FindClose(find);
        }
        RemoveDirectory(path);
    }
};

void textview_recovers_encoding_selection_and_both_histories()
{
    for (TEXT_ENCODING encoding : {NCP_UTF8, NCP_UTF16, NCP_UTF16BE, NCP_UTF32, NCP_UTF32BE})
    {
        RecoveryStore store;
        EditPair      pair = {};
        CHECK(open_edit_pair(&pair, L"one\r\ntwo \x03bb\r\nthree", encoding));
        TextView_SetInMemoryLimit(pair.view, 1024 * 1024);
        CHECK(TextView_OpenFile(pair.view, pair.path));
        SendMessage(pair.view, EM_SETSEL, 0, 3);
        SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"first");
        SendMessage(pair.view, EM_SETSEL, 0, 0);
        SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"extra");
        TextView_Undo(pair.view);
        CHECK(TextView_CanUndo(pair.view) && TextView_CanRedo(pair.view));
        SendMessage(pair.view, EM_SETSEL, 9, 7);
        TEXTVIEWRECOVERY state = {};
        state.directory        = store.path;
        lstrcpy(state.filename, pair.path);
        CHECK(TextView_SaveState(pair.view, &state));
        const std::wstring expected = window_text(pair.view);
        DestroyWindow(pair.parent); // original sequence gone; original file remains the base

        HWND parent = create_hidden_parent(), view = create_textview(parent);
        state.filename[0] = 0;
        CHECK(TextView_LoadState(view, &state));
        CHECK(lstrcmp(state.filename, pair.path) == 0);
        CHECK(window_text(view) == expected && TextView_GetModify(view));
        CHECK(TextView_GetFormat(view) == encoding);
        CHECK(TextView_GetBom(view) == (encoding != NCP_UTF8));
        CHECK(TextView_CanUndo(view) && TextView_CanRedo(view));
        DWORD start = 0, end = 0;
        SendMessage(view, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
        CHECK(start == 7 && end == 9);
        TextView_Redo(view);
        CHECK(window_text(view) == L"extra" + expected);
        TextView_Undo(view);
        CHECK(window_text(view) == expected);
        TextView_Undo(view);
        CHECK(window_text(view) == L"one\r\ntwo \x03bb\r\nthree");
        CHECK(!TextView_GetModify(view));
        TextView_Redo(view);
        SendMessage(view, EM_SETSEL, 0, 0);
        SendMessage(view, EM_REPLACESEL, TRUE, (LPARAM)L"new ");
        CHECK(TextView_SaveState(view, &state)); // continuation seals a new buffer
        DestroyWindow(parent);
        parent = create_hidden_parent();
        view   = create_textview(parent);
        CHECK(TextView_LoadState(view, &state));
        CHECK(window_text(view) == L"new " + expected);
        if (encoding == NCP_UTF8)
        {
            // Save replaces the original, but its old bytes remain needed by undo.
            state.preserveSources = TRUE;
            CHECK(TextView_SaveState(view, &state));
            state.preserveSources = FALSE;
            CHECK(TextView_SaveFile(view, pair.path, encoding, FALSE, 0));
            CHECK(!TextView_GetModify(view));
            SendMessage(view, EM_SETSEL, 0, 0);
            SendMessage(view, EM_REPLACESEL, TRUE, (LPARAM)L"after save ");
            CHECK(TextView_SaveState(view, &state));
            DestroyWindow(parent);
            parent = create_hidden_parent();
            view   = create_textview(parent);
            CHECK(TextView_LoadState(view, &state));
            CHECK(window_text(view) == L"after save new " + expected);
            TextView_Undo(view);
            CHECK(!TextView_GetModify(view));
            TextView_Undo(view);
            CHECK(window_text(view) == expected && TextView_GetModify(view));
        }
        DestroyWindow(parent);
        CHECK(DeleteFile(pair.path));
    }
}

void textview_failed_recovery_or_revert_keeps_the_open_document()
{
    RecoveryStore store;
    HWND          parent = create_hidden_parent(), view = create_textview(parent);
    TextView_Clear(view); // the app sends File > New before accepting input
    SendMessage(view, EM_REPLACESEL, TRUE, (LPARAM)L"untitled changes");
    TEXTVIEWRECOVERY state = {};
    state.directory        = store.path;
    CHECK(TextView_SaveState(view, &state));
    TextView_Clear(view);
    CHECK(TextView_LoadState(view, &state));
    CHECK(!state.filename[0]);
    CHECK(window_text(view) == L"untitled changes");
    TCHAR missing[MAX_PATH];
    wsprintf(missing, TEXT("%s\\missing.txt"), store.path);
    CHECK(!TextView_OpenFile(view, missing));
    CHECK(window_text(view) == L"untitled changes" && TextView_GetModify(view));

    // A valid sequence with invalid document metadata must never replace it.
    RecoveryStore invalid;
    sequence      raw;
    CHECK(raw.init());
    CHECK(raw.insert(0, (const seqchar *)"bad", 3));
    state_writer writer(invalid.path);
    writer.set_context(std::vector<uint8_t>(56, 0));
    CHECK(raw.save_state(writer));
    state.directory = invalid.path;
    lstrcpy(state.filename, TEXT("unchanged"));
    CHECK(!TextView_LoadState(view, &state));
    CHECK(lstrcmp(state.filename, TEXT("unchanged")) == 0);
    CHECK(window_text(view) == L"untitled changes" && TextView_CanUndo(view));

    // Transactional opening must carry the user's small-file memory setting
    // into the new document, including after a recovery.
    TCHAR small[MAX_PATH];
    CHECK(write_temp_file("small", 5, small));
    TextView_SetInMemoryLimit(view, 1024);
    CHECK(TextView_OpenFile(view, small));
    CHECK(TextView_OpenFile(view, small));
    HANDLE writerHandle = CreateFile(small, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0,
                                     OPEN_EXISTING, 0, 0);
    CHECK(writerHandle != INVALID_HANDLE_VALUE);
    if (writerHandle != INVALID_HANDLE_VALUE)
        CloseHandle(writerHandle);
    DestroyWindow(parent);
    CHECK(DeleteFile(small));
}

struct RecoveryHost
{
    RecoveryStore root;
    HWND          parent, view;

    RecoveryHost()
    {
        lstrcpy(recovery_test_root, root.path);
        RecoveryReset();
        Open();
    }

    void Open()
    {
        parent = create_hidden_parent();
        view   = create_textview(parent);
        CHECK(parent && view);
        g_hwndMain      = parent;
        g_hwndTextView  = view;
        g_szFileName[0] = g_szFileTitle[0] = 0;
        recovery_notice                    = 0;
        TextView_Clear(view);
    }

    void Restart()
    {
        DestroyWindow(parent);
        RecoveryShutdown();
        g_hwndMain = g_hwndTextView = 0;
        Open();
    }

    bool MarkerPath(TCHAR path[MAX_PATH], const TCHAR *marker)
    {
        TCHAR           pattern[MAX_PATH];
        WIN32_FIND_DATA data;
        wsprintf(pattern, TEXT("%s\\{*"), root.path);
        HANDLE find = FindFirstFile(pattern, &data);
        if (find == INVALID_HANDLE_VALUE)
            return false;
        wsprintf(path, TEXT("%s\\%s\\%s"), root.path, data.cFileName, marker);
        FindClose(find);
        return true;
    }

    ~RecoveryHost()
    {
        TextView_Clear(view);
        RecoveryReset();
        DestroyWindow(parent);
        g_hwndMain = g_hwndTextView = 0;
        recovery_test_root[0]       = 0;
    }
};

void recovery_controller_keeps_the_final_edit_and_both_histories_on_exit()
{
    RecoveryHost host;
    SendMessage(host.view, EM_REPLACESEL, TRUE, (LPARAM)L"first");
    SendMessage(host.view, EM_SETSEL, 0, 0);
    SendMessage(host.view, EM_REPLACESEL, TRUE, (LPARAM)L"second");
    TextView_Undo(host.view);
    CHECK(TextView_CanUndo(host.view) && TextView_CanRedo(host.view));
    // No idle tick: exit must capture the most recent state immediately.
    CHECK(RecoveryClose());
    host.Restart();
    CHECK(RecoveryRestore(host.parent));
    CHECK(recovery_notice == NOTIFY_SESSION_RESTORED_UNTITLED);
    CHECK(window_text(host.view) == L"first");
    CHECK(TextView_GetModify(host.view));
    CHECK(TextView_CanUndo(host.view) && TextView_CanRedo(host.view));
    TextView_Redo(host.view);
    CHECK(window_text(host.view) == L"secondfirst");
    TCHAR marker[MAX_PATH];
    CHECK(host.MarkerPath(marker, TEXT("session")));
    CHECK(GetFileAttributes(marker) == INVALID_FILE_ATTRIBUTES); // claimed session is active now

    // The same abandoned checkpoint without a graceful-exit marker is recovery.
    CHECK(RecoveryClose());
    CHECK(DeleteFile(marker));
    host.Restart();
    CHECK(RecoveryRestore(host.parent));
    CHECK(recovery_notice == NOTIFY_RECOVERED_UNTITLED);
    CHECK(window_text(host.view) == L"secondfirst");
}

void recovery_controller_failed_checkpoint_keeps_the_document_open()
{
    RecoveryHost host;
    SendMessage(host.view, EM_REPLACESEL, TRUE, (LPARAM)L"keep these last edits");
    TCHAR file[MAX_PATH];
    CHECK(write_temp_file("not a directory", 15, file));
    lstrcpy(recovery_test_root, file); // deterministic I/O failure, no permission changes
    CHECK(!RecoveryClose());
    CHECK(recovery_notice == NOTIFY_RECOVERY_WRITE_FAILED);
    CHECK(IsWindow(host.view) && TextView_GetModify(host.view));
    CHECK(window_text(host.view) == L"keep these last edits");
    lstrcpy(recovery_test_root, host.root.path);
    CHECK(DeleteFile(file));
    CHECK(RecoveryClose());
    host.Restart();
    CHECK(RecoveryRestore(host.parent));
    CHECK(window_text(host.view) == L"keep these last edits");
}

void recovery_controller_failed_exit_marker_can_be_retried()
{
    RecoveryHost host;
    SendMessage(host.view, EM_REPLACESEL, TRUE, (LPARAM)L"last keystroke");
    CHECK(RecoveryBeforeSave());
    TCHAR marker[MAX_PATH];
    CHECK(host.MarkerPath(marker, TEXT("session")));
    HANDLE lock = CreateFile(marker, GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN, 0);
    CHECK(lock != INVALID_HANDLE_VALUE);
    CHECK(!RecoveryClose());
    CHECK(IsWindow(host.view) && window_text(host.view) == L"last keystroke");
    CloseHandle(lock);
    CHECK(DeleteFile(marker));
    CHECK(RecoveryClose());
    host.Restart();
    CHECK(RecoveryRestore(host.parent));
    CHECK(recovery_notice == NOTIFY_SESSION_RESTORED_UNTITLED);
    CHECK(window_text(host.view) == L"last keystroke");
}

void recovery_controller_does_not_restore_saved_or_discarded_documents()
{
    RecoveryHost host;
    CHECK(RecoveryClose());
    host.Restart();
    CHECK(!RecoveryRestore(host.parent));
    SendMessage(host.view, EM_REPLACESEL, TRUE, (LPARAM)L"discard me");
    CHECK(RecoveryBeforeSave());
    TextView_Clear(host.view);
    RecoveryReset(); // New after explicit Discard
    CHECK(RecoveryClose());
    host.Restart();
    CHECK(!RecoveryRestore(host.parent));
    CHECK(window_text(host.view).empty());
}

void recovery_controller_restores_named_work_without_saving_the_original()
{
    RecoveryHost host;
    TCHAR        original[MAX_PATH];
    CHECK(write_temp_file("original", 8, original));
    CHECK(TextView_OpenFile(host.view, original));
    lstrcpy(g_szFileName, original);
    lstrcpy(g_szFileTitle, _tcsrchr(original, _T('\\')) + 1);
    SendMessage(host.view, EM_SETSEL, 0, 0);
    SendMessage(host.view, EM_REPLACESEL, TRUE, (LPARAM)L"unsaved ");
    CHECK(RecoveryClose());
    host.Restart();
    CHECK(RecoveryRestore(host.parent));
    CHECK(recovery_notice == NOTIFY_SESSION_RESTORED);
    CHECK(lstrcmp(g_szFileName, original) == 0);
    CHECK(window_text(host.view) == L"unsaved original");
    HANDLE file      = CreateFile(original, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0,
                                  OPEN_EXISTING, 0, 0);
    char   bytes[32] = {};
    DWORD  n         = 0;
    CHECK(file != INVALID_HANDLE_VALUE);
    CHECK(ReadFile(file, bytes, sizeof(bytes), &n, 0));
    CloseHandle(file);
    CHECK(n == 8 && memcmp(bytes, "original", 8) == 0);

    CHECK(RecoveryBeforeSave());
    CHECK(TextView_SaveFile(host.view, original, NCP_UTF8, FALSE, 0));
    RecoverySaved();
    CHECK(RecoveryClose());
    host.Restart();
    CHECK(!RecoveryRestore(host.parent));
    CHECK(DeleteFile(original));
}

void recovery_controller_restores_multiple_sessions_newest_first()
{
    RecoveryHost host;
    SendMessage(host.view, EM_REPLACESEL, TRUE, (LPARAM)L"older session");
    CHECK(RecoveryClose());
    host.Restart();
    SendMessage(host.view, EM_REPLACESEL, TRUE, (LPARAM)L"newer session");
    CHECK(RecoveryClose());
    host.Restart();
    CHECK(RecoveryRestore(host.parent));
    CHECK(window_text(host.view) == L"newer session");
    TextView_Clear(host.view);
    RecoveryReset();
    CHECK(RecoveryRestore(host.parent));
    CHECK(window_text(host.view) == L"older session");
}

void textview_diff_marks_text_and_clears_cached_colours_on_save()
{
    EditPair pair = {};

    CHECK(open_edit_pair(&pair, L"alpha\r\nbeta", NCP_UTF8));
    TextView_SetStyleBool(pair.view, TXS_SELMARGIN | TXS_LINENUMBERS, TRUE);
    TextView_SetColor(pair.view, TXC_FOREGROUND, RGB(10, 20, 30));
    TextView_SetColor(pair.view, TXC_CHANGEDTEXT, RGB(190, 55, 55));
    TextView_SetColor(pair.view, TXC_SEARCHMATCHTEXT, RGB(40, 50, 60));

    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) == 0);
    SendMessage(pair.view, EM_SETSEL, 1, 3);
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"X\xd83d\xde00");

    std::vector<TextRun> attr = TextViewMarginProbe::attributes(pair.view, 0);

    CHECK(attr.size() >= 6);
    CHECK(attr[0].fg == RGB(10, 20, 30));
    CHECK(attr[1].fg == RGB(190, 55, 55));
    CHECK(attr[2].fg == RGB(190, 55, 55) && attr[3].fg == RGB(190, 55, 55));
    CHECK(attr[4].fg == RGB(10, 20, 30));
    CHECK(TextViewMarginProbe::outlined_marker(pair.view, 0));
    CHECK(TextViewMarginProbe::marker_has_right_padding(pair.view, 0));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) > 0);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 1) == 0);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDTEXT) == 0);
    CHECK(!TextViewMarginProbe::deletion_triangle(pair.view, 0, false));
    CHECK(!TextViewMarginProbe::deletion_triangle(pair.view, 0, true));

    TEXTVIEWFIND find = {};
    find.text         = L"X";
    find.length       = 1;
    TextView_ShowMatches(pair.view, &find, FALSE);
    SendMessage(pair.view, EM_SETSEL, 2, 4);
    attr = TextViewMarginProbe::attributes(pair.view, 0);
    CHECK(attr[1].fg == RGB(40, 50, 60));
    CHECK(attr[2].fg == RGB(190, 55, 55) && attr[2].sel && attr[3].sel);

    TextViewMarginProbe::cache_line(pair.view, 0);
    CHECK(TextViewMarginProbe::has_cache(pair.view));
    CHECK(TextView_SaveFile(pair.view, pair.path, NCP_UTF8, FALSE, 0));
    CHECK(!TextViewMarginProbe::has_cache(pair.view));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) == 0);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDTEXT) == 0);
    attr = TextViewMarginProbe::attributes(pair.view, 0);
    CHECK(attr[1].fg == RGB(40, 50, 60));
    CHECK(attr[2].fg == RGB(10, 20, 30) && attr[3].fg == RGB(10, 20, 30));

    CHECK(TextView_Undo(pair.view));
    attr = TextViewMarginProbe::attributes(pair.view, 0);
    CHECK(attr[1].fg == RGB(190, 55, 55) && attr[2].fg == RGB(190, 55, 55));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) > 0);

    close_edit_pair(&pair);
}

void textview_filtered_diff_uses_source_columns_and_clears_on_save()
{
    const TEXT_ENCODING encodings[] = {NCP_UTF8, NCP_UTF16, NCP_UTF16BE, NCP_UTF32, NCP_UTF32BE};

    for (TEXT_ENCODING encoding : encodings)
    {
        EditPair pair = {};

        CHECK(open_edit_pair(&pair, L"head\r\nbefore\r\nmatch\r\nafter", encoding));
        TextView_SetStyleBool(pair.view, TXS_SELMARGIN | TXS_LINENUMBERS, TRUE);
        TextView_SetColor(pair.view, TXC_FOREGROUND, RGB(10, 20, 30));
        TextView_SetColor(pair.view, TXC_CHANGEDTEXT, RGB(190, 55, 55));
        SendMessage(pair.view, EM_SETSEL, 21, 21);
        SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"X\xd83d\xde00");

        TEXTVIEWFIND find = {};
        find.text         = L"match";
        find.length       = 5;
        TextView_SetFilterContext(pair.view, 1);
        TextView_ShowMatches(pair.view, &find, TRUE);
        CHECK(window_text(pair.view) == L"before\r\nmatch\r\nX\xd83d\xde00"
                                        L"after\r\n");

        std::vector<TextRun> attr = TextViewMarginProbe::attributes(pair.view, 2);

        CHECK(attr.size() >= 9);
        CHECK(attr[0].fg == RGB(190, 55, 55));
        CHECK(attr[1].fg == RGB(190, 55, 55) && attr[2].fg == RGB(190, 55, 55));
        CHECK(attr[3].fg == RGB(10, 20, 30) && attr[8].fg == RGB(10, 20, 30));
        CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) == 0);
        CHECK(TextViewMarginProbe::marker_pixels(pair.view, 1) == 0);
        CHECK(TextViewMarginProbe::outlined_marker(pair.view, 2));
        CHECK(TextViewMarginProbe::marker_pixels(pair.view, 3) == 0);

        TextViewMarginProbe::cache_line(pair.view, 2);
        CHECK(TextView_SaveFile(pair.view, pair.path, encoding, encoding != NCP_UTF8, 0));
        CHECK(!TextViewMarginProbe::has_cache(pair.view));
        CHECK(TextViewMarginProbe::marker_pixels(pair.view, 2) == 0);
        attr = TextViewMarginProbe::attributes(pair.view, 2);
        CHECK(attr[0].fg == RGB(10, 20, 30) && attr[1].fg == RGB(10, 20, 30));

        // Removing a complete source line marks the following surviving row,
        // through the filtered UTF-16 copy in every supported Unicode encoding.
        TextView_ShowMatches(pair.view, &find, FALSE);
        SendMessage(pair.view, EM_SETSEL, 6, 14);
        SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"");
        TextView_ShowMatches(pair.view, &find, TRUE);
        CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDTEXT) == 0);
        CHECK(TextViewMarginProbe::marker_pixels(pair.view, 1) == 0);
        CHECK(TextViewMarginProbe::marker_pixels(pair.view, 1, TXC_CHANGEDTEXT) > 0);
        CHECK(TextViewMarginProbe::deletion_triangle(pair.view, 1, false));
        CHECK(!TextViewMarginProbe::deletion_triangle(pair.view, 1, true));
        CHECK(TextViewMarginProbe::marker_pixels(pair.view, 2, TXC_CHANGEDTEXT) == 0);

        close_edit_pair(&pair);
    }
}

void textview_diff_paints_deletions_once_at_empty_and_eof_boundaries()
{
    EditPair pair = {};

    CHECK(open_edit_pair(&pair, L"left\r\nright\r\n", NCP_UTF8));
    TextView_SetStyleBool(pair.view, TXS_SELMARGIN | TXS_LINENUMBERS, TRUE);
    SendMessage(pair.view, EM_SETSEL, 6, 11);
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"");
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) == 0);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 1) == 0);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 1, TXC_CHANGEDTEXT) > 0);
    CHECK(TextViewMarginProbe::deletion_triangle(pair.view, 1, false));
    CHECK(!TextViewMarginProbe::deletion_triangle(pair.view, 1, true));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 2) == 0);

    CHECK(TextView_Undo(pair.view));
    SendMessage(pair.view, EM_SETSEL, 6, -1);
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"");
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) == 0);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 1) == 0);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 1, TXC_CHANGEDTEXT) > 0);
    CHECK(TextViewMarginProbe::deletion_triangle(pair.view, 1, false));
    CHECK(!TextViewMarginProbe::deletion_triangle(pair.view, 1, true));

    SendMessage(pair.view, EM_SETSEL, 0, -1);
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"");
    CHECK(window_text(pair.view).empty());
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) == 0);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDTEXT) > 0);
    CHECK(TextViewMarginProbe::deletion_triangle(pair.view, 0, false));
    CHECK(!TextViewMarginProbe::deletion_triangle(pair.view, 0, true));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, UINT64_MAX) == 0);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, UINT64_MAX, TXC_CHANGEDTEXT) == 0);

    close_edit_pair(&pair);
}

void textview_diff_deletion_triangles_keep_both_boundaries_and_follow_history()
{
    EditPair pair = {};

    CHECK(open_edit_pair(&pair, L"ABCDE", NCP_UTF8));
    TextView_SetStyleBool(pair.view, TXS_SELMARGIN | TXS_LINENUMBERS, TRUE);
    SendMessage(pair.view, EM_SETSEL, 1, 2);
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"");
    SendMessage(pair.view, EM_SETSEL, 3, 4);
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"");
    CHECK(window_text(pair.view) == L"ACD");
    size_t bothTriangles = TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDTEXT);
    CHECK(TextViewMarginProbe::marker_has_right_padding(pair.view, 0));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) == 0);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDTEXT) > 0);
    CHECK(TextViewMarginProbe::deletion_triangle(pair.view, 0, false));
    CHECK(TextViewMarginProbe::deletion_triangle(pair.view, 0, true));

    CHECK(TextView_Undo(pair.view));
    CHECK(window_text(pair.view) == L"ACDE");
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDTEXT) > 0);
    CHECK(TextViewMarginProbe::deletion_triangle(pair.view, 0, false));
    CHECK(!TextViewMarginProbe::deletion_triangle(pair.view, 0, true));
    CHECK(TextView_Redo(pair.view));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDTEXT) == bothTriangles);

    CHECK(TextView_SaveFile(pair.view, pair.path, NCP_UTF8, FALSE, 0));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDTEXT) == 0);
    CHECK(TextView_Undo(pair.view));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDTEXT) == 0);
    CHECK(TextViewMarginProbe::outlined_marker(pair.view, 0));
    CHECK(TextView_Redo(pair.view));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) == 0);

    close_edit_pair(&pair);
}

void textview_diff_outlines_join_adjacent_lines()
{
    EditPair pair = {};

    CHECK(open_edit_pair(&pair, L"one\r\ntwo\r\nthree\r\nfour", NCP_UTF8));
    TextView_SetStyleBool(pair.view, TXS_SELMARGIN | TXS_LINENUMBERS, TRUE);
    TextView_SetColor(pair.view, TXC_CHANGEDLINE, RGB(35, 105, 75));
    TextView_SetColor(pair.view, TXC_CHANGEDLINEBG, RGB(215, 240, 225));
    SendMessage(pair.view, EM_SETSEL, 0, 17);
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"first\r\nsecond\r\nthird\r\n");

    CHECK(TextViewMarginProbe::marker_cap(pair.view, 0, false));
    CHECK(!TextViewMarginProbe::marker_cap(pair.view, 0, true));
    CHECK(!TextViewMarginProbe::marker_cap(pair.view, 1, false));
    CHECK(!TextViewMarginProbe::marker_cap(pair.view, 1, true));
    CHECK(!TextViewMarginProbe::marker_cap(pair.view, 2, false));
    CHECK(TextViewMarginProbe::marker_cap(pair.view, 2, true));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 3) == 0);

    for (size_w row = 0; row < 3; ++row)
    {
        CHECK(TextViewMarginProbe::outlined_marker(pair.view, row));
        CHECK(TextViewMarginProbe::marker_pixels(pair.view, row, TXC_CHANGEDTEXT) == 0);
        CHECK(TextViewMarginProbe::marker_has_right_padding(pair.view, row));

        std::vector<uint32_t> pixels = TextViewMarginProbe::paint(pair.view, row);
        int                   width  = TextViewMarginProbe::margin_width(pair.view);
        int                   height = (int)(pixels.size() / width);

        // Interior colour continues through joined rows; only the outer ends have caps.
        for (int y = row == 0 ? 1 : 0; y < height - (row == 2 ? 1 : 0); ++y)
        {
            CHECK(pixels[(size_t)y * width + width - 12] == 0xd7f0e1);

            for (int x = width - 8; x < width; ++x)
            {
                CHECK(pixels[(size_t)y * width + x] != 0xd7f0e1);
            }
        }
    }

    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 3, TXC_CHANGEDLINEBG) == 0);
    TextView_SetStyleBool(pair.view, TXS_CHANGEMARKERS, FALSE);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDLINEBG) == 0);
    TextView_SetStyleBool(pair.view, TXS_CHANGEMARKERS, TRUE);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDLINEBG) > 0);

    CHECK(TextView_Undo(pair.view));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) == 0);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDLINEBG) == 0);
    CHECK(TextView_Redo(pair.view));
    CHECK(!TextViewMarginProbe::marker_cap(pair.view, 0, true));
    CHECK(TextView_SaveFile(pair.view, pair.path, NCP_UTF8, FALSE, 0));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) == 0);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0, TXC_CHANGEDLINEBG) == 0);
    close_edit_pair(&pair);
}

void textview_filtered_diff_keeps_caps_across_hidden_lines()
{
    EditPair pair = {};

    CHECK(open_edit_pair(&pair, L"match one\r\nskip\r\nmatch two", NCP_UTF8));
    TextView_SetStyleBool(pair.view, TXS_SELMARGIN | TXS_LINENUMBERS, TRUE);
    SendMessage(pair.view, EM_SETSEL, 6, 9);
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"ONE");
    SendMessage(pair.view, EM_SETSEL, 23, 26);
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"TWO");

    TEXTVIEWFIND find = {};
    find.text         = L"match";
    find.length       = 5;
    TextView_SetFilterContext(pair.view, 0);
    TextView_ShowMatches(pair.view, &find, TRUE);
    CHECK(window_text(pair.view) == L"match ONE\r\nmatch TWO\r\n");

    for (size_w row = 0; row < 2; ++row)
    {
        CHECK(TextViewMarginProbe::marker_cap(pair.view, row, false));
        CHECK(TextViewMarginProbe::marker_cap(pair.view, row, true));
    }

    close_edit_pair(&pair);

    // Consecutive source rows still join when displayed through the filter.
    CHECK(open_edit_pair(&pair, L"match one\r\nmatch two", NCP_UTF8));
    TextView_SetStyleBool(pair.view, TXS_SELMARGIN | TXS_LINENUMBERS, TRUE);
    SendMessage(pair.view, EM_SETSEL, 6, 9);
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"ONE");
    SendMessage(pair.view, EM_SETSEL, 17, 20);
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"TWO");
    TextView_SetFilterContext(pair.view, 0);
    TextView_ShowMatches(pair.view, &find, TRUE);

    CHECK(TextViewMarginProbe::marker_cap(pair.view, 0, false));
    CHECK(!TextViewMarginProbe::marker_cap(pair.view, 0, true));
    CHECK(!TextViewMarginProbe::marker_cap(pair.view, 1, false));
    CHECK(TextViewMarginProbe::marker_cap(pair.view, 1, true));
    close_edit_pair(&pair);
}

void textview_diff_background_matches_the_whole_margin()
{
    EditPair pair = {};

    CHECK(open_edit_pair(&pair, L"unchanged", NCP_UTF8));
    TextView_SetStyleBool(pair.view, TXS_SELMARGIN | TXS_LINENUMBERS, TRUE);
    TextView_SetColor(pair.view, TXC_LINENUMBER, RGB(55, 70, 85));
    TextView_SetColor(pair.view, TXC_BACKGROUND, RGB(230, 240, 250));
    CHECK(TextViewMarginProbe::continuous_background(pair.view, 0, true));

    TextView_SetStyleBool(pair.view, TXS_LINENUMBERS, FALSE);
    TextView_SetColor(pair.view, TXC_SELMARGIN1, RGB(80, 90, 100));
    TextView_SetColor(pair.view, TXC_SELMARGIN2, RGB(160, 170, 180));
    CHECK(TextViewMarginProbe::continuous_background(pair.view, 0, false));
    close_edit_pair(&pair);
}

void textview_diff_indicators_can_be_hidden_without_losing_changes()
{
    EditPair pair = {};

    CHECK(open_edit_pair(&pair, L"unchanged", NCP_UTF8));
    TextView_SetStyleBool(pair.view, TXS_SELMARGIN | TXS_LINENUMBERS, TRUE);
    TextView_SetColor(pair.view, TXC_FOREGROUND, RGB(10, 20, 30));
    SendMessage(pair.view, EM_SETSEL, 0, 0);
    SendMessage(pair.view, EM_REPLACESEL, TRUE, (LPARAM)L"X");
    CHECK(TextViewMarginProbe::outlined_marker(pair.view, 0));

    int width = TextViewMarginProbe::margin_width(pair.view);

    TextView_SetStyleBool(pair.view, TXS_CHANGEMARKERS, FALSE);
    CHECK(width - TextViewMarginProbe::margin_width(pair.view) == 20);
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) == 0);
    CHECK(TextView_GetModify(pair.view));

    std::vector<TextRun> attrs = TextViewMarginProbe::attributes(pair.view, 0);

    CHECK(!attrs.empty() && attrs[0].fg == RGB(190, 55, 55));
    TextViewMarginProbe::cache_line(pair.view, 0);
    CHECK(TextViewMarginProbe::has_cache(pair.view));
    TextView_SetStyleBool(pair.view, TXS_HIGHLIGHTCHANGES, FALSE);
    CHECK(!TextViewMarginProbe::has_cache(pair.view));
    attrs = TextViewMarginProbe::attributes(pair.view, 0);
    CHECK(!attrs.empty() && attrs[0].fg == RGB(10, 20, 30));
    CHECK(TextViewMarginProbe::marker_pixels(pair.view, 0) == 0);

    TextView_SetStyleBool(pair.view, TXS_CHANGEMARKERS, TRUE);
    CHECK(TextViewMarginProbe::margin_width(pair.view) == width);
    CHECK(TextViewMarginProbe::outlined_marker(pair.view, 0));
    attrs = TextViewMarginProbe::attributes(pair.view, 0);
    CHECK(!attrs.empty() && attrs[0].fg == RGB(10, 20, 30));
    CHECK(TextView_GetModify(pair.view));

    TextView_SetStyleBool(pair.view, TXS_HIGHLIGHTCHANGES, TRUE);
    attrs = TextViewMarginProbe::attributes(pair.view, 0);
    CHECK(!attrs.empty() && attrs[0].fg == RGB(190, 55, 55));
    CHECK(TextViewMarginProbe::outlined_marker(pair.view, 0));
    CHECK(window_text(pair.view) == L"Xunchanged");
    close_edit_pair(&pair);
}

// Key navigation, click-to-caret and painting: what splitting TextView into an
// engine and a Win32 host touches. Positions are UTF-16 units, as EM_GETSEL
// gives them.

// Press a key with Ctrl and Shift held or not. TextView reads them with
// GetKeyState, which follows this thread's own keyboard state, so nothing
// reaches the desktop.
void press_key(HWND view, UINT key, bool ctrl = false, bool shift = false)
{
    BYTE keys[256] = {};

    keys[VK_CONTROL] = ctrl ? 0x80 : 0;
    keys[VK_SHIFT]   = shift ? 0x80 : 0;
    SetKeyboardState(keys);

    SendMessage(view, WM_KEYDOWN, key, 1);

    keys[VK_CONTROL] = 0;
    keys[VK_SHIFT]   = 0;
    SetKeyboardState(keys);
}

// Click at a point in the window, with Shift held or not
void click(HWND view, int x, int y, bool shift = false)
{
    BYTE keys[256] = {};

    keys[VK_SHIFT] = shift ? 0x80 : 0;
    SetKeyboardState(keys);

    SendMessage(view, WM_LBUTTONDOWN, shift ? MK_LBUTTON | MK_SHIFT : MK_LBUTTON, MAKELPARAM(x, y));
    SendMessage(view, WM_LBUTTONUP, 0, MAKELPARAM(x, y));

    keys[VK_SHIFT] = 0;
    SetKeyboardState(keys);
}

struct Selection
{
    DWORD start;
    DWORD end;
};

Selection selection(HWND view)
{
    Selection sel = {};

    SendMessage(view, EM_GETSEL, (WPARAM)&sel.start, (LPARAM)&sel.end);
    return sel;
}

// The caret's position, with nothing selected
DWORD caret(HWND view)
{
    Selection sel = selection(view);

    CHECK(sel.start == sel.end);
    return sel.end;
}

// Press a key and check where the caret goes
void expect_key_moves(HWND view, UINT key, bool ctrl, DWORD expected, const char *name)
{
    DWORD before = caret(view);
    DWORD after;

    press_key(view, key, ctrl);
    after = caret(view);

    if (after != expected)
    {
        printf("%s from %lu: caret at %lu, expected %lu\n", name, before, after, expected);
        g_failures++;
    }
}

// Where a character starts in the window
POINT char_pos(HWND view, DWORD index)
{
    LRESULT pos   = SendMessage(view, EM_POSFROMCHAR, index, 0);
    POINT   point = {(short)LOWORD(pos), (short)HIWORD(pos)};

    CHECK(pos != -1);
    return point;
}

const TEXT_ENCODING nav_encodings[] = {NCP_UTF8, NCP_UTF16, NCP_UTF32};

void textview_arrows_step_over_whole_characters()
{
    // U+1F600 is the units at 1 and 2; U+0301 at 4 combines with the e at 3.
    // The line break is at 6 and 7.
    const wchar_t text[] = L"a\xd83d\xde00"
                           L"e\x0301"
                           L"b\r\nxy";

    const DWORD rights[] = {1, 3, 5, 6, 8, 9, 10, 10};
    const DWORD lefts[]  = {9, 8, 6, 5, 3, 1, 0, 0};

    for (TEXT_ENCODING encoding : nav_encodings)
    {
        EditPair pair = {};

        CHECK(open_edit_pair(&pair, text, encoding));

        for (DWORD expected : rights)
        {
            expect_key_moves(pair.view, VK_RIGHT, false, expected, "Right");
        }

        for (DWORD expected : lefts)
        {
            expect_key_moves(pair.view, VK_LEFT, false, expected, "Left");
        }

        // starting inside a character, a step goes to the next one
        SendMessage(pair.view, EM_SETSEL, 4, 4);
        expect_key_moves(pair.view, VK_RIGHT, false, 5, "Right");

        close_edit_pair(&pair);
    }
}

void textview_arrows_leave_an_empty_last_line()
{
    // the last line is empty: the caret starts on it, at 4
    for (TEXT_ENCODING encoding : nav_encodings)
    {
        EditPair pair = {};

        CHECK(open_edit_pair(&pair, L"ab\r\n", encoding));

        SendMessage(pair.view, EM_SETSEL, 4, 4);
        expect_key_moves(pair.view, VK_LEFT, false, 2, "Left");
        expect_key_moves(pair.view, VK_RIGHT, false, 4, "Right");

        close_edit_pair(&pair);
    }
}

void textview_word_moves_skip_whitespace_and_line_breaks()
{
    // U+0301 at 8 belongs to the word "cafe" that starts at 4. The second line
    // starts at 15 with two spaces.
    const wchar_t text[] = L"one cafe\x0301 two\r\n  next";

    const DWORD rights[] = {4, 10, 13, 15, 17};
    const DWORD lefts[]  = {15, 13, 10, 4, 0, 0};

    for (TEXT_ENCODING encoding : nav_encodings)
    {
        EditPair pair = {};

        CHECK(open_edit_pair(&pair, text, encoding));

        for (DWORD expected : rights)
        {
            expect_key_moves(pair.view, VK_RIGHT, true, expected, "Ctrl+Right");
        }

        for (DWORD expected : lefts)
        {
            expect_key_moves(pair.view, VK_LEFT, true, expected, "Ctrl+Left");
        }

        close_edit_pair(&pair);
    }
}

void textview_home_and_end_go_to_whole_characters()
{
    // the first line ends in U+1F600, at 2 and 3; the last line starts at 6
    const wchar_t text[] = L"ab\xd83d\xde00\r\nc\xd83d\xde00";

    for (TEXT_ENCODING encoding : nav_encodings)
    {
        EditPair pair = {};

        CHECK(open_edit_pair(&pair, text, encoding));

        SendMessage(pair.view, EM_SETSEL, 1, 1);
        expect_key_moves(pair.view, VK_END, false, 4, "End");
        expect_key_moves(pair.view, VK_HOME, false, 0, "Home");
        expect_key_moves(pair.view, VK_END, true, 9, "Ctrl+End");
        expect_key_moves(pair.view, VK_HOME, false, 6, "Home");
        expect_key_moves(pair.view, VK_END, false, 9, "End");
        expect_key_moves(pair.view, VK_HOME, true, 0, "Ctrl+Home");

        close_edit_pair(&pair);
    }
}

void textview_up_and_down_keep_the_column()
{
    // the lines start at 0, 8 and 12; the middle one is shorter than the
    // caret's column, and they all start alike, so this holds in any font
    const wchar_t text[] = L"ab\xd83d\xde00"
                           L"cd\r\n"
                           L"ab\r\n"
                           L"ab\xd83d\xde00"
                           L"cd";

    for (TEXT_ENCODING encoding : nav_encodings)
    {
        EditPair pair = {};

        CHECK(open_edit_pair(&pair, text, encoding));

        // reach the column with keys, which set the column up and down keep
        press_key(pair.view, VK_RIGHT);
        press_key(pair.view, VK_RIGHT);
        press_key(pair.view, VK_RIGHT);
        CHECK(caret(pair.view) == 4);

        expect_key_moves(pair.view, VK_DOWN, false, 10, "Down");
        expect_key_moves(pair.view, VK_DOWN, false, 16, "Down");
        expect_key_moves(pair.view, VK_DOWN, false, 16, "Down");
        expect_key_moves(pair.view, VK_UP, false, 10, "Up");
        expect_key_moves(pair.view, VK_UP, false, 4, "Up");
        expect_key_moves(pair.view, VK_UP, false, 4, "Up");

        close_edit_pair(&pair);
    }
}

void textview_shift_extends_the_selection_from_its_anchor()
{
    const wchar_t text[] = L"a\xd83d\xde00"
                           L"e\x0301"
                           L"b\r\nxy";

    for (TEXT_ENCODING encoding : nav_encodings)
    {
        EditPair  pair = {};
        Selection sel;

        CHECK(open_edit_pair(&pair, text, encoding));

        SendMessage(pair.view, EM_SETSEL, 1, 1);
        press_key(pair.view, VK_RIGHT, false, true);
        press_key(pair.view, VK_RIGHT, false, true);
        sel = selection(pair.view);
        CHECK(sel.start == 1 && sel.end == 5);

        // back past the anchor, the selection turns round
        press_key(pair.view, VK_LEFT, false, true);
        press_key(pair.view, VK_LEFT, false, true);
        press_key(pair.view, VK_LEFT, false, true);
        sel = selection(pair.view);
        CHECK(sel.start == 0 && sel.end == 1);

        // to the end of the line, and over the line break
        press_key(pair.view, VK_END, false, true);
        sel = selection(pair.view);
        CHECK(sel.start == 1 && sel.end == 6);

        press_key(pair.view, VK_RIGHT, false, true);
        sel = selection(pair.view);
        CHECK(sel.start == 1 && sel.end == 8);

        // and an arrow without Shift drops it
        press_key(pair.view, VK_RIGHT);
        CHECK(caret(pair.view) == 9);

        close_edit_pair(&pair);
    }
}

void textview_click_puts_the_caret_between_whole_characters()
{
    const wchar_t text[] = L"a\xd83d\xde00"
                           L"e\x0301"
                           L"b\r\nxy\r\nz";

    // where each character starts, on the first line and the second
    const DWORD starts[] = {0, 1, 3, 5, 8, 9};

    for (TEXT_ENCODING encoding : nav_encodings)
    {
        EditPair  pair = {};
        Selection sel;

        CHECK(open_edit_pair(&pair, text, encoding));

        // just inside a character's left edge, the caret goes before it
        for (DWORD index : starts)
        {
            POINT pos = char_pos(pair.view, index);

            click(pair.view, pos.x + 1, pos.y + 1);
            CHECK(caret(pair.view) == index);
        }

        // just inside the right edge of U+1F600 and of the e with its accent,
        // the caret goes after them, never between their units
        POINT emoji_end = char_pos(pair.view, 3);
        POINT e_end     = char_pos(pair.view, 5);

        click(pair.view, emoji_end.x - 1, emoji_end.y + 1);
        CHECK(caret(pair.view) == 3);
        click(pair.view, e_end.x - 1, e_end.y + 1);
        CHECK(caret(pair.view) == 5);

        // past the end of a line, the caret goes to its end
        POINT line_end = char_pos(pair.view, 5);

        click(pair.view, line_end.x + 200, line_end.y + 1);
        CHECK(caret(pair.view) == 6);

        // Shift+click extends the selection from where it was
        POINT second = char_pos(pair.view, 9);

        click(pair.view, char_pos(pair.view, 1).x + 1, 1);
        click(pair.view, second.x + 1, second.y + 1, true);
        sel = selection(pair.view);
        CHECK(sel.start == 1 && sel.end == 9);

        close_edit_pair(&pair);
    }
}

void textview_click_in_the_margin_selects_the_line()
{
    const wchar_t text[] = L"a\xd83d\xde00\r\nxy\r\nz";
    EditPair      pair   = {};
    Selection     sel;

    CHECK(open_edit_pair(&pair, text, NCP_UTF8));
    TextView_SetStyleBool(pair.view, TXS_SELMARGIN, TRUE);

    // the second line, with its line break
    click(pair.view, 1, char_pos(pair.view, 5).y + 1);
    sel = selection(pair.view);
    CHECK(sel.start == 5 && sel.end == 9);

    // the last line, which has none
    click(pair.view, 1, char_pos(pair.view, 9).y + 1);
    sel = selection(pair.view);
    CHECK(sel.start == 9 && sel.end == 10);

    close_edit_pair(&pair);
}

// The whole client area, drawn by WM_PRINTCLIENT into a memory bitmap
struct Picture
{
    int                   width;
    int                   height;
    std::vector<uint32_t> pixels;

    uint32_t at(int x, int y) const
    {
        return pixels[(size_t)y * width + x];
    }
};

Picture print_client(HWND view)
{
    Picture    picture = {};
    RECT       client;
    BITMAPINFO info   = {};
    void      *pixels = 0;

    GetClientRect(view, &client);
    picture.width  = client.right;
    picture.height = client.bottom;

    info.bmiHeader.biSize     = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth    = picture.width;
    info.bmiHeader.biHeight   = -picture.height;
    info.bmiHeader.biPlanes   = 1;
    info.bmiHeader.biBitCount = 32;

    HDC     dc     = CreateCompatibleDC(0);
    HBITMAP bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, 0, 0);

    CHECK(dc && bitmap && pixels);

    if (dc && bitmap && pixels)
    {
        HGDIOBJ previous = SelectObject(dc, bitmap);

        memset(pixels, 0, (size_t)picture.width * picture.height * sizeof(uint32_t));
        SendMessage(view, WM_PRINTCLIENT, (WPARAM)dc, PRF_CLIENT);
        GdiFlush();
        picture.pixels.assign((uint32_t *)pixels, (uint32_t *)pixels + (size_t)picture.width * picture.height);

        SelectObject(dc, previous);
    }

    DeleteObject(bitmap);
    DeleteDC(dc);

    return picture;
}

// FNV-1a over the pixels
uint64_t picture_hash(const Picture &picture)
{
    uint64_t hash = 14695981039346656037ULL;

    for (uint32_t pixel : picture.pixels)
    {
        for (int i = 0; i < 4; i++)
        {
            hash ^= (pixel >> (i * 8)) & 0xff;
            hash *= 1099511628211ULL;
        }
    }

    return hash;
}

uint32_t dib_pixel(COLORREF colour)
{
    return (GetRValue(colour) << 16) | (GetGValue(colour) << 8) | GetBValue(colour);
}

void textview_keeps_the_editor_font_for_spaces()
{
    EditPair pair = {};

    if (!open_edit_pair(&pair, L"typedef struct Version_Info\r\n{\r\n\tTCHAR query[128];\r\n}\r\n", NCP_UTF8))
    {
        CHECK(false);
        close_edit_pair(&pair);
        return;
    }

    HFONT editor = CreateFont(-20, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Courier New");
    HFONT fallback = CreateFont(-20, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, 0, L"Segoe UI");

    CHECK(editor && fallback);
    SendMessage(pair.view, WM_SETFONT, (WPARAM)editor, 0);
    uint64_t primary = picture_hash(print_client(pair.view));

    CHECK(TextView_AddFontFallback(pair.view, 0, fallback));
    CHECK(picture_hash(print_client(pair.view)) == primary);

    close_edit_pair(&pair);
    DeleteObject(fallback);
    DeleteObject(editor);
}

// A built-in palette's text, a PALETTE resource named by its file name (syntax.rc)
static std::string palette_resource(const wchar_t *name)
{
    HMODULE     module   = GetModuleHandle(0);
    HRSRC       resource = FindResource(module, name, L"PALETTE");
    DWORD       size     = resource ? SizeofResource(module, resource) : 0;
    HGLOBAL     data     = size ? LoadResource(module, resource) : 0;
    const char *text     = data ? static_cast<const char *>(LockResource(data)) : 0;

    return text ? std::string(text, size) : std::string();
}

void textview_selects_syntax_for_the_document_name()
{
    const UINT ids[] = {IDR_SYNTAX_C, IDR_SYNTAX_LOG, IDR_SYNTAX_MARKDOWN};
    EditPair   pair  = {};

    if (!open_edit_pair(&pair, L"return 42;\r\nINFO ready\r\n*emphasis*", NCP_UTF8))
    {
        CHECK(false);
        close_edit_pair(&pair);
        return;
    }

    std::wstring path(pair.path);
    std::wstring cpp = path + L".CPP";
    std::wstring log = path + L".log";
    std::wstring md  = path + L".md";

    LOGFONT style    = {};
    style.lfHeight   = -16;
    style.lfCharSet  = DEFAULT_CHARSET;
    lstrcpy(style.lfFaceName, L"Courier New");
    HFONT font = CreateFontIndirect(&style);

    CHECK(font != 0);
    SendMessage(pair.view, WM_SETFONT, (WPARAM)font, 0);
    TextView_SetSyntaxResources(pair.view, ids, ARRAYSIZE(ids));
    std::string     adwaita   = palette_resource(L"ADWAITA");
    std::string     classic   = palette_resource(L"CLASSIC");
    std::string     solarized = palette_resource(L"SOLARIZED");
    TEXTVIEWPALETTE palette   = {adwaita.c_str(), classic.c_str(), FALSE, RGB(0, 120, 215)};
    CHECK(!adwaita.empty() && !classic.empty() && !solarized.empty());
    CHECK(TextView_SetPalette(pair.view, &palette));
    uint64_t plain = picture_hash(print_client(pair.view));

    CHECK(TextView_SaveFile(pair.view, cpp.c_str(), NCP_UTF8, FALSE, 0));
    CHECK(TextView_OpenFile(pair.view, cpp.c_str()));
    auto code = TextViewMarginProbe::attributes(pair.view, 0);
    CHECK(!code.empty() && code[0].fg == RGB(0, 0, 255));

    CHECK(!TextView_OpenFile(pair.view, (cpp + L".missing").c_str()));
    code = TextViewMarginProbe::attributes(pair.view, 0);
    CHECK(!code.empty() && code[0].fg == RGB(0, 0, 255));

    palette.overlay = 0;
    palette.dark            = TRUE;
    CHECK(TextView_SetPalette(pair.view, &palette));
    CHECK(TextViewMarginProbe::colour(pair.view, TXC_BACKGROUND) == RGB(0x1d, 0x1d, 0x20));
    code = TextViewMarginProbe::attributes(pair.view, 0);
    CHECK(!code.empty() && code[0].fg == RGB(0xdc, 0x8a, 0xdd) && code[0].bold);

    palette.overlay = solarized.c_str();
    CHECK(TextView_SetPalette(pair.view, &palette));
    CHECK(TextViewMarginProbe::colour(pair.view, TXC_BACKGROUND) == RGB(0, 0x2b, 0x36));
    code = TextViewMarginProbe::attributes(pair.view, 0);
    CHECK(!code.empty() && code[0].fg == RGB(0x85, 0x99, 0) && code[0].bold);

    palette.dark = FALSE;
    CHECK(TextView_SetPalette(pair.view, &palette));
    CHECK(TextViewMarginProbe::colour(pair.view, TXC_BACKGROUND) == RGB(0xfd, 0xf6, 0xe3));

    COLORREF legacy[TXC_MAX_COLOURS];
    for (int i = 0; i < TXC_MAX_COLOURS; ++i)
        legacy[i] = TextViewMarginProbe::colour(pair.view, i);

    legacy[TXC_BACKGROUND] = RGB(0xe3, 0xf6, 0xfd);
    palette.overlay       = classic.c_str();
    palette.legacyColours = legacy;
    CHECK(TextView_SetPalette(pair.view, &palette));
    CHECK(TextViewMarginProbe::colour(pair.view, TXC_BACKGROUND) == legacy[TXC_BACKGROUND]);

    palette.legacyColours = 0;
    CHECK(TextView_SetPalette(pair.view, &palette));
    CHECK(TextView_SaveFile(pair.view, md.c_str(), NCP_UTF8, FALSE, 0));
    auto markdown = TextViewMarginProbe::attributes(pair.view, 2);
    CHECK(!markdown.empty() && markdown[0].italic);
    CHECK(picture_hash(print_client(pair.view)) != plain);

    CHECK(TextView_OpenFile(pair.view, pair.path));
    CHECK(picture_hash(print_client(pair.view)) == plain);

    CHECK(TextView_SaveFile(pair.view, log.c_str(), NCP_UTF8, FALSE, 0));
    CHECK(TextView_TailFile(pair.view, log.c_str()));
    auto levels = TextViewMarginProbe::attributes(pair.view, 1);
    CHECK(!levels.empty() && levels[0].fg == RGB(0, 96, 192));

    CHECK(TextView_Clear(pair.view));
    close_edit_pair(&pair);
    DeleteObject(font);
    DeleteFile(cpp.c_str());
    DeleteFile(log.c_str());
    DeleteFile(md.c_str());
}

// Show line numbers, so the margin is painted too, and the selection in one
// colour whether or not the window is active
void paint_styles(HWND view)
{
    TextView_SetStyleBool(view, TXS_SELMARGIN | TXS_LINENUMBERS, TRUE);
    TextView_SetColor(view, TXC_HIGHLIGHT, RGB(0x12, 0x34, 0x56));
    TextView_SetColor(view, TXC_HIGHLIGHT2, RGB(0x12, 0x34, 0x56));
    TextView_SetColor(view, TXC_HIGHLIGHTTEXT, RGB(0xfe, 0xdc, 0xba));
    TextView_SetColor(view, TXC_HIGHLIGHTTEXT2, RGB(0xfe, 0xdc, 0xba));
}

const wchar_t paint_text[] = L"Hello caf\x00e9 \x20ac \xd83d\xde00 e\x0301 end\r\n"
                             L"\tindented\r\n"
                             L"\r\n"
                             L"last line, long enough to scroll sideways past the right edge of the window, with "
                             L"more words after that to be sure it reaches well past it";

void textview_paints_the_same_text_alike_in_every_encoding()
{
    uint64_t hashes[3] = {};

    for (size_t e = 0; e < 3; e++)
    {
        EditPair pair = {};

        CHECK(open_edit_pair(&pair, paint_text, nav_encodings[e]));
        paint_styles(pair.view);
        SendMessage(pair.view, EM_SETSEL, 4, 27);

        Picture picture = print_client(pair.view);

        hashes[e] = picture_hash(picture);

        // something was drawn: more than one colour
        CHECK(std::count(picture.pixels.begin(), picture.pixels.end(), picture.pixels[0]) <
              (ptrdiff_t)picture.pixels.size());

        close_edit_pair(&pair);
    }

    CHECK(hashes[0] == hashes[1]);
    CHECK(hashes[0] == hashes[2]);
}

void textview_paints_the_margin_on_every_row()
{
    // the margin is drawn after each line's text, so nothing the text leaves
    // behind may stop it
    EditPair pair = {};

    CHECK(open_edit_pair(&pair, paint_text, NCP_UTF8));
    paint_styles(pair.view);
    TextView_SetColor(pair.view, TXC_LINENUMBER, RGB(0x21, 0x43, 0x65));
    SendMessage(pair.view, EM_SETSEL, 4, 27);

    Picture  picture = print_client(pair.view);
    uint32_t margin  = dib_pixel(RGB(0x21, 0x43, 0x65));

    // the rows of the four lines
    const DWORD starts[] = {0, 24, 35, 37};
    int         height   = char_pos(pair.view, 24).y;

    for (DWORD start : starts)
    {
        int y = char_pos(pair.view, start).y;

        CHECK(picture.at(1, y + height / 2) == margin);
        CHECK(picture.at(1, y + height - 1) == margin);
    }

    close_edit_pair(&pair);
}

void textview_paints_the_selection_over_exactly_its_characters()
{
    // U+1F600 and the e with its accent (units 13 to 18), "cafe" and "Hel", all
    // on the first line, which ends at 24
    const struct
    {
        DWORD start;
        DWORD end;
    } selections[] = {{13, 18}, {6, 10}, {0, 3}};

    for (TEXT_ENCODING encoding : nav_encodings)
    {
        EditPair pair = {};

        CHECK(open_edit_pair(&pair, paint_text, encoding));
        paint_styles(pair.view);

        for (const auto &range : selections)
        {
            SendMessage(pair.view, EM_SETSEL, range.start, range.end);

            Picture  picture   = print_client(pair.view);
            uint32_t highlight = dib_pixel(RGB(0x12, 0x34, 0x56));
            int      first     = picture.width;
            int      last      = -1;
            POINT    from      = char_pos(pair.view, range.start);
            POINT    to        = char_pos(pair.view, range.end);
            int      bottom    = char_pos(pair.view, 24).y;

            // the columns of the first line that show the selection's colour
            for (int y = 0; y < bottom; y++)
            {
                for (int x = 0; x < picture.width; x++)
                {
                    if (picture.at(x, y) != highlight)
                    {
                        continue;
                    }

                    first = min(first, x);
                    last  = max(last, x);
                }
            }

            if (first != from.x || last + 1 != to.x)
            {
                printf("selection %lu-%lu painted from x %d to %d, its characters span %ld to %ld\n", range.start,
                       range.end, first, last + 1, from.x, to.x);
                g_failures++;
            }
        }

        close_edit_pair(&pair);
    }
}

void textview_paints_the_same_after_scrolling_away_and_back()
{
    std::wstring text;
    EditPair     pair = {};

    for (int i = 0; i < 200; i++)
    {
        text += L"line ";
        text += std::to_wstring(i);
        text += L" caf\x00e9 \xd83d\xde00 e\x0301 and a long tail to scroll sideways"
                L" past the right edge of the window\r\n";
    }

    CHECK(open_edit_pair(&pair, text.c_str(), NCP_UTF8));
    paint_styles(pair.view);
    SendMessage(pair.view, EM_SETSEL, 30, 200);

    uint64_t before = picture_hash(print_client(pair.view));

    // down a line at a time, then a page, and back
    for (int i = 0; i < 3; i++)
    {
        SendMessage(pair.view, WM_VSCROLL, SB_LINEDOWN, 0);
    }

    SendMessage(pair.view, WM_VSCROLL, SB_PAGEDOWN, 0);
    CHECK(picture_hash(print_client(pair.view)) != before);

    SendMessage(pair.view, WM_VSCROLL, SB_PAGEUP, 0);

    for (int i = 0; i < 3; i++)
    {
        SendMessage(pair.view, WM_VSCROLL, SB_LINEUP, 0);
    }

    CHECK(picture_hash(print_client(pair.view)) == before);

    // and across
    for (int i = 0; i < 5; i++)
    {
        SendMessage(pair.view, WM_HSCROLL, SB_LINERIGHT, 0);
    }

    CHECK(picture_hash(print_client(pair.view)) != before);

    for (int i = 0; i < 5; i++)
    {
        SendMessage(pair.view, WM_HSCROLL, SB_LINELEFT, 0);
    }

    CHECK(picture_hash(print_client(pair.view)) == before);

    close_edit_pair(&pair);
}

// Paint hashes depend on the machine's fonts and settings, so no test expects
// particular values. Set NEATPAD_PAINT_HASHES to print them, to compare one
// build with another on the same machine.
void textview_paint_hashes_are_repeatable()
{
    char setting[8];
    bool print = GetEnvironmentVariableA("NEATPAD_PAINT_HASHES", setting, sizeof(setting)) != 0;

    const struct
    {
        const char   *name;
        TEXT_ENCODING encoding;
        DWORD         start;
        DWORD         end;
        int           hscroll;
    } scenes[] = {
        {"plain", NCP_UTF8, 0, 0, 0},
        {"selection", NCP_UTF16, 4, 27, 0},
        {"selection-across-lines", NCP_UTF8, 20, 40, 0},
        {"scrolled-across", NCP_UTF8, 0, 0, 2},
    };

    for (const auto &scene : scenes)
    {
        EditPair pair = {};

        CHECK(open_edit_pair(&pair, paint_text, scene.encoding));
        paint_styles(pair.view);
        SendMessage(pair.view, EM_SETSEL, scene.start, scene.end);

        // the view learns how wide its lines are as it paints them
        print_client(pair.view);

        for (int i = 0; i < scene.hscroll; i++)
        {
            SendMessage(pair.view, WM_HSCROLL, SB_LINERIGHT, 0);
        }

        uint64_t first  = picture_hash(print_client(pair.view));
        uint64_t second = picture_hash(print_client(pair.view));

        CHECK(first == second);

        if (print)
        {
            printf("paint hash %-24s %016llx\n", scene.name, (unsigned long long)first);
        }

        close_edit_pair(&pair);
    }
}

const test_case tests[] = {
    {"textview_keeps_the_editor_font_for_spaces", textview_keeps_the_editor_font_for_spaces},
    {"textview_selects_syntax_for_the_document_name", textview_selects_syntax_for_the_document_name},
    {"textview_diff_background_matches_the_whole_margin", textview_diff_background_matches_the_whole_margin},
    {"textview_diff_indicators_can_be_hidden_without_losing_changes",
     textview_diff_indicators_can_be_hidden_without_losing_changes},
    {"textview_diff_outlines_join_adjacent_lines", textview_diff_outlines_join_adjacent_lines},
    {"textview_filtered_diff_keeps_caps_across_hidden_lines", textview_filtered_diff_keeps_caps_across_hidden_lines},
    {"textview_diff_deletion_triangles_keep_both_boundaries_and_follow_history",
     textview_diff_deletion_triangles_keep_both_boundaries_and_follow_history},
    {"textview_diff_marks_text_and_clears_cached_colours_on_save",
     textview_diff_marks_text_and_clears_cached_colours_on_save},
    {"textview_filtered_diff_uses_source_columns_and_clears_on_save",
     textview_filtered_diff_uses_source_columns_and_clears_on_save},
    {"textview_diff_paints_deletions_once_at_empty_and_eof_boundaries",
     textview_diff_paints_deletions_once_at_empty_and_eof_boundaries},
    {"textview_tab_width_changes_layout_without_changing_text",
     textview_tab_width_changes_layout_without_changing_text},
    {"textview_tab_inserts_spaces_to_the_next_stop", textview_tab_inserts_spaces_to_the_next_stop},
    {"textview_auto_indent_preserves_line_format_and_undo", textview_auto_indent_preserves_line_format_and_undo},
    {"textview_auto_indent_uses_the_selection_start_and_can_be_disabled",
     textview_auto_indent_uses_the_selection_start_and_can_be_disabled},
    {"textview_tab_and_auto_indent_respect_edit_modes", textview_tab_and_auto_indent_respect_edit_modes},

    {"recovery_controller_keeps_the_final_edit_and_both_histories_on_exit",
     recovery_controller_keeps_the_final_edit_and_both_histories_on_exit},
    {"recovery_controller_failed_checkpoint_keeps_the_document_open",
     recovery_controller_failed_checkpoint_keeps_the_document_open},
    {"recovery_controller_failed_exit_marker_can_be_retried", recovery_controller_failed_exit_marker_can_be_retried},
    {"recovery_controller_does_not_restore_saved_or_discarded_documents",
     recovery_controller_does_not_restore_saved_or_discarded_documents},
    {"recovery_controller_restores_named_work_without_saving_the_original",
     recovery_controller_restores_named_work_without_saving_the_original},
    {"recovery_controller_restores_multiple_sessions_newest_first",
     recovery_controller_restores_multiple_sessions_newest_first},
    {"textview_recovers_encoding_selection_and_both_histories",
     textview_recovers_encoding_selection_and_both_histories},
    {"textview_failed_recovery_or_revert_keeps_the_open_document",
     textview_failed_recovery_or_revert_keeps_the_open_document},
    {"textview_edit_messages_match_an_edit_control", textview_edit_messages_match_an_edit_control},
    {"textview_edit_selection_covers_whole_characters", textview_edit_selection_covers_whole_characters},
    {"textview_edit_positions_round_trip", textview_edit_positions_round_trip},
    {"textview_edit_replacesel_matches_an_edit_control", textview_edit_replacesel_matches_an_edit_control},
    {"textview_edit_scrolling_matches_an_edit_control", textview_edit_scrolling_matches_an_edit_control},
    {"textview_edit_messages_index_as_they_need", textview_edit_messages_index_as_they_need},
    {"textview_goto_line_reports_indexing", textview_goto_line_reports_indexing},
    {"textview_converts_line_breaks", textview_converts_line_breaks},
    {"textview_filters_lines_and_goes_back_to_them", textview_filters_lines_and_goes_back_to_them},
    {"textview_filtered_gutter_uses_original_numbers", textview_filtered_gutter_uses_original_numbers},
    {"textview_filtered_gutter_waits_for_source_index", textview_filtered_gutter_waits_for_source_index},
    {"textview_filter_context_merges_ranges_and_applies_settings",
     textview_filter_context_merges_ranges_and_applies_settings},
    {"textview_filter_context_preserves_encodings_and_source_numbers",
     textview_filter_context_preserves_encodings_and_source_numbers},
    {"textview_filter_context_clips_at_document_ends", textview_filter_context_clips_at_document_ends},
    {"textview_filter_context_merges_across_scan_chunks", textview_filter_context_merges_across_scan_chunks},
    {"textview_filter_context_follows_new_surrounding_lines", textview_filter_context_follows_new_surrounding_lines},
    {"textview_arrows_step_over_whole_characters", textview_arrows_step_over_whole_characters},
    {"textview_arrows_leave_an_empty_last_line", textview_arrows_leave_an_empty_last_line},
    {"textview_word_moves_skip_whitespace_and_line_breaks", textview_word_moves_skip_whitespace_and_line_breaks},
    {"textview_home_and_end_go_to_whole_characters", textview_home_and_end_go_to_whole_characters},
    {"textview_up_and_down_keep_the_column", textview_up_and_down_keep_the_column},
    {"textview_shift_extends_the_selection_from_its_anchor", textview_shift_extends_the_selection_from_its_anchor},
    {"textview_click_puts_the_caret_between_whole_characters", textview_click_puts_the_caret_between_whole_characters},
    {"textview_click_in_the_margin_selects_the_line", textview_click_in_the_margin_selects_the_line},
    {"textview_paints_the_same_text_alike_in_every_encoding", textview_paints_the_same_text_alike_in_every_encoding},
    {"textview_paints_the_selection_over_exactly_its_characters",
     textview_paints_the_selection_over_exactly_its_characters},
    {"textview_paints_the_margin_on_every_row", textview_paints_the_margin_on_every_row},
    {"textview_paints_the_same_after_scrolling_away_and_back", textview_paints_the_same_after_scrolling_away_and_back},
    {"textview_paint_hashes_are_repeatable", textview_paint_hashes_are_repeatable},
};
}

const test_group textview_tests = { "textview", tests, sizeof(tests) / sizeof(tests[0]) };
