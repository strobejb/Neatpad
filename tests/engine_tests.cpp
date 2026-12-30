// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	TextView engine tests: the editor without a window, through a fake host,
//	layout and canvas, so they run on every platform and in each build's text
//	units. Every character is 8 pixels wide and a line is 16 high.
//
#include "tests.h"
#include "../src/TextView/TextViewInternal.h"

#include <type_traits>

namespace
{
const int CELL_WIDTH  = 8;
const int LINE_HEIGHT = 16;

// Whether the unit at i starts a character, rather than continuing one
bool starts_character(const tstring &text, size_t i)
{
    uint32_t unit = (uint32_t)(std::make_unsigned<tchar_t>::type)text[i];

    if (TCHAR_UTF8)
        return (unit & 0xC0) != 0x80;

    return unit < 0xDC00 || unit > 0xDFFF;
}

// Each unit's background and text colour, as the last line laid out with
// colours had them
static std::vector<uint32_t> last_backgrounds;
static std::vector<uint32_t> last_foregrounds;
static std::vector<bool>     last_bolds;
static std::vector<TextRect> fills; // what FakeCanvas filled, as x, y, width, height

//
//	A line laid out a character to a cell, with tab stops every tabWidth cells.
//	Cursor and word stops are at character starts, never inside one.
//
class FakeLayout : public TextLayout
{
  public:
    bool Analyze(const tchar_t *text, int length, TextRun *runs, int tabWidth) override
    {
        int x = 0;

        if (runs)
        {
            last_backgrounds.clear();
            last_foregrounds.clear();
            last_bolds.clear();

            for (int i = 0; i < length; i++)
            {
                last_backgrounds.push_back(runs[i].bg);
                last_foregrounds.push_back(runs[i].fg);
                last_bolds.push_back(runs[i].bold != 0);
            }
        }

        m_text.assign(text, length);
        m_x.assign(length + 1, 0);

        for (int i = 0; i < length; i++)
        {
            m_x[i] = x;

            if (!starts_character(m_text, i))
                continue;

            if (m_text[i] == '\t' && tabWidth > 0)
                x += tabWidth * CELL_WIDTH - x % (tabWidth * CELL_WIDTH);
            else
                x += CELL_WIDTH;
        }

        m_x[length] = x;
        return true;
    }

    int Length() override
    {
        return (int)m_text.size();
    }

    int Width() override
    {
        return m_x.back();
    }

    int OffsetToX(int offset, bool trailing) override
    {
        if (offset >= Length())
            return Width();

        return trailing ? m_x[Next(offset)] : m_x[offset];
    }

    void XToOffset(int x, int *offset, bool *trailing) override
    {
        int i = 0;

        while (i < Length() && m_x[Next(i)] <= x)
            i = Next(i);

        *offset   = i;
        *trailing = i < Length() && x >= (m_x[i] + m_x[Next(i)]) / 2;
    }

    int SnapXToOffset(int x, int *snappedX) override
    {
        int  offset;
        bool trailing;

        XToOffset(x, &offset, &trailing);

        if (trailing)
            offset = Next(offset);

        *snappedX = m_x[offset];
        return offset;
    }

    bool IsCursorStop(int offset) override
    {
        return offset >= Length() || starts_character(m_text, offset);
    }

    bool IsWordStop(int offset) override
    {
        if (offset >= Length())
            return true;

        return starts_character(m_text, offset) && IsWord(offset) && (offset == 0 || !IsWord(Prev(offset)));
    }

    bool IsWhiteSpace(int offset) override
    {
        return offset < Length() && (m_text[offset] == ' ' || m_text[offset] == '\t');
    }

    void SetSelection(int, int) override
    {
    }

    void SetSelectionColours(uint32_t, uint32_t) override
    {
    }

    void Draw(TextCanvas &, int, int, int, int, int, int, int, int) override
    {
    }

  private:
    int Next(int offset)
    {
        do
            offset++;
        while (offset < Length() && !starts_character(m_text, offset));

        return offset;
    }

    int Prev(int offset)
    {
        do
            offset--;
        while (offset > 0 && !starts_character(m_text, offset));

        return offset;
    }

    bool IsWord(int offset)
    {
        tchar_t ch = m_text[offset];

        return (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_' ||
               (uint32_t)(std::make_unsigned<tchar_t>::type)ch >= 0x80;
    }

    tstring          m_text;
    std::vector<int> m_x;
};

class FakeCanvas : public TextCanvas
{
  public:
    void BeginRow(int, int, int) override
    {
    }

    void EndRow() override
    {
    }

    void FillRect(int x, int y, int width, int height, uint32_t) override
    {
        fills.push_back({x, y, width, height});
    }

    void FillChecked(int, int, int, int, uint32_t, uint32_t) override
    {
    }

    int MarginTextWidth(const tchar_t *, int length) override
    {
        return length * CELL_WIDTH;
    }

    void DrawMarginText(int, int, const tchar_t *, int, uint32_t, uint32_t, int, int, int, int) override
    {
    }

    void DrawMarginImage(int, int, int, int, int) override
    {
    }
};

//
//	A host with nothing behind it: a 640 by 480 view with the focus, one font,
//	a clipboard of its own, and the notifications it was sent
//
class FakeHost : public TextViewHost
{
  public:
    unsigned              modifiers = 0;
    tstring               clipboard;
    bool                  clipboardLines = false;
    std::vector<unsigned> notified;

    void Invalidate() override
    {
    }

    void InvalidateRect(int, int, int, int) override
    {
    }

    void UpdateNow() override
    {
    }

    void ScrollPixels(int, int, int, int, int, int) override
    {
    }

    void SetVScroll(uint64_t, uint64_t, uint64_t) override
    {
    }

    uint64_t VScrollTrackPos(uint64_t) override
    {
        return 0;
    }

    void SetHScroll(int, int, int) override
    {
    }

    int HScrollTrackPos() override
    {
        return 0;
    }

    void CreateCaret(int, int) override
    {
    }

    void DestroyCaret() override
    {
    }

    void ShowCaret() override
    {
    }

    void HideCaret() override
    {
    }

    void SetCaretPos(int, int) override
    {
    }

    bool StartTimer(unsigned, unsigned) override
    {
        return true;
    }

    void StopTimer(unsigned) override
    {
    }

    void MousePosition(int *x, int *y) override
    {
        *x = 0;
        *y = 0;
    }

    void CaptureMouse() override
    {
    }

    void ReleaseMouse() override
    {
    }

    unsigned Modifiers() override
    {
        return modifiers;
    }

    void SetCursor(Cursor) override
    {
    }

    void ClientSize(int *width, int *height) override
    {
        *width  = 640;
        *height = 480;
    }

    bool HasFocus() override
    {
        return true;
    }

    bool IsActive() override
    {
        return true;
    }

    int CaretWidth() override
    {
        return 0;
    }

    int WheelScrollLines() override
    {
        return 3;
    }

    uint32_t SystemColour(int index) override
    {
        return (uint32_t)index;
    }

    int FontCount() override
    {
        return 1;
    }

    void GetFontMetrics(int, FontMetrics *metrics) override
    {
        metrics->height       = LINE_HEIGHT;
        metrics->ascent       = 12;
        metrics->averageWidth = CELL_WIDTH;
    }

    int TextWidth(const tchar_t *, int length) override
    {
        return length * CELL_WIDTH;
    }

    bool MarginImageSize(int *width, int *height) override
    {
        *width  = 0;
        *height = 0;
        return false;
    }

    TextLayout *CreateLayout() override
    {
        return new FakeLayout;
    }

    bool ReadClipboard(const std::function<void(const tchar_t *text, size_t length, bool lines)> &use) override
    {
        if (clipboard.empty())
            return false;

        use(clipboard.data(), clipboard.size(), clipboardLines);
        return true;
    }

    bool WriteClipboard(size_t length, const std::function<size_t(tchar_t *buffer)> &fill, bool lines) override
    {
        std::vector<tchar_t> buffer(length + 1);

        clipboard.assign(buffer.data(), fill(buffer.data()));
        clipboardLines = lines;
        return true;
    }

    intptr_t Notify(unsigned code, void *) override
    {
        notified.push_back(code);
        return 0;
    }
};

//
//	A view of a file holding text, in an encoding: the engine, its host, and
//	the file, which goes when the view does
//
struct EngineView
{
    FakeHost    host;
    TextView   *view;
    seqfilechar path[TEST_PATH_MAX];

    EngineView(const char32_t *text, TEXT_ENCODING encoding = NCP_UTF8)
    {
        std::string bytes = encode_text(text, encoding);

        view = new TextView(&host);
        view->OnSize(0, 640, 480);
        view->SetStyle(TXS_DISCOVERSETTINGS, TXS_DISCOVERSETTINGS);

        CHECK(write_temp_file(bytes.data(), bytes.size(), path));
        CHECK(view->OpenFile(path, -1, false));
    }

    ~EngineView()
    {
        delete view;
        delete_file(path);
    }

    void key(uint32_t key, unsigned modifiers = 0)
    {
        host.modifiers = modifiers;
        view->OnKeyDown(key, 0);
        host.modifiers = 0;
    }

    size_w column()
    {
        TextViewCursorInfo info;

        view->FillCursorInfo(&info);
        return info.nColumnNo;
    }

    tstring text()
    {
        TextDocument        *doc = view->FileDoc();
        std::vector<tchar_t> buf(static_cast<size_t>(doc->byte_length()) * 3 + 1);
        TextReader           reader = doc->text_from_range(TextPos(0), TextPos(doc->byte_length()));

        return tstring(buf.data(), reader.read(buf.data(), (uint32_t)buf.size()));
    }
};

// The units the start of some text takes: the column after it
size_w columns(const char32_t *text)
{
    return tstr(text).size();
}

void engine_arrows_step_over_whole_characters()
{
    EngineView v(U"a\u00e9\U0001F600b");

    CHECK(v.column() == 0);

    v.key(TVK_RIGHT);
    CHECK(v.column() == columns(U"a"));
    v.key(TVK_RIGHT);
    CHECK(v.column() == columns(U"a\u00e9"));
    v.key(TVK_RIGHT);
    CHECK(v.column() == columns(U"a\u00e9\U0001F600"));
    v.key(TVK_RIGHT);
    CHECK(v.column() == columns(U"a\u00e9\U0001F600b"));

    v.key(TVK_LEFT);
    CHECK(v.column() == columns(U"a\u00e9\U0001F600"));
    v.key(TVK_LEFT);
    CHECK(v.column() == columns(U"a\u00e9"));

    v.key(TVK_HOME);
    CHECK(v.column() == 0);
    v.key(TVK_END);
    CHECK(v.column() == columns(U"a\u00e9\U0001F600b"));
}

void engine_word_moves_stop_between_characters()
{
    EngineView v(U"\u00e9t\u00e9 caf\u00e9 x");

    v.key(TVK_RIGHT, TextViewHost::TVMOD_CTRL);
    CHECK(v.column() == columns(U"\u00e9t\u00e9 "));
    v.key(TVK_RIGHT, TextViewHost::TVMOD_CTRL);
    CHECK(v.column() == columns(U"\u00e9t\u00e9 caf\u00e9 "));
    v.key(TVK_LEFT, TextViewHost::TVMOD_CTRL);
    CHECK(v.column() == columns(U"\u00e9t\u00e9 "));
    v.key(TVK_LEFT, TextViewHost::TVMOD_CTRL);
    CHECK(v.column() == 0);
}

void engine_deletes_whole_characters()
{
    EngineView v(U"a\u00e9\U0001F600b");

    // backspace from the end: b, then the face, as a whole
    v.key(TVK_END);
    v.key(TVK_BACK);
    v.key(TVK_BACK);
    CHECK(v.text() == tstr(U"a\u00e9"));

    // delete from the start: a, then the e
    v.key(TVK_HOME);
    v.key(TVK_DELETE);
    CHECK(v.text() == tstr(U"\u00e9"));
    v.key(TVK_DELETE);
    CHECK(v.text() == tstr(U""));
}

void engine_selects_and_copies_whole_characters()
{
    // UTF-16 text decodes to more UTF-8 units than its bytes: the copy has room
    EngineView v(U"\u4e2d\u4e2d\U0001F600", NCP_UTF16);

    v.key(TVK_RIGHT, TextViewHost::TVMOD_SHIFT);
    CHECK(v.view->SelectionSize() == 2);

    v.view->SelectAll();
    CHECK(v.view->OnCopy());
    CHECK(v.host.clipboard == tstr(U"\u4e2d\u4e2d\U0001F600"));

    // and pasted at the end, it's all there twice
    v.key(TVK_END);
    CHECK(v.view->OnPaste());
    CHECK(v.text() == tstr(U"\u4e2d\u4e2d\U0001F600\u4e2d\u4e2d\U0001F600"));
}

void engine_overwrites_a_character_with_a_character()
{
    EngineView v(U"abc");
    tstring    e_acute = tstr(U"\u00e9");
    tstring    face    = tstr(U"\U0001F600");

    v.view->SetEditMode(MODE_OVERWRITE);

    // typed in place of one character each, however many units they take
    v.view->OnText(e_acute.c_str(), (uint32_t)e_acute.size());
    CHECK(v.text() == tstr(U"\u00e9bc"));
    v.view->OnText(face.c_str(), (uint32_t)face.size());
    CHECK(v.text() == tstr(U"\u00e9\U0001F600c"));
    CHECK(v.column() == columns(U"\u00e9\U0001F600"));
}

void engine_tab_spaces_count_characters()
{
    EngineView v(U"\u00e9\u00e9");

    // two characters in, a tab stop every 4: two spaces reach it
    v.view->SetStyle(TXS_INSERTSPACES, TXS_INSERTSPACES);
    v.key(TVK_END);
    v.view->OnText(TSTR("\t"), 1);
    CHECK(v.text() == tstr(U"\u00e9\u00e9  "));
}

void engine_types_and_tells_its_host()
{
    EngineView v(U"");
    tstring    text = tstr(U"caf\u00e9");

    v.view->OnText(text.c_str(), (uint32_t)text.size());
    CHECK(v.text() == text);
    CHECK(v.column() == text.size());
    CHECK(std::find(v.host.notified.begin(), v.host.notified.end(), (unsigned)TVNOTIFY_CHANGED) !=
          v.host.notified.end());
}

void engine_types_into_a_new_view()
{
    FakeHost host;
    TextView view(&host);
    tstring  text = tstr(U"caf\u00e9");

    // no file opened: the view starts with an empty document
    view.OnSize(0, 640, 480);
    view.OnText(text.c_str(), (uint32_t)text.size());
    CHECK(view.FileDoc()->byte_length() == 5);
}

void engine_paints_every_line()
{
    EngineView v(U"one\r\n\u00e9\t\U0001F600\r\n\u4e2d\u4e2d");
    FakeCanvas canvas;
    TextRect   rect = {0, 0, 640, 480};

    v.view->SetStyle(TXS_LINENUMBERS | TXS_SELMARGIN, TXS_LINENUMBERS | TXS_SELMARGIN);
    v.view->SelectAll();
    v.view->Paint(canvas, &rect);
    CHECK(v.view->SelectionSize() == v.view->FileDoc()->byte_length());
}

// Every match highlighted, regardless of case, over whole characters: the
// UTF-8 build compares as UTF-16, as find does
void engine_highlights_matches_regardless_of_case()
{
    EngineView   v(U"un \u00c9clair, deux \u00e9clairs");
    FakeCanvas   canvas;
    TextRect     rect    = {0, 0, 640, 480};
    tstring      pattern = tstr(U"\u00e9CLAIR");
    TextViewFind find    = {};
    size_t       marked  = 0;

    find.text      = pattern.c_str();
    find.length    = (uint32_t)pattern.size();
    find.matchcase = false;

    v.view->ShowMatches(&find, false);
    v.view->Paint(canvas, &rect);

    for (uint32_t bg : last_backgrounds)
        marked += bg == TV_RGB(255, 230, 128);

    CHECK(marked == 2 * tstr(U"\u00e9clair").size());
}

//
//	Syntax colouring: a comment begun on one line colours the next, which is
//	the last laid out. The language is chosen by the file's name.
//
void engine_colours_syntax_across_lines()
{
    EngineView  v(U"int a; /* one\ntwo */ b");
    FakeCanvas  canvas;
    TextRect    rect    = {0, 0, 640, 480};
    uint32_t    comment = TV_RGB(0, 128, 0);
    const char *c       = "# neatpad-syntax-v1\n"
                          "language C\n"
                          "files *.c *.h\n"
                          "context main\n"
                          "    \"/*\"  comment  enter block-comment\n"
                          "context block-comment  comment\n"
                          "    \"*/\"  comment  leave\n";
    const char *log     = "# neatpad-syntax-v1\n"
                          "language Log\n"
                          "files *.log\n"
                          "context main\n";
    const char *const definitions[] = { c, log };

    CHECK(v.view->ChooseSyntax(definitions, 2, "/var/log/server.LOG") == 1);
    CHECK(v.view->ChooseSyntax(definitions, 2, "notes.txt") == -1);
    CHECK(v.view->ChooseSyntax(definitions, 2, "src/main.c") == 0);

    v.view->Paint(canvas, &rect);

    CHECK(last_foregrounds.size() >= 8);
    CHECK(last_foregrounds[0] == comment); // t
    CHECK(last_foregrounds[5] == comment); // the / of */
    CHECK(last_foregrounds[7] != comment); // b
    CHECK(!last_bolds[0]);

    // a kind's style can be bold
    v.view->SetSyntaxStyle(SyntaxKind::Comment, comment, true, false);
    v.view->Paint(canvas, &rect);
    CHECK(last_bolds[0]);
    CHECK(!last_bolds[7]);

    // a definition with a mistake isn't used
    CHECK(!v.view->SetSyntax("# neatpad-syntax-v1\nlanguage C\n"));
    CHECK(v.view->SetSyntax(0));
    v.view->Paint(canvas, &rect);
    CHECK(last_foregrounds[0] != comment);
}

//
//	A rule 'at file-start' matches only on the document's first line, the
//	state a line starts in found from there: whether the last line laid out
//	is coloured as a comment
//
static bool last_line_in_front_matter(const char32_t *text)
{
    EngineView  v(text);
    FakeCanvas  canvas;
    TextRect    rect    = {0, 0, 640, 480};
    uint32_t    comment = TV_RGB(0, 128, 0);
    const char *md      = "# neatpad-syntax-v1\n"
                          "language Markdown\n"
                          "files *.md\n"
                          "context main\n"
                          "    \"---\"  at file-start  keyword  enter front\n"
                          "context front  comment\n"
                          "    \"---\"  at line-start  keyword  leave\n";

    CHECK(v.view->ChooseSyntax(&md, 1, "x.md") == 0);
    v.view->SetSyntaxStyle(SyntaxKind::Comment, comment, false, false);
    v.view->Paint(canvas, &rect);

    return !last_foregrounds.empty() && last_foregrounds[0] == comment;
}

void engine_colours_syntax_from_the_file_start()
{
    CHECK(last_line_in_front_matter(U"---\nx"));
    CHECK(!last_line_in_front_matter(U"---\nx\n---\nx"));
    CHECK(!last_line_in_front_matter(U"x\n---\nx"));
}

//
//	Whitespace marks: what painting a row with a style adds to it, on 16-pixel
//	rows of 8-pixel cells, a tab's width 4 cells
//
static size_t whitespace_marks(EngineView &v, uint32_t style, int row)
{
    FakeCanvas canvas;
    TextRect   rect = {0, row * 16, 640, row * 16 + 15};
    size_t     plain;

    v.view->SetStyle(TXS_MISMATCHEDWHITESPACE | TXS_SELECTEDWHITESPACE, 0);
    fills.clear();
    v.view->Paint(canvas, &rect);
    plain = fills.size();

    v.view->SetStyle(TXS_MISMATCHEDWHITESPACE | TXS_SELECTEDWHITESPACE, style);
    fills.clear();
    v.view->Paint(canvas, &rect);
    return fills.size() - plain;
}

//
//	Whitespace out of place, as the document indents (mostly), is marked: a
//	dot for a space, an arrow for a tab, each with a tint behind it; at a
//	line's end, but on the caret's line. Selected whitespace is marked too, with its own
//	style.
//
void engine_shows_whitespace()
{
    // indented with tabs: four spaces could be a tab, and a space ends the line
    EngineView tabs(U"\ta\n\tb\n    c \nd\n");

    CHECK(whitespace_marks(tabs, TXS_MISMATCHEDWHITESPACE, 0) == 0);
    CHECK(whitespace_marks(tabs, TXS_MISMATCHEDWHITESPACE, 2) == 4 * 2 + 2);

    // the first space (0 to 8) tinted, and the dot in its middle
    CHECK(fills.size() > 2 && fills[1].left == 0 && fills[1].right == 8 && fills[1].bottom == 16);
    CHECK(fills[2].left == 3 && fills[2].top == 7 && fills[2].right == 2);

    // the caret on the line: its end is being typed
    tabs.key(TVK_DOWN);
    tabs.key(TVK_DOWN);
    CHECK(whitespace_marks(tabs, TXS_MISMATCHEDWHITESPACE, 2) == 4 * 2);

    // indented with spaces: a tab tinted, and an arrow (a line and four squares)
    // across its first cell and a half
    EngineView spaces(U"  a\n  b\n\tc\n");

    CHECK(whitespace_marks(spaces, TXS_MISMATCHEDWHITESPACE, 0) == 0);
    CHECK(whitespace_marks(spaces, TXS_MISMATCHEDWHITESPACE, 2) == 1 + 5);
    CHECK(fills.size() > 2 && fills[1].right == 32 && fills[2].left == 2 && fills[2].right == 8 &&
          fills[2].bottom == 1);

    // selected, as selected whitespace is, without the tint, whatever the style
    spaces.key(TVK_DOWN);
    spaces.key(TVK_DOWN);
    spaces.key(TVK_END, TextViewHost::TVMOD_SHIFT);
    CHECK(whitespace_marks(spaces, TXS_MISMATCHEDWHITESPACE, 2) == 5);

    // as many lines indented each way: no indent is out of place, but the end of a line still is
    EngineView either(U"\ta\n    b \n");

    CHECK(whitespace_marks(either, TXS_MISMATCHEDWHITESPACE, 1) == 2);

    // selected: the space marked, the line ending not
    EngineView selected(U"a b\n");

    CHECK(whitespace_marks(selected, TXS_SELECTEDWHITESPACE, 0) == 0);
    selected.key(TVK_END, TextViewHost::TVMOD_SHIFT);
    CHECK(whitespace_marks(selected, TXS_SELECTEDWHITESPACE, 0) == 1);
    CHECK(whitespace_marks(selected, 0, 0) == 0);
}

//
//	Matching brackets: the caret's bracket and its pair, across lines, not
//	counting those in comments; painted bold in the bracket colour; and Ctrl+B
//	goes from one to the other and back
//
void engine_matches_brackets()
{
    EngineView         v(U"f(a[1], /* ) */\n b)");
    FakeCanvas         canvas;
    TextRect           rect = {0, 0, 640, 480};
    TextViewCursorInfo info;
    const char        *c    = "# neatpad-syntax-v1\n"
                              "language C\n"
                              "files *.c\n"
                              "context main\n"
                              "    \"/*\"  comment  enter block-comment\n"
                              "context block-comment  comment\n"
                              "    \"*/\"  comment  leave\n";

    CHECK(v.view->ChooseSyntax(&c, 1, "x.c") == 0);

    // before the ( : its ) is on the next line, past the one in the comment;
    // found to jump to though it isn't shown
    v.key(TVK_RIGHT);
    CHECK(v.view->JumpToBracket());
    v.view->FillCursorInfo(&info);
    CHECK(info.nColumnNo == 3);
    v.view->Paint(canvas, &rect);
    CHECK(last_bolds.size() >= 3 && !last_bolds[2]);

    // shown: the ) is painted bold in the bracket colour, on the last line laid out
    v.view->SetStyle(TXS_MATCHBRACKETS, TXS_MATCHBRACKETS);
    v.key(TVK_LEFT);
    v.key(TVK_RIGHT);
    v.view->Paint(canvas, &rect);
    CHECK(last_bolds.size() >= 3 && last_bolds[2] && !last_bolds[1]);
    CHECK(last_backgrounds[2] == TV_RGB(0xe0, 0xe0, 0xe0));

    // and back, before the (
    CHECK(v.view->JumpToBracket());
    v.view->FillCursorInfo(&info);
    CHECK(info.nColumnNo == 1);

    // the [ after the caret... and the ) in the comment, which has no pair
    v.key(TVK_RIGHT);
    v.key(TVK_RIGHT);
    CHECK(v.view->JumpToBracket());
    v.view->FillCursorInfo(&info);
    CHECK(info.nColumnNo == 6);

    for (int i = 0; i < 6; i++)
        v.key(TVK_RIGHT);

    CHECK(!v.view->JumpToBracket());
}

//
//	Toggle Comment: the caret's line, or the lines the selection is on, by the
//	language's marker, as one undo step; nothing for plain text
//
void engine_toggles_comments()
{
    EngineView         v(U"int a;\n  b();\nc;\n");
    TextViewCursorInfo info;
    const char        *c = "# neatpad-syntax-v1\n"
                           "language C\n"
                           "files *.c\n"
                           "comment \"//\"\n"
                           "context main\n";

    CHECK(!v.view->Format(TVF_TOGGLECOMMENT));

    // the caret's line, the caret moving along with the text
    CHECK(v.view->ChooseSyntax(&c, 1, "x.c") == 0);
    v.key(TVK_RIGHT);
    CHECK(v.view->Format(TVF_TOGGLECOMMENT));
    CHECK(v.text() == TSTR("// int a;\n  b();\nc;\n"));
    v.view->FillCursorInfo(&info);
    CHECK(info.nColumnNo == 4);

    // the first two lines selected, to the next line's start: both commented,
    // the first again, as the second wasn't
    v.key(TVK_HOME);
    v.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    v.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    CHECK(v.view->Format(TVF_TOGGLECOMMENT));
    CHECK(v.text() == TSTR("// // int a;\n//   b();\nc;\n"));

    // one undo step each
    CHECK(v.view->Undo());
    CHECK(v.text() == TSTR("// int a;\n  b();\nc;\n"));
    CHECK(v.view->Undo());
    CHECK(v.text() == TSTR("int a;\n  b();\nc;\n"));
}

// A line commented beside a comment lines up with it
void engine_comments_in_line_with_comments_nearby()
{
    EngineView  v(U"    // foo();\n        bar();\n");
    const char *c = "# neatpad-syntax-v1\n"
                    "language C\n"
                    "files *.c\n"
                    "comment \"//\"\n"
                    "context main\n";

    CHECK(v.view->ChooseSyntax(&c, 1, "x.c") == 0);
    v.key(TVK_DOWN);
    CHECK(v.view->Format(TVF_TOGGLECOMMENT));
    CHECK(v.text() == TSTR("    // foo();\n    //     bar();\n"));

    // a block uncommented and commented again goes back as it was
    EngineView w(U"//\n//    a\n//    b\n//\n");

    CHECK(w.view->ChooseSyntax(&c, 1, "x.c") == 0);
    w.key(TVK_DOWN);
    w.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    w.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    CHECK(w.view->Format(TVF_TOGGLECOMMENT));
    CHECK(w.text() == TSTR("//\n   a\n   b\n//\n"));
    CHECK(w.view->Format(TVF_TOGGLECOMMENT));
    CHECK(w.text() == TSTR("//\n//    a\n//    b\n//\n"));
}

//
//	Align: the selected lines, in a language with separators, the caret going
//	on to each column of the last line in turn, and the column it's on moved
//	a tab stop either way
//
void engine_aligns_lines()
{
    EngineView         v(U"int a = 1;\nlong bbbb = 2; // x\n\nint c;\n");
    TextViewCursorInfo info;
    const char        *c = "# neatpad-syntax-v1\n"
                           "language C\n"
                           "files *.c\n"
                           "comment \"//\"\n"
                           "align \"=\"\n"
                           "context main\n"
                           "    \"//\" comment enter line-comment\n"
                           "context line-comment comment end-of-line\n";
    const char        *plain = "# neatpad-syntax-v1\n"
                               "language Plain\n"
                               "files *.txt\n"
                               "context main\n";

    // the first two lines selected; nothing without a language that aligns
    v.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    v.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    CHECK(!v.view->CanFormat(TVF_ALIGN) && !v.view->Format(TVF_ALIGN));
    CHECK(v.view->ChooseSyntax(&plain, 1, "x.txt") == 0);
    CHECK(!v.view->Format(TVF_ALIGN));

    // lined up, the caret on to the last line's name
    CHECK(v.view->ChooseSyntax(&c, 1, "x.c") == 0);
    CHECK(v.view->CanFormat(TVF_ALIGN));
    CHECK(v.view->Format(TVF_ALIGN));
    CHECK(v.text() == TSTR("int  a    = 1;\nlong bbbb = 2; // x\n\nint c;\n"));
    v.view->FillCursorInfo(&info);
    CHECK(info.nLineNo == 1 && info.nColumnNo == 5);
    CHECK(v.view->SelectionSize() > 0);

    // on to the '=', which goes a tab stop further, the comment with it, and back
    CHECK(v.view->Format(TVF_ALIGN));
    v.view->FillCursorInfo(&info);
    CHECK(info.nColumnNo == 10);
    CHECK(v.view->Format(TVF_ALIGNRIGHT));
    CHECK(v.text() == TSTR("int  a      = 1;\nlong bbbb   = 2; // x\n\nint c;\n"));
    v.view->FillCursorInfo(&info);
    CHECK(info.nColumnNo == 12);
    CHECK(v.view->Format(TVF_ALIGNLEFT));
    CHECK(v.text() == TSTR("int  a    = 1;\nlong bbbb = 2; // x\n\nint c;\n"));

    // on to the comment, then round to the name, the lines still selected
    CHECK(v.view->Format(TVF_ALIGN));
    v.view->FillCursorInfo(&info);
    CHECK(info.nColumnNo == 15);
    CHECK(v.view->Format(TVF_ALIGN));
    v.view->FillCursorInfo(&info);
    CHECK(info.nLineNo == 1 && info.nColumnNo == 5);
    CHECK(v.view->CanFormat(TVF_ALIGN));

    // nothing without a selection
    v.key(TVK_HOME);
    CHECK(!v.view->CanFormat(TVF_ALIGN) && !v.view->Format(TVF_ALIGN));
}

//
//	Tidy Whitespace: the selected lines' whitespace as the file has it
//
void engine_tidies_whitespace()
{
    EngineView v(U"\ta\n\tb\n    c \n");

    // nothing without a selection
    CHECK(!v.view->CanFormat(TVF_TIDYWHITESPACE) && !v.view->Format(TVF_TIDYWHITESPACE));

    // indented with tabs, as the file mostly is, and no space at the end
    v.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    v.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    v.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    CHECK(v.view->CanFormat(TVF_TIDYWHITESPACE));
    CHECK(v.view->Format(TVF_TIDYWHITESPACE));
    CHECK(v.text() == TSTR("\ta\n\tb\n\tc\n"));

    // as it is already: nothing to do
    CHECK(!v.view->Format(TVF_TIDYWHITESPACE));
}

//
//	Tab indents as the file does, whatever the setting, and as the setting
//	says only where the file has no rule; Backspace takes spaces it put in
//	back out to a tab stop
//
void engine_tab_follows_the_files_indent()
{
    EngineView spaces(U"    a\n    b\n");

    spaces.key(TVK_END);
    spaces.view->OnChar('\t', 0);
    CHECK(spaces.text() == TSTR("    a   \n    b\n"));

    EngineView tabs(U"\ta\n\tb\n");

    tabs.view->SetStyle(TXS_INSERTSPACES, TXS_INSERTSPACES);
    tabs.view->OnChar('\t', 0);
    CHECK(tabs.text() == TSTR("\t\ta\n\tb\n"));

    EngineView neither(U"a\n");

    neither.view->SetStyle(TXS_INSERTSPACES, TXS_INSERTSPACES);
    neither.view->OnChar('\t', 0);
    CHECK(neither.text() == TSTR("    a\n"));

    // Backspace in an indent of spaces goes back to the tab stop before (after
    // a tab, the tab's own), and a character at a time after the indent
    EngineView back(U"      a  b\n\t  c\n");

    back.key(TVK_RIGHT);
    back.key(TVK_RIGHT);
    back.key(TVK_RIGHT);
    back.key(TVK_RIGHT);
    back.key(TVK_RIGHT);
    back.key(TVK_RIGHT);
    back.key(TVK_BACK);
    CHECK(back.text() == TSTR("    a  b\n\t  c\n"));
    back.key(TVK_BACK);
    CHECK(back.text() == TSTR("a  b\n\t  c\n"));
    back.key(TVK_END);
    back.key(TVK_LEFT);
    back.key(TVK_BACK);
    CHECK(back.text() == TSTR("a b\n\t  c\n"));
    back.key(TVK_DOWN);
    back.key(TVK_HOME);
    back.key(TVK_RIGHT);
    back.key(TVK_RIGHT);
    back.key(TVK_RIGHT);
    back.key(TVK_BACK);
    CHECK(back.text() == TSTR("a b\n\tc\n"));
}

//
//	Tab over several lines indents them, and Shift+Tab outdents them, or the
//	caret's line; Tab within a line still types a tab
//
void engine_tab_indents_lines()
{
    EngineView         v(U"a\n b\nc\n"); // too little indent to say how the file indents
    TextViewCursorInfo info;

    // the first two lines selected
    v.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    v.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    v.view->OnChar('\t', 0);
    CHECK(v.text() == TSTR("\ta\n\t b\nc\n"));

    v.host.modifiers = TextViewHost::TVMOD_SHIFT;
    v.view->OnChar('\t', 0);
    v.view->OnChar('\t', 0);
    v.host.modifiers = 0;
    CHECK(v.text() == TSTR("a\nb\nc\n"));

    // the caret's line: the caret moving with its text
    v.key(TVK_HOME, TextViewHost::TVMOD_CTRL);
    v.key(TVK_DOWN);
    v.key(TVK_RIGHT);
    v.view->SetStyle(TXS_INSERTSPACES, TXS_INSERTSPACES);
    CHECK(v.view->Format(TVF_INDENT));
    CHECK(v.text() == TSTR("a\n    b\nc\n"));
    v.view->FillCursorInfo(&info);
    CHECK(info.nColumnNo == 5);

    // Tab with nothing selected types as before: spaces to the next tab stop
    v.view->OnChar('\t', 0);
    CHECK(v.text() == TSTR("a\n    b   \nc\n"));
}

//
//	Moving lines up and down with the caret or the selection on them, never
//	past the empty line after the last line break; duplicating them, the caret
//	going onto the copy
//
void engine_moves_and_duplicates_lines()
{
    EngineView         v(U"a\nb\nc\n");
    TextViewCursorInfo info;

    // the caret on b, its column kept
    v.key(TVK_DOWN);
    v.key(TVK_RIGHT);
    CHECK(v.view->Format(TVF_MOVEUP));
    CHECK(v.text() == TSTR("b\na\nc\n"));
    CHECK(!v.view->Format(TVF_MOVEUP));

    CHECK(v.view->Format(TVF_MOVEDOWN));
    CHECK(v.view->Format(TVF_MOVEDOWN));
    CHECK(v.text() == TSTR("a\nc\nb\n"));
    CHECK(!v.view->Format(TVF_MOVEDOWN));
    v.view->FillCursorInfo(&info);
    CHECK(info.nLineNo == 2 && info.nColumnNo == 1);

    // the first two lines selected move together, and stay selected, so
    // they're what's duplicated
    v.key(TVK_HOME, TextViewHost::TVMOD_CTRL);
    v.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    v.key(TVK_DOWN, TextViewHost::TVMOD_SHIFT);
    CHECK(v.view->Format(TVF_MOVEDOWN));
    CHECK(v.text() == TSTR("b\na\nc\n"));
    CHECK(v.view->Format(TVF_DUPLICATE));
    CHECK(v.text() == TSTR("b\na\nc\na\nc\n"));
    v.view->FillCursorInfo(&info);
    CHECK(info.nLineNo == 5 && info.nColumnNo == 0);

    // each an undo step
    CHECK(v.view->Undo());
    CHECK(v.text() == TSTR("b\na\nc\n"));
}

//
//	Cut and copy with nothing selected take the caret's line, as whole lines,
//	which paste above the caret's line, the caret staying with its text
//
void engine_cuts_copies_and_pastes_lines()
{
    EngineView         v(U"one\ntwo\nthree");
    TextViewCursorInfo info;

    // copy two, paste it above three
    v.key(TVK_DOWN);
    v.key(TVK_RIGHT);
    CHECK(v.view->OnCopy());
    CHECK(v.host.clipboard == TSTR("two\n") && v.host.clipboardLines);
    v.key(TVK_DOWN);
    CHECK(v.view->OnPaste());
    CHECK(v.text() == TSTR("one\ntwo\ntwo\nthree"));
    v.view->FillCursorInfo(&info);
    CHECK(info.nLineNo == 3 && info.nColumnNo == 1);

    // cut the last line, without a line break: it goes with the one before it,
    // and copies with one
    CHECK(v.view->OnCut());
    CHECK(v.text() == TSTR("one\ntwo\ntwo"));
    CHECK(v.host.clipboard == TSTR("three\n"));

    // pasted above the first line
    v.key(TVK_HOME, TextViewHost::TVMOD_CTRL);
    CHECK(v.view->OnPaste());
    CHECK(v.text() == TSTR("three\none\ntwo\ntwo"));

    // text that isn't lines pastes at the caret, as ever
    v.host.clipboardLines = false;
    CHECK(v.view->OnPaste());
    CHECK(v.text() == TSTR("three\nthree\none\ntwo\ntwo"));
}

// Unsaved edits saved as recovery state, and restored into a new view: the
// text, the file it's for, and the caret
//
//	A followed file is indexed as it opens, and its index takes in what's
//	appended, so the lines at its end have their numbers
//
void engine_indexes_a_followed_file()
{
    FakeHost          host;
    TextView         *view = new TextView(&host);
    seqfilechar       path[TEST_PATH_MAX];
    std::string       text;
    TextViewIndexInfo info;
    FILE             *fp;

    // longer than the part indexed as a file opens
    for (int i = 0; i < 600000; i++)
        text += "a log line\n";

    view->OnSize(0, 640, 480);
    CHECK(write_temp_file(text.data(), text.size(), path));
    CHECK(view->TailFile(path));

    view->FillIndexInfo(&info);
    CHECK(info.fIndexing);

    for (int i = 0; i < 10000 && info.nPercent < 100; i++)
    {
        view->OnTimer(INDEX_TIMER);
        view->FillIndexInfo(&info);
    }

    CHECK(info.nPercent == 100);
    CHECK(info.nLineCount == 600001);

    // appended lines are indexed too
    fp = open_file(path, "ab");
    CHECK(fp != 0);
    fputs("one more\nand another\n", fp);
    fclose(fp);

    CHECK(view->UpdateTail());
    view->FillIndexInfo(&info);
    CHECK(info.nPercent == 100);
    CHECK(info.nLineCount == 600003);

    delete view;
    delete_file(path);
}

//	A followed file, filtered: the caret stays at the end of the lines found,
//	while the filter is still finding them and as more are appended
void engine_follows_the_end_of_a_filtered_file()
{
    FakeHost     host;
    TextView    *view = new TextView(&host);
    seqfilechar  path[TEST_PATH_MAX];
    std::string  text;
    tstring      pattern = tstr(U"ERROR");
    TextViewFind find    = {};
    size_w       line    = 0;
    FILE        *fp;

    // long enough for the filter to take more than one slice
    for (int i = 0; i < 600000; i++)
        text += "2026-11-17 06:00:00 ERROR [exec-1] Pool: Timeout waiting for a connection\n";

    find.text      = pattern.c_str();
    find.length    = (uint32_t)pattern.size();
    find.matchcase = true;

    view->OnSize(0, 640, 480);
    CHECK(write_temp_file(text.data(), text.size(), path));
    view->ShowMatches(&find, true);
    CHECK(view->TailFile(path));

    for (int i = 0; i < 100000; i++)
        view->OnTimer(FILTER_TIMER);

    CHECK(view->CursorLine(&line) == TDR_OK);
    CHECK(line == 600000);
    CHECK(view->SelectionSize() == 0);

    fp = open_file(path, "ab");
    CHECK(fp != 0);
    fputs("2026-11-17 06:00:01 ERROR [exec-2] one more\n", fp);
    fclose(fp);

    CHECK(view->UpdateTail());

    for (int i = 0; i < 100; i++)
        view->OnTimer(FILTER_TIMER);

    CHECK(view->CursorLine(&line) == TDR_OK);
    CHECK(line == 600001);

    // the filter ended and started again, the caret still at the end
    for (int i = 0; i < 10000; i++)
        view->OnTimer(INDEX_TIMER);

    view->ShowMatches(0, false);
    CHECK(view->CursorLine(&line) == TDR_OK);
    CHECK(line == 600001);
    CHECK(view->SelectionSize() == 0);

    view->ShowMatches(&find, true);

    for (int i = 0; i < 100000; i++)
        view->OnTimer(FILTER_TIMER);

    CHECK(view->CursorLine(&line) == TDR_OK);
    CHECK(line == 600001);

    delete view;
    delete_file(path);
}

//	Filtering keeps the caret's place: at the first line shown from its line on,
//	once the filter has found it, rather than at the top
void engine_filter_keeps_the_caret_place()
{
    FakeHost     host;
    TextView    *view = new TextView(&host);
    seqfilechar  path[TEST_PATH_MAX];
    std::string  text;
    tstring      pattern = tstr(U"ERROR");
    TextViewFind find    = {};
    size_w       line    = 0;

    // every tenth line matches; long enough to take more than one slice
    for (int i = 0; i < 600000; i++)
        text += "a line of the log, number " + std::to_string(i) + (i % 10 == 0 ? " ERROR\n" : "\n");

    find.text      = pattern.c_str();
    find.length    = (uint32_t)pattern.size();
    find.matchcase = true;

    view->OnSize(0, 640, 480);
    CHECK(write_temp_file(text.data(), text.size(), path));
    CHECK(view->OpenFile(path, -1, false));
    view->SetFilterContext(0);

    for (int i = 0; i < 10000; i++)
        view->OnTimer(INDEX_TIMER);

    CHECK(view->GotoLine(300005, true) == TDR_OK);
    view->ShowMatches(&find, true);

    for (int i = 0; i < 100000; i++)
        view->OnTimer(FILTER_TIMER);

    // the match on line 300010 is the 30001st shown
    CHECK(view->CursorLine(&line) == TDR_OK);
    CHECK(line == 30001);

    // typed a character at a time, each filter starting before the last has
    // found the place: the place is still kept
    view->ShowMatches(0, false);
    CHECK(view->GotoLine(300005, true) == TDR_OK);

    for (size_t length = 1; length <= pattern.size(); length++)
    {
        find.length = (uint32_t)length;
        view->ShowMatches(&find, true);
    }

    for (int i = 0; i < 100000; i++)
        view->OnTimer(FILTER_TIMER);

    CHECK(view->CursorLine(&line) == TDR_OK);
    CHECK(line == 30001);

    delete view;
    delete_file(path);
}

void engine_restores_its_recovery_state()
{
    EngineView                     v(U"one two");
    std::filesystem::path          dir = std::filesystem::temp_directory_path() / "neatpad-recovery-test";
    std::basic_string<seqfilechar> store;
    TextViewRecovery               state = {};
    tstring                        edit  = tstr(U" \u00e9");

    std::filesystem::remove_all(dir);
    CHECK(std::filesystem::create_directory(dir));
    store = dir.native();

    v.key(TVK_END);
    v.view->OnText(edit.c_str(), (uint32_t)edit.size());

    state.directory = store.c_str();
    state.filename  = v.path;
    CHECK(v.view->SaveState(&state));

    {
        FakeHost         host;
        TextView         restored(&host);
        TextViewRecovery loaded = {};

        restored.OnSize(0, 640, 480);
        loaded.directory = store.c_str();
        CHECK(restored.LoadState(&loaded));
        CHECK(loaded.filename == v.path);
        CHECK(restored.FileDoc()->modified());
        CHECK(restored.CursorColumn() == tstr(U"one two \u00e9").size());

        std::vector<tchar_t> buf(64);
        TextDocument        *doc    = restored.FileDoc();
        TextReader           reader = doc->text_from_range(TextPos(0), TextPos(doc->byte_length()));

        CHECK(tstring(buf.data(), reader.read(buf.data(), (uint32_t)buf.size())) == tstr(U"one two \u00e9"));
    }

    std::filesystem::remove_all(dir);
}

const test_case tests[] =
{
    { "engine_arrows_step_over_whole_characters", engine_arrows_step_over_whole_characters },
    { "engine_word_moves_stop_between_characters", engine_word_moves_stop_between_characters },
    { "engine_deletes_whole_characters", engine_deletes_whole_characters },
    { "engine_selects_and_copies_whole_characters", engine_selects_and_copies_whole_characters },
    { "engine_overwrites_a_character_with_a_character", engine_overwrites_a_character_with_a_character },
    { "engine_indexes_a_followed_file", engine_indexes_a_followed_file },
    { "engine_follows_the_end_of_a_filtered_file", engine_follows_the_end_of_a_filtered_file },
    { "engine_filter_keeps_the_caret_place", engine_filter_keeps_the_caret_place },
    { "engine_tab_spaces_count_characters", engine_tab_spaces_count_characters },
    { "engine_types_and_tells_its_host", engine_types_and_tells_its_host },
    { "engine_types_into_a_new_view", engine_types_into_a_new_view },
    { "engine_paints_every_line", engine_paints_every_line },
    { "engine_restores_its_recovery_state", engine_restores_its_recovery_state },
    { "engine_highlights_matches_regardless_of_case", engine_highlights_matches_regardless_of_case },
    { "engine_colours_syntax_across_lines", engine_colours_syntax_across_lines },
    { "engine_colours_syntax_from_the_file_start", engine_colours_syntax_from_the_file_start },
    { "engine_shows_whitespace", engine_shows_whitespace },
    { "engine_matches_brackets", engine_matches_brackets },
    { "engine_toggles_comments", engine_toggles_comments },
    { "engine_comments_in_line_with_comments_nearby", engine_comments_in_line_with_comments_nearby },
    { "engine_aligns_lines", engine_aligns_lines },
    { "engine_tidies_whitespace", engine_tidies_whitespace },
    { "engine_tab_follows_the_files_indent", engine_tab_follows_the_files_indent },
    { "engine_tab_indents_lines", engine_tab_indents_lines },
    { "engine_moves_and_duplicates_lines", engine_moves_and_duplicates_lines },
    { "engine_cuts_copies_and_pastes_lines", engine_cuts_copies_and_pastes_lines },
};
}

const test_group engine_tests = { "engine", tests, sizeof(tests) / sizeof(tests[0]) };
