// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		FileSearch.h
//
//	PURPOSE:	Find in Files: text found in a folder's files, as they are on
//				disk. Portable, for every Neatpad: paths and text are UTF-8,
//				with '/' between folders, on Windows too.
//
#ifndef NEATPAD_FILESEARCH_INCLUDED
#define NEATPAD_FILESEARCH_INCLUDED

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FileSearch FileSearch;

// One match: where it is, and its line to show
typedef struct
{
    const char *path;   // relative to the folder
    size_t      line;   // from 0
    size_t      nth;    // which match on its line, from 0
    const char *text;   // the line, its indent left out, shortened if it's long
    size_t      start;  // the match in text, in bytes
    size_t      length;
    int         ignored; // the folder's .gitignore lists the file
} FileSearchMatch;

// Every match for text in the folder's files, in path order and then line
// order, but with the files .gitignore lists after all the others. The files
// are FileFinder's (hidden ones only if hidden is set) that patterns wants
// (filesearch_wanted); binary files and files over 32 MB are passed over.
// UTF-8 and ASCII files are searched, and UTF-16 ones with a byte-order mark.
// Case is ignored for ASCII letters unless match has FILESEARCH_MATCH_CASE (1,
// so a flag for match case is it); with FILESEARCH_WHOLE_WORD a match is a whole
// word, as the editor's find has it: no word character (an ASCII letter or digit,
// an underscore, or any character outside ASCII) before it if it starts with
// one, nor after it if it ends with one. With FILESEARCH_REGEX, text starting
// with '/' is a regular expression, as the editor's find has it (TextRegex.h):
// the rest, without a closing '/', matched within each line; an invalid one
// finds nothing. Searching stops after max matches, or as soon as *stop is
// set, from another thread.
enum
{
    FILESEARCH_MATCH_CASE = 1,
    FILESEARCH_WHOLE_WORD = 2,
    FILESEARCH_REGEX      = 4
};

FileSearch *filesearch_run(const char *folder, const char *text, const char *patterns, int match, int hidden,
                           volatile int *stop, size_t max);
void        filesearch_free(FileSearch *search);

size_t                 filesearch_count(const FileSearch *search);
const FileSearchMatch *filesearch_match(const FileSearch *search, size_t index);

// Whether a file (its path relative to the folder) is one the patterns want:
// patterns between commas or spaces, ignoring case. A pattern without a '/'
// is the file's name, in any folder: "*.c", "Makefile". One with a '/' is its
// path from the folder: "src/*.c", where '*' crosses folders too. One ending
// in '/' is a folder and everything in it: a name alone, as "build/", is that
// folder anywhere, and "/src/" or "src/gtk/" is from the top. '*' is any
// characters and '?' any one. A '!' before a
// pattern leaves its files out: "!*.min.js". No patterns, or only '!' ones,
// want every file they don't leave out.
int filesearch_wanted(const char *patterns, const char *path);

// How many files have a match, and whether there were more than max matches
size_t filesearch_files(const FileSearch *search);
int    filesearch_truncated(const FileSearch *search);

#ifdef __cplusplus
}
#endif

#endif
