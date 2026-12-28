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

void formatter_detects_indentation()
{
    typedef TextFormatter::Indentation Indentation;

    // most lines, not counting one space (a block comment's) or blank lines
    CHECK(TextFormatter::DetectIndentation(tstr(U"\ta\n\tb\n    c\n")) == Indentation::Tabs);
    CHECK(TextFormatter::DetectIndentation(tstr(U"  a\n  b\n\tc\n \t \n")) == Indentation::Spaces);
    CHECK(TextFormatter::DetectIndentation(tstr(U"/*\n * a\n */\n\tb\n")) == Indentation::Tabs);

    // nothing to go by
    CHECK(TextFormatter::DetectIndentation(tstr(U"a\nb\n")) == Indentation::None);
    CHECK(TextFormatter::DetectIndentation(tstr(U"\ta\n  b\n")) == Indentation::None);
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
    { "formatter_detects_indentation", formatter_detects_indentation },
};
}

const test_group formatter_tests = { "formatter", tests, sizeof(tests) / sizeof(tests[0]) };
