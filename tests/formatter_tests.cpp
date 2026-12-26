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

const test_case tests[] =
{
    { "formatter_comments_lines_at_their_least_indent", formatter_comments_lines_at_their_least_indent },
    { "formatter_uncomments_only_when_every_line_is_commented", formatter_uncomments_only_when_every_line_is_commented },
    { "formatter_comments_blocks_a_line_at_a_time", formatter_comments_blocks_a_line_at_a_time },
    { "formatter_does_nothing_without_a_comment_or_text", formatter_does_nothing_without_a_comment_or_text },
};
}

const test_group formatter_tests = { "formatter", tests, sizeof(tests) / sizeof(tests[0]) };
