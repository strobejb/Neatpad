// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		FileFinder.h
//
//	PURPOSE:	A folder's files, found by part of their names, as Go to File
//				(Ctrl+P) finds them. Portable, for every Neatpad: paths are
//				UTF-8, with '/' between folders, on Windows too.
//
#ifndef NEATPAD_FILEFINDER_INCLUDED
#define NEATPAD_FILEFINDER_INCLUDED

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct FileList FileList;

// Every file in a folder and the folders in it, as paths relative to it, in
// no particular order. Hidden files and folders (a name starting with a dot,
// or on Windows marked hidden) and backups (a name ending in ~) are left out
// unless hidden is set; a folder that can't be read is passed over. Reading
// stops at max files, or as soon as *stop is set, from another thread.
FileList *filelist_read(const char *folder, int hidden, volatile int *stop, size_t max);
void      filelist_free(FileList *list);

size_t      filelist_count(const FileList *list);
const char *filelist_path(const FileList *list, size_t index);

// How well a path matches what was typed: its letters in order, ignoring
// case, but not necessarily together, as "sbc" matches "sidebar.c". Higher is
// better; -1 is no match. Letters in the file's own name, at the start of a
// word, or next to each other score more, all of them together most.
// matched, if given, has a flag for each byte of the path: set where it
// matched.
int filelist_score(const char *typed, const char *path, unsigned char *matched);

// The best matches for what was typed, best first: up to max indexes into
// the list. A tie goes to the shorter path. Nothing typed matches every
// file, shortest path first.
size_t filelist_match(const FileList *list, const char *typed, size_t *best, size_t max);

#ifdef __cplusplus
}
#endif

#endif
