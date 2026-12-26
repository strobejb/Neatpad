// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	FileSearch tests: text found in a folder's files, as Find in Files finds it
//
#include "tests.h"
#include "../src/FileSearch/FileSearch.h"

#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace
{
namespace fs = std::filesystem;

// A folder of files and their contents, made afresh for a test
fs::path make_folder(const std::vector<std::pair<std::string, std::string>> &files)
{
    fs::path folder = fs::temp_directory_path() / "neatpad-filesearch-test";

    fs::remove_all(folder);

    for(const auto &file : files)
    {
        fs::path path = folder / file.first;

        fs::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << file.second;
    }

    return folder;
}

FileSearch *search(const fs::path &folder, const char *text, int match_case = 0, size_t max = 1000)
{
    return filesearch_run(folder.u8string().c_str(), text, "", match_case, 0, 0, max);
}

// A match as "path:line:nth:shown line with [the match]"
std::string described(FileSearch *found, size_t index)
{
    const FileSearchMatch *match = filesearch_match(found, index);
    std::string            text  = match->text;

    text.insert(match->start + match->length, "]");
    text.insert(match->start, "[");
    return std::string(match->path) + ":" + std::to_string(match->line) + ":" + std::to_string(match->nth) + ":" +
           text;
}

void filesearch_finds_text_in_every_file()
{
    fs::path    folder = make_folder({{"b.txt", "one\r\ntwo Two\r\n"}, {"a/c.txt", "    two\n"}, {"d.txt", "none\n"}});
    FileSearch *found  = search(folder, "two");

    CHECK(filesearch_count(found) == 3);
    CHECK(filesearch_files(found) == 2);
    CHECK(!filesearch_truncated(found));
    // in path order, the indent left out, each match on a line counted
    CHECK(described(found, 0) == "a/c.txt:0:0:[two]");
    CHECK(described(found, 1) == "b.txt:1:0:[two] Two");
    CHECK(described(found, 2) == "b.txt:1:1:two [Two]");
    filesearch_free(found);

    // matching case, it's the line's first match
    found = search(folder, "Two", 1);
    CHECK(filesearch_count(found) == 1);
    CHECK(described(found, 0) == "b.txt:1:0:two [Two]");
    filesearch_free(found);

    found = search(folder, "");
    CHECK(filesearch_count(found) == 0);
    filesearch_free(found);

    fs::remove_all(folder);
}

void filesearch_stops_at_its_limit()
{
    fs::path    folder = make_folder({{"a.txt", "x x x\nx\n"}});
    FileSearch *found  = search(folder, "x", 0, 3);

    CHECK(filesearch_count(found) == 3);
    CHECK(filesearch_truncated(found));
    filesearch_free(found);
    fs::remove_all(folder);
}

void filesearch_reads_unicode_and_passes_over_binary()
{
    std::string utf16le("\xff\xfeh\0i\0 \0t\0h\0e\0r\0e\0", 18);
    std::string utf16be("\xfe\xff\0t\0h\0e\0r\0e", 12);
    fs::path    folder = make_folder({{"bom.txt", "\xef\xbb\xbfthere"},
                                      {"le.txt", utf16le},
                                      {"be.txt", utf16be},
                                      {"binary.bin", std::string("there\0", 6)}});
    FileSearch *found  = search(folder, "there");

    CHECK(filesearch_count(found) == 3);
    CHECK(described(found, 0) == "be.txt:0:0:[there]");
    CHECK(described(found, 1) == "bom.txt:0:0:[there]");
    CHECK(described(found, 2) == "le.txt:0:0:hi [there]");
    filesearch_free(found);
    fs::remove_all(folder);
}

void filesearch_shortens_long_lines()
{
    std::string line   = std::string(300, 'a') + "match" + std::string(300, 'b');
    fs::path    folder = make_folder({{"long.txt", line}});
    FileSearch *found  = search(folder, "match");

    const FileSearchMatch *match = filesearch_match(found, 0);
    std::string            text  = match->text;

    CHECK(text.size() < 220);
    CHECK(text.compare(0, 3, "\xe2\x80\xa6") == 0);
    CHECK(text.compare(text.size() - 3, 3, "\xe2\x80\xa6") == 0);
    CHECK(text.compare(match->start, match->length, "match") == 0);
    filesearch_free(found);
    fs::remove_all(folder);
}

void filesearch_wants_files_by_pattern()
{
    // every file, without patterns
    CHECK(filesearch_wanted("", "src/a.c"));
    CHECK(filesearch_wanted(0, "src/a.c"));
    // a name, in any folder, ignoring case
    CHECK(filesearch_wanted("*.c", "src/a.c"));
    CHECK(filesearch_wanted("*.C", "a.c"));
    CHECK(!filesearch_wanted("*.c", "src/a.h"));
    CHECK(filesearch_wanted("*.c, *.h", "src/a.h"));
    CHECK(filesearch_wanted("*.c *.h", "src/a.h"));
    CHECK(filesearch_wanted("Makefile", "src/Makefile"));
    CHECK(filesearch_wanted("a?c", "abc"));
    CHECK(!filesearch_wanted("a?c", "ac"));
    // a path, where '*' crosses folders
    CHECK(filesearch_wanted("src/*.c", "src/deep/a.c"));
    CHECK(!filesearch_wanted("src/*.c", "lib/a.c"));
    // a folder and everything in it
    CHECK(filesearch_wanted("src/", "src/deep/a.c"));
    CHECK(filesearch_wanted("src/", "lib/src/a.c"));
    CHECK(filesearch_wanted("/src/", "src/a.c"));
    CHECK(!filesearch_wanted("/src/", "lib/src/a.c"));
    CHECK(filesearch_wanted("/*.c", "a.c"));
    CHECK(!filesearch_wanted("src/", "lib/src.c"));
    CHECK(filesearch_wanted("src/gtk/", "src/gtk/a.c"));
    CHECK(!filesearch_wanted("src/gtk/", "lib/src/gtk/a.c"));
    // a folder's name alone: that folder anywhere, but not a file of that name
    CHECK(filesearch_wanted("build/", "x/build/a.o"));
    CHECK(!filesearch_wanted("build/", "x/build"));
    // left out
    CHECK(!filesearch_wanted("!*.min.js", "app.min.js"));
    CHECK(filesearch_wanted("!*.min.js", "app.js"));
    CHECK(!filesearch_wanted("*.js, !build/", "build/app.js"));
    CHECK(filesearch_wanted("*.js, !build/", "src/app.js"));
}

void filesearch_searches_only_the_files_wanted()
{
    fs::path    folder = make_folder({{"a.c", "word\n"}, {"b.h", "word\n"}, {"build/c.c", "word\n"}});
    FileSearch *found  = filesearch_run(folder.u8string().c_str(), "word", "*.c, !build/", 0, 0, 0, 100);

    CHECK(filesearch_count(found) == 1);
    CHECK(described(found, 0) == "a.c:0:0:[word]");
    filesearch_free(found);
    fs::remove_all(folder);
}

void filesearch_searches_ignored_files_last()
{
    fs::path folder = make_folder({{"build/a.c", "word\n"}, {"z.c", "word\n"}, {".gitignore", "build/\n"}});

    FileSearch *found = filesearch_run(folder.u8string().c_str(), "word", "", 0, 0, 0, 100);

    CHECK(filesearch_count(found) == 2);
    CHECK(described(found, 0) == "z.c:0:0:[word]" && !filesearch_match(found, 0)->ignored);
    CHECK(described(found, 1) == "build/a.c:0:0:[word]" && filesearch_match(found, 1)->ignored);
    filesearch_free(found);
    fs::remove_all(folder);
}

void filesearch_finds_whole_words()
{
    fs::path    folder = make_folder({{"a.txt", "concat cat_x (cat) Cat caf\xc3\xa9" "cat\n"}});
    FileSearch *found  = search(folder, "cat", FILESEARCH_WHOLE_WORD);

    // not within words, nor next to a character outside ASCII; regardless of case
    CHECK(filesearch_count(found) == 2);
    CHECK(described(found, 0) == "a.txt:0:0:concat cat_x ([cat]) Cat caf\xc3\xa9" "cat");
    CHECK(described(found, 1) == "a.txt:0:1:concat cat_x (cat) [Cat] caf\xc3\xa9" "cat");
    filesearch_free(found);

    // and with its case
    found = search(folder, "cat", FILESEARCH_WHOLE_WORD | FILESEARCH_MATCH_CASE);
    CHECK(filesearch_count(found) == 1);
    filesearch_free(found);

    fs::remove_all(folder);
}

void filesearch_finds_regular_expressions()
{
    fs::path    folder = make_folder({{"a.txt", "id=12 x\nID=345\n/usr/bin\n"}});
    FileSearch *found  = search(folder, "/\\d+/", FILESEARCH_REGEX);

    // within each line, with or without a closing '/'
    CHECK(filesearch_count(found) == 2);
    CHECK(described(found, 0) == "a.txt:0:0:id=[12] x");
    CHECK(described(found, 1) == "a.txt:1:0:ID=[345]");
    filesearch_free(found);

    // ^ a line's start, and case
    found = search(folder, "/^id", FILESEARCH_REGEX | FILESEARCH_MATCH_CASE);
    CHECK(filesearch_count(found) == 1);
    filesearch_free(found);

    // plain text without FILESEARCH_REGEX, and nothing for an invalid one
    found = search(folder, "/usr", 0);
    CHECK(filesearch_count(found) == 1 && described(found, 0) == "a.txt:2:0:[/usr]/bin");
    filesearch_free(found);
    found = search(folder, "/(", FILESEARCH_REGEX);
    CHECK(filesearch_count(found) == 0);
    filesearch_free(found);

    fs::remove_all(folder);
}

const test_case tests[] =
{
    { "filesearch_finds_text_in_every_file", filesearch_finds_text_in_every_file },
    { "filesearch_stops_at_its_limit", filesearch_stops_at_its_limit },
    { "filesearch_reads_unicode_and_passes_over_binary", filesearch_reads_unicode_and_passes_over_binary },
    { "filesearch_shortens_long_lines", filesearch_shortens_long_lines },
    { "filesearch_wants_files_by_pattern", filesearch_wants_files_by_pattern },
    { "filesearch_searches_only_the_files_wanted", filesearch_searches_only_the_files_wanted },
    { "filesearch_searches_ignored_files_last", filesearch_searches_ignored_files_last },
    { "filesearch_finds_whole_words", filesearch_finds_whole_words },
    { "filesearch_finds_regular_expressions", filesearch_finds_regular_expressions },
};
}

const test_group filesearch_tests = { "filesearch", tests, sizeof(tests) / sizeof(tests[0]) };
