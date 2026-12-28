// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	TextConfig tests: how a document is laid out, as its .editorconfig files
//	say, or the document itself
//
#include <filesystem>
#include <fstream>

#include "tests.h"
#include "../src/TextConfig/TextConfig.h"

namespace
{
namespace fs = std::filesystem;

// The configuration of a document holding text, as UTF-8
TextConfig config_of(const char32_t *text, bool discover = true)
{
    std::string  bytes = encode_text(text, NCP_UTF8);
    seqfilechar  path[TEST_PATH_MAX];
    TextDocument doc;
    TextConfig   config = {-1, 0, -1};

    CHECK(write_temp_file(bytes.data(), bytes.size(), path));

    if (doc.init(path))
        config = GetTextConfig(doc, path, discover);

    delete_file(path);
    return config;
}

// A folder of its own in the temp folder, gone with it
struct TempFolder
{
    fs::path path;

    TempFolder()
    {
        seqfilechar name[TEST_PATH_MAX];
        std::error_code error;

        CHECK(temp_file(name));
        delete_file(name);
        path = name;
        CHECK(fs::create_directories(path, error));
    }

    ~TempFolder()
    {
        std::error_code error;

        fs::remove_all(path, error);
    }

    // A file in it, its folders made
    fs::path write(const char *name, const char *text)
    {
        fs::path        file = path / name;
        std::error_code error;

        fs::create_directories(file.parent_path(), error);
        std::ofstream(file, std::ios::binary) << text;
        return file;
    }

    // What the .editorconfig files say about a file in it
    TextConfig config(const char *name)
    {
        return ReadEditorConfig((path / name).c_str());
    }
};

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

//
//	.editorconfig: sections by name, {a,b} and a path from the file's folder;
//	the later section, and the nearer file, has the last word; unset forgets
//	what's said; and the root file is the last read
//
void textconfig_reads_editorconfig()
{
    TempFolder folder;

    folder.write(".editorconfig", "[*]\nindent_style = tab\n");
    folder.write("proj/.editorconfig", "root = true\n\n"
                                       "[*]\n"
                                       "indent_style = tab\n"
                                       "end_of_line = crlf\n"
                                       "# a comment\n"
                                       "[*.md]\n"
                                       "trim_trailing_whitespace = false\n"
                                       "[{a,b}.c]\n"
                                       "indent_style = space\n"
                                       "[/sub/*.h]\n"
                                       "Indent_Style = Space\n");
    folder.write("proj/sub/.editorconfig", "[*.txt]\nindent_style = space\n[x.txt]\nindent_style = unset\n");

    TextConfig text = folder.config("proj/f.txt");

    CHECK(text.indent == TEXTCONFIG_TABS && text.lineBreak == TXL_CRLF && text.trailing == TEXTCONFIG_UNKNOWN);
    CHECK(folder.config("proj/r.md").trailing == TEXTCONFIG_KEEP);
    CHECK(folder.config("proj/a.c").indent == TEXTCONFIG_SPACES);
    CHECK(folder.config("proj/c.c").indent == TEXTCONFIG_TABS);
    CHECK(folder.config("proj/sub/y.h").indent == TEXTCONFIG_SPACES);
    CHECK(folder.config("proj/y.h").indent == TEXTCONFIG_TABS);
    CHECK(folder.config("proj/sub/k.txt").indent == TEXTCONFIG_SPACES);
    CHECK(folder.config("proj/sub/x.txt").indent == TEXTCONFIG_UNKNOWN);

    // above the root: the folder's own, not proj's
    CHECK(folder.config("other/g.txt").indent == TEXTCONFIG_TABS);
    CHECK(folder.config("other/g.txt").lineBreak == 0);
}

//
//	Discovering, .editorconfig comes before what the document's lines say;
//	not discovering, only the first line's ending is taken
//
void textconfig_puts_editorconfig_first()
{
    TempFolder   folder;
    fs::path     file = folder.write("f.c", "\ta\r\n\tb\r\n");
    TextDocument doc;

    folder.write(".editorconfig", "root = true\n[*.c]\nindent_style = space\nend_of_line = lf\n");
    CHECK(doc.init(file.c_str()));

    TextConfig discovered = GetTextConfig(doc, file.c_str(), true);
    TextConfig plain      = GetTextConfig(doc, file.c_str(), false);

    CHECK(discovered.indent == TEXTCONFIG_SPACES && discovered.lineBreak == TXL_LF);
    CHECK(plain.indent == TEXTCONFIG_UNKNOWN && plain.lineBreak == TXL_CRLF);
    CHECK(config_of(U"\ta\n\tb\n", false).indent == TEXTCONFIG_UNKNOWN);
}

const test_case tests[] =
{
    { "textconfig_detects_indentation", textconfig_detects_indentation },
    { "textconfig_detects_line_breaks", textconfig_detects_line_breaks },
    { "textconfig_reads_editorconfig", textconfig_reads_editorconfig },
    { "textconfig_puts_editorconfig_first", textconfig_puts_editorconfig_first },
};
}

const test_group textconfig_tests = { "textconfig", tests, sizeof(tests) / sizeof(tests[0]) };
