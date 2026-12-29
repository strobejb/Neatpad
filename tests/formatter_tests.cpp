// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	Formatter tests: TextFormatter's edits on lines of text, on their own, and
//	the comment markers the syntax definitions give it
//
#include "tests.h"
#include "../src/TextView/TextFormatter.h"

namespace
{
TextFormatOptions line_comment(const char *marker)
{
    TextFormatOptions options;

    options.commentLine = marker;
    return options;
}

// The lines toggled, or "-" where there was nothing to do
tstring toggled(const TextFormatOptions &options, const char32_t *lines)
{
    TextFormatter       formatter(options);
    TextFormatter::Text result;

    if (!formatter.ToggleComment(tstr(lines), &result))
        return TSTR("-");

    return result;
}

void formatter_comments_lines_at_their_least_indent()
{
    TextFormatOptions c = line_comment("//");

    CHECK(toggled(c, U"int a;\n") == TSTR("// int a;\n"));
    CHECK(toggled(c, U"    if (a)\n        b();\n") == TSTR("    // if (a)\n    //     b();\n"));

    // blank lines stay as they are, and the line breaks as they were
    CHECK(toggled(c, U"a\r\n\r\n  b") == TSTR("// a\r\n\r\n//   b"));

    // in UTF-8 and UTF-16 alike
    CHECK(toggled(c, U"caf\u00e9\n") == tstr(U"// caf\u00e9\n"));
}

// The lines toggled beside a line above and below
tstring toggled_near(const char32_t *above, const char32_t *lines, const char32_t *below)
{
    TextFormatter       formatter(line_comment("//"));
    TextFormatter::Text result;

    formatter.ToggleComment(tstr(lines), &result, tstr(above), tstr(below));
    return result;
}

void formatter_comments_in_line_with_comments_nearby()
{
    // the comment above's column, rather than the line's own indent
    CHECK(toggled_near(U"    // foo();\n", U"        bar();\n", U"") == TSTR("    //     bar();\n"));

    // or the one below's
    CHECK(toggled_near(U"x\n", U"        bar();\n", U"  // baz\n") == TSTR("  //       bar();\n"));

    // not where it would cut into the text, nor beside lines that aren't comments
    CHECK(toggled_near(U"        // foo();\n", U"    bar();\n", U"") == TSTR("    // bar();\n"));
    CHECK(toggled_near(U"  foo();\n", U"    bar();\n", U"") == TSTR("    // bar();\n"));
    CHECK(toggled_near(U"\t// foo();\n", U"    bar();\n", U"") == TSTR("    // bar();\n"));
}

void formatter_uncomments_only_when_every_line_is_commented()
{
    TextFormatOptions c = line_comment("//");

    CHECK(toggled(c, U"    // if (a)\n    //     b();\n") == TSTR("    if (a)\n        b();\n"));
    CHECK(toggled(c, U"//a\n") == TSTR("a\n"));

    // one line not commented: all are commented again
    CHECK(toggled(c, U"// a\nb\n") == TSTR("// // a\n// b\n"));

    // and back
    CHECK(toggled(c, U"// // a\n// b\n") == TSTR("// a\nb\n"));
}

void formatter_comments_blocks_a_line_at_a_time()
{
    TextFormatOptions css;

    css.commentStart = "/*";
    css.commentEnd   = "*/";

    CHECK(toggled(css, U"  a: b;\n  c: d;  \n") == TSTR("  /* a: b; */\n  /* c: d; */  \n"));
    CHECK(toggled(css, U"  /* a: b; */\n  /* c: d; */  \n") == TSTR("  a: b;\n  c: d;\n"));
}

void formatter_does_nothing_without_a_comment_or_text()
{
    CHECK(toggled(TextFormatOptions(), U"a\n") == TSTR("-"));
    CHECK(toggled(line_comment("#"), U"  \n\n") == TSTR("-"));
    CHECK(toggled(line_comment("#"), U"") == TSTR("-"));
}

// The lines indented or outdented, or "-" where there was nothing to do
tstring dented(bool spaces, bool in, const char32_t *lines)
{
    TextFormatOptions   options;
    TextFormatter::Text result;

    options.tabWidth     = 4;
    options.insertSpaces = spaces;

    TextFormatter formatter(options);

    if (!(in ? formatter.Indent(tstr(lines), &result) : formatter.Outdent(tstr(lines), &result)))
        return TSTR("-");

    return result;
}

void formatter_indents_by_a_tab_or_spaces()
{
    CHECK(dented(false, true, U"a\n\n  b\r\n") == TSTR("\ta\n\n\t  b\r\n"));
    CHECK(dented(true, true, U"a\n  b") == TSTR("    a\n      b"));
    CHECK(dented(true, true, U"\n  \n") == TSTR("-"));
}

void formatter_outdents_a_tab_or_a_tabs_width_of_spaces()
{
    CHECK(dented(false, false, U"\t\ta\n      b\n  c\nd\n") == TSTR("\ta\n  b\nc\nd\n"));
    CHECK(dented(true, false, U"a\nb\n") == TSTR("-"));
}

void formatter_moves_and_duplicates_lines()
{
    TextFormatOptions   options;
    TextFormatter::Text result;

    options.lineBreak = "\n";

    TextFormatter formatter(options);

    // the lines move; the line breaks stay where they were
    CHECK(formatter.MoveUp(tstr(U"above\na\r\nb"), &result));
    CHECK(result == TSTR("a\nb\r\nabove"));
    CHECK(formatter.MoveDown(tstr(U"a\nb\nbelow\n"), &result));
    CHECK(result == TSTR("below\na\nb\n"));
    CHECK(!formatter.MoveUp(tstr(U"a\n"), &result));

    // a copy below, a last line given a line break first
    CHECK(formatter.Duplicate(tstr(U"a\nb\n"), &result));
    CHECK(result == TSTR("a\nb\na\nb\n"));
    CHECK(formatter.Duplicate(tstr(U"x"), &result));
    CHECK(result == TSTR("x\nx"));
}

// The kind of each unit of text, as a language with this line comment, block
// comments as /* */ and strings as "..." colours it: what Align is given
std::vector<SyntaxKind> kinds_of(const tstring &text, const char *marker)
{
    std::vector<SyntaxKind> kinds(text.size(), SyntaxKind::Plain);
    tstring                 line(marker, marker + strlen(marker));
    enum
    {
        CODE,
        STRING,
        LINE,
        BLOCK
    } state = CODE;

    for (size_t i = 0; i < text.size(); i++)
    {
        if (text[i] == '\n')
        {
            if (state != BLOCK)
                state = CODE;

            continue;
        }

        if (state == CODE && !line.empty() && text.compare(i, line.size(), line) == 0)
        {
            state = LINE;
        }
        else if (state == CODE && text.compare(i, 2, TSTR("/*")) == 0)
        {
            state = BLOCK;
        }
        else if (state == BLOCK && text.compare(i, 2, TSTR("*/")) == 0)
        {
            kinds[i]     = SyntaxKind::Comment;
            kinds[i + 1] = SyntaxKind::Comment;
            state        = CODE;
            i++;
            continue;
        }
        else if (text[i] == '"' && (state == CODE || state == STRING))
        {
            kinds[i] = SyntaxKind::String;
            state    = state == CODE ? STRING : CODE;
            continue;
        }

        if (state == LINE || state == BLOCK)
            kinds[i] = SyntaxKind::Comment;
        else if (state == STRING)
            kinds[i] = SyntaxKind::String;
    }

    return kinds;
}

// The lines lined up by the separators, or "-" where there was nothing to do
tstring aligned(const char *marker, const char32_t *lines, std::vector<std::string> separators = {"="})
{
    TextFormatOptions   options = line_comment(marker);
    tstring             text    = tstr(lines);
    TextFormatter::Text result;

    options.align = separators;

    TextFormatter formatter(options);

    if (!formatter.Align(text, kinds_of(text, marker), &result))
        return TSTR("-");

    return result;
}

void formatter_aligns_names_equals_and_comments()
{
    CHECK(aligned("//", U"int a = 4; // x\nlong bbbb = 234; // y\n") ==
          TSTR("int  a    = 4;   // x\nlong bbbb = 234; // y\n"));

    // a name's punctuation hangs in front of it, and what comes before it can
    // be more than one word
    CHECK(aligned("//", U"int *p = 0;\nlong bbbb = 1;\nunsigned int c = 1;\n") ==
          TSTR("int         *p    = 0;\nlong         bbbb = 1;\nunsigned int c    = 1;\n"));

    // a gap made wider on one line widens the others to it
    CHECK(aligned("//", U"int     count = 0;      // x\nlong bbbb = 234; // y\n") ==
          TSTR("int     count = 0;      // x\nlong    bbbb  = 234;    // y\n"));

    // a function's name, its parameters after it; a call has no name
    CHECK(aligned("//", U"int32_t SetSpacing(int nAbove, int nBelow);\nint *Colour(uint32_t idx);\n") ==
          TSTR("int32_t SetSpacing(int nAbove, int nBelow);\nint    *Colour(uint32_t idx);\n"));
    CHECK(aligned("//", U"foo(a, b); // x\nint n = f(a, b); // y\n") ==
          TSTR("foo(a, b);       // x\nint n = f(a, b); // y\n"));

    // a '=' in brackets isn't one, and a line inside brackets the line before
    // left open goes on from it, as it is
    CHECK(aligned("//", U"void Paint(int x);\nuint32_t Diff(int a = 0,\n                   int columns = 1);\nbool Joins();\n") ==
          TSTR("void     Paint(int x);\nuint32_t Diff(int a = 0,\n                   int columns = 1);\nbool     Joins();\n"));

    // aligned already, it stays as it is
    CHECK(aligned("//", U"int *p = 0;\nlong b = 1;\n") == TSTR("int *p = 0;\nlong b = 1;\n"));

    // == isn't a '=', nor is one in quotes, nor a comment's marker
    CHECK(aligned("//", U"bool same = a == b;\nint n = 1;\n") == TSTR("bool same = a == b;\nint  n    = 1;\n"));
    CHECK(aligned("//", U"char *s = \"=//\"; // x\nint n = 1; // y\n") ==
          TSTR("char *s = \"=//\"; // x\nint   n = 1;     // y\n"));

    // any comment the language has, not only the one Toggle Comment puts in
    CHECK(aligned("//", U"int a = 1; /* x */\nlong bbbb = 2; // y\n") ==
          TSTR("int  a    = 1; /* x */\nlong bbbb = 2; // y\n"));
}

void formatter_aligns_by_the_languages_separators()
{
    // the first of them in a line, its start lined up
    CHECK(aligned("#", U"CC := gcc\nCFLAGS += -O2\nX ?= 1\n", {":=", "?=", "+=", "="}) ==
          TSTR("CC     := gcc\nCFLAGS += -O2\nX      ?= 1\n"));

    // not doubled, as : is in ::
    CHECK(aligned("#", U"x::y: 1\nzz: 2\n", {":"}) == TSTR("x::y : 1\nzz   : 2\n"));

    // one with a space after it keeps to the word before it, and what follows
    // it lines up: not where there's no space after it, nor in strings
    CHECK(aligned("", U"color: red;\nbackground-color: blue;\na:hover {\n", {": "}) ==
          TSTR("color:            red;\nbackground-color: blue;\na:hover {\n"));
    CHECK(aligned("", U"\"a b\": 1,\n\"cc\": 2,\n", {": "}) == TSTR("\"a b\": 1,\n\"cc\":  2,\n"));
}

void formatter_aligns_only_what_lines_have()
{
    // no names here, a word alone before the '='; and one line has no comment
    CHECK(aligned("#", U"a = 1 # x\nbbb = 22 # y\ncc = 3\n") == TSTR("a   = 1  # x\nbbb = 22 # y\ncc  = 3\n"));

    // blank lines and lines of only a comment stay as they are
    CHECK(aligned("//", U"// a\nint a = 1;\n\n  \nlong b = 2;\n") ==
          TSTR("// a\nint  a = 1;\n\n  \nlong b = 2;\n"));
    CHECK(aligned("//", U"\n  // a\n") == TSTR("-"));

    // widths in characters, a tab to its tab stop
    CHECK(aligned("//", U"\tint a = 1;\n\tlong b = 2;\n") == TSTR("\tint  a = 1;\n\tlong b = 2;\n"));
    CHECK(aligned("//", U"int caf\u00e9 = 1; // x\nint b = 2; // y") ==
          tstr(U"int caf\u00e9 = 1; // x\nint b    = 2; // y"));
}

// A column moved a tab stop and the lines lined up
tstring shifted(const char32_t *lines, int column, int shift)
{
    TextFormatOptions   options = line_comment("//");
    tstring             text    = tstr(lines);
    TextFormatter::Text result;

    options.align = {"="};

    TextFormatter formatter(options);

    formatter.Align(text, kinds_of(text, "//"), &result, column, shift);
    return result;
}

void formatter_moves_an_aligned_column()
{
    // a tab stop further, taking the '=' along
    CHECK(shifted(U"int a = 1;\nlong bbbb = 2;\n", TextFormatter::ALIGN_NAME, 1) ==
          TSTR("int     a    = 1;\nlong    bbbb = 2;\n"));

    // a function's parameters: with their names, set apart a tab stop past the
    // longest, kept apart, and back to their names from as close as fits
    const char32_t *functions = U"int32_t Tail(int a);\nbool Update();\n";

    CHECK(aligned("//", functions) == TSTR("int32_t Tail(int a);\nbool    Update();\n"));
    CHECK(shifted(functions, TextFormatter::ALIGN_PARAMS, 1) ==
          TSTR("int32_t Tail    (int a);\nbool    Update  ();\n"));
    CHECK(aligned("//", U"int32_t Tail    (int a);\nbool Update();\n") ==
          TSTR("int32_t Tail    (int a);\nbool    Update  ();\n"));
    CHECK(shifted(U"int32_t Tail    (int a);\nbool    Update  ();\n", TextFormatter::ALIGN_PARAMS, -1) ==
          TSTR("int32_t Tail  (int a);\nbool    Update();\n"));
    CHECK(shifted(U"int32_t Tail  (int a);\nbool    Update();\n", TextFormatter::ALIGN_PARAMS, -1) ==
          TSTR("int32_t Tail(int a);\nbool    Update();\n"));

    // back a tab stop, taking it back, but no closer than fits
    CHECK(shifted(U"int         a = 1;\nlong bbbb = 2;\n", TextFormatter::ALIGN_NAME, -1) ==
          TSTR("int     a    = 1;\nlong    bbbb = 2;\n"));
    CHECK(shifted(U"int  a = 1;\nlong b = 2;\n", TextFormatter::ALIGN_NAME, -1) == TSTR("int  a = 1;\nlong b = 2;\n"));

    // where each line's columns are
    TextFormatOptions options = line_comment("//");
    tstring           text    = tstr(U"int  a    = 1; // x\nfoo();\n");

    options.align = {"="};

    TextFormatter formatter(options);
    auto          stops = formatter.Stops(text, kinds_of(text, "//"));

    CHECK(stops.size() == 2);
    CHECK(stops[0][TextFormatter::ALIGN_NAME] == 5 && stops[0][TextFormatter::ALIGN_EQUALS] == 10);
    CHECK(stops[0][TextFormatter::ALIGN_COMMENT] == 15);
    CHECK(stops[0][TextFormatter::ALIGN_PARAMS] == TextFormatter::Text::npos);
    CHECK(stops[1][TextFormatter::ALIGN_NAME] == TextFormatter::Text::npos);
    CHECK(stops[1][TextFormatter::ALIGN_COMMENT] == TextFormatter::Text::npos);
}

// The lines' whitespace tidied, as a file indented and trimmed so has it
tstring tidied(int indent, int trailing, const char32_t *lines)
{
    TextFormatter       formatter{TextFormatOptions()};
    TextConfig          config = {};
    TextFormatter::Text result;

    config.indent   = indent;
    config.trailing = trailing;
    formatter.TidyWhitespace(tstr(lines), config, &result);
    return result;
}

void formatter_tidies_whitespace()
{
    // spaces: tabs in an indent become spaces to the same column, and the
    // lines' ends, blank lines' too, lose theirs
    CHECK(tidied(TEXTCONFIG_SPACES, TEXTCONFIG_UNKNOWN, U"\ta\n  \t b  \n\n   \r\n") ==
          TSTR("    a\n     b\n\n\r\n"));

    // and tabs within a line too, to the same columns, counting characters
    CHECK(tidied(TEXTCONFIG_SPACES, TEXTCONFIG_UNKNOWN, U"int\tx;\ncaf\u00e9\ty\n") ==
          tstr(U"int x;\ncaf\u00e9    y\n"));

    // tabs: an indent's tabs' worth of spaces become tabs, and fewer stay
    CHECK(tidied(TEXTCONFIG_TABS, TEXTCONFIG_TRIM, U"      a\n\t  b\n    \tc\n") ==
          TSTR("\t  a\n\t  b\n\t\tc\n"));

    // no rule for the indent, and the file keeps whitespace at line ends
    CHECK(tidied(TEXTCONFIG_UNKNOWN, TEXTCONFIG_KEEP, U"  \ta  \n") == TSTR("  \ta  \n"));
}

const test_case tests[] =
{
    { "formatter_comments_lines_at_their_least_indent", formatter_comments_lines_at_their_least_indent },
    { "formatter_uncomments_only_when_every_line_is_commented", formatter_uncomments_only_when_every_line_is_commented },
    { "formatter_comments_blocks_a_line_at_a_time", formatter_comments_blocks_a_line_at_a_time },
    { "formatter_comments_in_line_with_comments_nearby", formatter_comments_in_line_with_comments_nearby },
    { "formatter_does_nothing_without_a_comment_or_text", formatter_does_nothing_without_a_comment_or_text },
    { "formatter_indents_by_a_tab_or_spaces", formatter_indents_by_a_tab_or_spaces },
    { "formatter_outdents_a_tab_or_a_tabs_width_of_spaces", formatter_outdents_a_tab_or_a_tabs_width_of_spaces },
    { "formatter_moves_and_duplicates_lines", formatter_moves_and_duplicates_lines },
    { "formatter_aligns_names_equals_and_comments", formatter_aligns_names_equals_and_comments },
    { "formatter_aligns_only_what_lines_have", formatter_aligns_only_what_lines_have },
    { "formatter_aligns_by_the_languages_separators", formatter_aligns_by_the_languages_separators },
    { "formatter_moves_an_aligned_column", formatter_moves_an_aligned_column },
    { "formatter_tidies_whitespace", formatter_tidies_whitespace },
};
}

const test_group formatter_tests = { "formatter", tests, sizeof(tests) / sizeof(tests[0]) };
