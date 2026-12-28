// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	TextConfig tests: how a document says it's laid out, its indentation and
//	its line breaks
//
#include "tests.h"
#include "../src/TextConfig/TextConfig.h"

namespace
{
// The configuration of a document holding text, as UTF-8
TextConfig config_of(const char32_t *text)
{
    std::string  bytes = encode_text(text, NCP_UTF8);
    seqfilechar  path[TEST_PATH_MAX];
    TextDocument doc;
    TextConfig   config = {-1, 0};

    CHECK(write_temp_file(bytes.data(), bytes.size(), path));

    if (doc.init(path))
        config = GetTextConfig(doc);

    delete_file(path);
    return config;
}

//
//	Most lines say: those starting with a tab against those with two spaces or
//	more. One space is a block comment's " * ", and blank lines don't count.
//
void textconfig_detects_indentation()
{
    CHECK(config_of(U"\ta\n\tb\n    c\n").indent == TEXTCONFIG_TABS);
    CHECK(config_of(U"  a\n  b\n\tc\n \t \n").indent == TEXTCONFIG_SPACES);
    CHECK(config_of(U"/*\n * a\n */\n\tb\n").indent == TEXTCONFIG_TABS);
    CHECK(config_of(U"\ta\r\n\r\n\tb\r\n  c\r\n").indent == TEXTCONFIG_TABS);

    // nothing to go by
    CHECK(config_of(U"a\nb\n").indent == TEXTCONFIG_UNKNOWN);
    CHECK(config_of(U"\ta\n  b\n").indent == TEXTCONFIG_UNKNOWN);
    CHECK(config_of(U"").indent == TEXTCONFIG_UNKNOWN);
}

// The first line's ending, or none for a single line without one
void textconfig_detects_line_breaks()
{
    CHECK(config_of(U"a\r\nb\nc\n").lineBreak == TXL_CRLF);
    CHECK(config_of(U"a\nb\r\n").lineBreak == TXL_LF);
    CHECK(config_of(U"a\rb\r").lineBreak == TXL_CR);
    CHECK(config_of(U"a").lineBreak == 0);
}

const test_case tests[] =
{
    { "textconfig_detects_indentation", textconfig_detects_indentation },
    { "textconfig_detects_line_breaks", textconfig_detects_line_breaks },
};
}

const test_group textconfig_tests = { "textconfig", tests, sizeof(tests) / sizeof(tests[0]) };
