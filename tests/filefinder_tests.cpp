// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	FileFinder tests: a folder's files read, and found by part of their names,
//	as Go to File finds them
//
#include "tests.h"
#include "../src/FileSearch/FileFinder.h"

#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

namespace
{
namespace fs = std::filesystem;

// A folder of files, made afresh for a test
fs::path make_folder(const std::vector<std::string> &files)
{
    fs::path folder = fs::temp_directory_path() / "neatpad-filefinder-test";

    fs::remove_all(folder);

    for(const std::string &file : files)
    {
        fs::path path = folder / file;

        fs::create_directories(path.parent_path());
        std::ofstream(path) << "x";
    }

    return folder;
}

std::vector<std::string> paths_of(FileList *list)
{
    std::vector<std::string> paths;

    for(size_t i = 0; i < filelist_count(list); i++)
        paths.push_back(filelist_path(list, i));

    std::sort(paths.begin(), paths.end());
    return paths;
}

void filefinder_scores_letters_in_order()
{
    CHECK(filelist_score("sbc", "src/sidebar.c", 0) >= 0);
    CHECK(filelist_score("SIDE", "src/sidebar.c", 0) >= 0);
    CHECK(filelist_score("side bar", "src/sidebar.c", 0) >= 0);
    CHECK(filelist_score("", "src/sidebar.c", 0) == 0);
    CHECK(filelist_score("cbs", "src/sidebar.c", 0) == -1);
    CHECK(filelist_score("sidebarx", "src/sidebar.c", 0) == -1);
}

void filefinder_marks_what_matched()
{
    unsigned char matched[16];

    CHECK(filelist_score("sb", "a/sb.c", matched) >= 0);
    CHECK(!matched[0] && !matched[1] && matched[2] && matched[3] && !matched[4] && !matched[5]);
}

void filefinder_prefers_names_runs_and_word_starts()
{
    // in the file's name rather than its folder
    CHECK(filelist_score("side", "src/sidebar.c", 0) > filelist_score("side", "side/main.c", 0));
    // together rather than apart
    CHECK(filelist_score("bar", "x/sidebar.c", 0) > filelist_score("bar", "x/basic_area.c", 0));
    // at the start of the name
    CHECK(filelist_score("win", "x/window.c", 0) > filelist_score("win", "x/rewind.c", 0));
    // at the start of a word
    CHECK(filelist_score("tv", "x/TextView.cpp", 0) > filelist_score("tv", "x/stove.c", 0));
}

void filefinder_reads_a_folder()
{
    fs::path  folder = make_folder({"a.txt", "src/b.c", "src/deep/c.h", ".hidden/d.txt", ".e", "f.txt~"});
    FileList *list   = filelist_read(folder.u8string().c_str(), 0, 0, 1000);

    CHECK((paths_of(list) == std::vector<std::string>{"a.txt", "src/b.c", "src/deep/c.h"}));
    filelist_free(list);

    list = filelist_read(folder.u8string().c_str(), 1, 0, 1000);
    CHECK(filelist_count(list) == 6);
    filelist_free(list);

    list = filelist_read(folder.u8string().c_str(), 1, 0, 2);
    CHECK(filelist_count(list) == 2);
    filelist_free(list);

    fs::remove_all(folder);
}

void filefinder_stops_when_asked()
{
    fs::path     folder = make_folder({"a.txt", "b.txt"});
    volatile int stop   = 1;
    FileList    *list   = filelist_read(folder.u8string().c_str(), 0, &stop, 1000);

    CHECK(filelist_count(list) == 0);
    filelist_free(list);
    fs::remove_all(folder);
}

void filefinder_finds_the_best_first()
{
    fs::path  folder = make_folder({"README.md", "src/sidebar.c", "src/sidebar.h", "side/main.c", "docs/sb.md"});
    FileList *list   = filelist_read(folder.u8string().c_str(), 0, 0, 1000);
    size_t    best[8];
    size_t    count;

    count = filelist_match(list, "sidebar.c", best, 8);
    CHECK(count == 1);
    CHECK(strcmp(filelist_path(list, best[0]), "src/sidebar.c") == 0);

    count = filelist_match(list, "sb", best, 8);
    CHECK(count == 3);
    CHECK(strcmp(filelist_path(list, best[0]), "docs/sb.md") == 0);

    // nothing typed: every file, shortest first
    count = filelist_match(list, "", best, 8);
    CHECK(count == 5);
    CHECK(strcmp(filelist_path(list, best[0]), "README.md") == 0);

    count = filelist_match(list, "", best, 2);
    CHECK(count == 2);

    filelist_free(list);
    fs::remove_all(folder);
}

// The paths read, each with a '!' after it if it's ignored
std::vector<std::string> ignored_of(FileList *list)
{
    std::vector<std::string> paths;

    for(size_t i = 0; i < filelist_count(list); i++)
        paths.push_back(std::string(filelist_path(list, i)) + (filelist_ignored(list, i) ? "!" : ""));

    std::sort(paths.begin(), paths.end());
    return paths;
}

void filefinder_marks_what_gitignore_lists()
{
    fs::path folder = make_folder({"a.c", "a.o", "build/b.c", "build/deep/c.c", "src/build/d.c", "src/gen/e.c",
                                   "src/keep.o", "top.log", "src/top.log", "src/win32/f.c", "x/Win32/g.c"});

    // with a byte-order mark, CRLF, comments, and a folder taken back
    std::ofstream(folder / ".gitignore", std::ios::binary)
        << "\xef\xbb\xbf# outputs\r\nbuild/\r\n*.o\r\n!src/keep.o\r\n\r\n/top.log\r\n"
        << "src/**/gen/\r\nWin32/\r\n!src/**/win32/\r\n";

    FileList *list = filelist_read(folder.u8string().c_str(), 0, 0, 100);

    std::vector<std::string> expected = {"a.c", "a.o!", "build/b.c!", "build/deep/c.c!", "src/build/d.c!",
                                         "src/gen/e.c!", "src/keep.o", "src/top.log", "src/win32/f.c",
                                         "top.log!", "x/Win32/g.c!"};

    CHECK(ignored_of(list) == expected);

    // matched last, however well
    size_t best[16];
    size_t count = filelist_match(list, "c", best, 16);

    CHECK(count > 2 && !filelist_ignored(list, best[0]) && filelist_ignored(list, best[count - 1]));
    filelist_free(list);
    fs::remove_all(folder);
}

void write_file(const fs::path &path, const char *text)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

void filefinder_applies_gitignores_in_folders()
{
    fs::path folder = make_folder({"a.tmp", "t/a.tmp", "t/b.c", "t/deep/c.tmp", "t/deep/keep.c", "u/keep.c"});

    // a folder's rules apply in it only, a deeper one's over a higher one's
    write_file(folder / ".gitignore", "keep.c\n");
    write_file(folder / "t" / ".gitignore", "*.tmp\n/b.c\n");
    write_file(folder / "t" / "deep" / ".gitignore", "!keep.c\n");

    FileList *list = filelist_read(folder.u8string().c_str(), 0, 0, 100);

    CHECK(ignored_of(list) == std::vector<std::string>({"a.tmp", "t/a.tmp!", "t/b.c!", "t/deep/c.tmp!",
                                                         "t/deep/keep.c", "u/keep.c!"}));
    filelist_free(list);
    fs::remove_all(folder);
}

void filefinder_applies_the_repositorys_gitignores_above()
{
    fs::path top = make_folder({"src/a.c", "src/a.o", "src/gen/b.c", "src/sub/c.c", "src/sub/d.log"});

    // opened at src/sub, in a repository whose top is above it
    fs::create_directories(top / ".git");
    write_file(top / ".gitignore", "*.o\n/src/gen/\n");
    write_file(top / "src" / ".gitignore", "sub/*.log\n");

    FileList *list = filelist_read((top / "src").u8string().c_str(), 0, 0, 100);

    CHECK(ignored_of(list) == std::vector<std::string>({"a.c", "a.o!", "gen/b.c!", "sub/c.c", "sub/d.log!"}));
    filelist_free(list);

    list = filelist_read((top / "src" / "sub").u8string().c_str(), 0, 0, 100);
    CHECK(ignored_of(list) == std::vector<std::string>({"c.c", "d.log!"}));
    filelist_free(list);
    fs::remove_all(top);
}

void filefinder_applies_each_repositorys_own_gitignore()
{
    // a folder of repositories, none of its own, and one inside another
    fs::path folder = make_folder({"one/build/a.c", "one/b.c", "two/build/c.c", "two/d.log", "two/lib/build/e.c",
                                   "two/lib/f.log", "loose/build/g.c"});

    fs::create_directories(folder / "one" / ".git");
    fs::create_directories(folder / "two" / ".git");
    fs::create_directories(folder / "two" / "lib" / ".git");
    write_file(folder / "one" / ".gitignore", "build/\n");
    write_file(folder / "two" / ".gitignore", "*.log\n");
    write_file(folder / "two" / "lib" / ".gitignore", "build/\n");

    FileList *list = filelist_read(folder.u8string().c_str(), 0, 0, 100);

    CHECK(ignored_of(list) == std::vector<std::string>({"loose/build/g.c", "one/b.c", "one/build/a.c!",
                                                         "two/build/c.c", "two/d.log!", "two/lib/build/e.c!",
                                                         "two/lib/f.log"}));
    filelist_free(list);
    fs::remove_all(folder);
}

void filefinder_reads_without_gitignore()
{
    fs::path  folder = make_folder({"build/a.c"});
    FileList *list   = filelist_read(folder.u8string().c_str(), 0, 0, 100);

    CHECK(filelist_count(list) == 1 && !filelist_ignored(list, 0));
    filelist_free(list);
    fs::remove_all(folder);
}

const test_case tests[] =
{
    { "filefinder_scores_letters_in_order", filefinder_scores_letters_in_order },
    { "filefinder_marks_what_matched", filefinder_marks_what_matched },
    { "filefinder_prefers_names_runs_and_word_starts", filefinder_prefers_names_runs_and_word_starts },
    { "filefinder_reads_a_folder", filefinder_reads_a_folder },
    { "filefinder_stops_when_asked", filefinder_stops_when_asked },
    { "filefinder_finds_the_best_first", filefinder_finds_the_best_first },
    { "filefinder_marks_what_gitignore_lists", filefinder_marks_what_gitignore_lists },
    { "filefinder_applies_gitignores_in_folders", filefinder_applies_gitignores_in_folders },
    { "filefinder_applies_the_repositorys_gitignores_above", filefinder_applies_the_repositorys_gitignores_above },
    { "filefinder_applies_each_repositorys_own_gitignore", filefinder_applies_each_repositorys_own_gitignore },
    { "filefinder_reads_without_gitignore", filefinder_reads_without_gitignore },
};
}

const test_group filefinder_tests = { "filefinder", tests, sizeof(tests) / sizeof(tests[0]) };
