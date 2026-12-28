// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextConfig.h
//
//	PURPOSE:	How a file is meant to be laid out, as its .editorconfig
//				files say, or the file itself: what its lines are indented
//				with, its line breaks, and whether whitespace may end a line.
//				Per file, not the app's settings: what this leaves unknown,
//				they decide.
//
#ifndef NEATPAD_TEXTCONFIG_INCLUDED
#define NEATPAD_TEXTCONFIG_INCLUDED

#include <stdint.h>

// Unknown: nothing says
#define TEXTCONFIG_UNKNOWN 0

// What a file's lines are indented with
#define TEXTCONFIG_TABS   1
#define TEXTCONFIG_SPACES 2

// Whether whitespace at a line's end is to go, or may stay
#define TEXTCONFIG_TRIM 1
#define TEXTCONFIG_KEEP 2

typedef struct TextConfig
{
    int      indent;    // TEXTCONFIG_TABS or TEXTCONFIG_SPACES
    uint32_t lineBreak; // TXL_CRLF, TXL_LF or TXL_CR
    int      trailing;  // TEXTCONFIG_TRIM or TEXTCONFIG_KEEP
} TextConfig;

#ifdef __cplusplus
#include "../TextDocument/sequence.h"

class TextDocument;

//
//	A document's configuration. The first line's ending is its line break.
//	Discovering, what its .editorconfig files say comes first; then, for its
//	indentation, its first 64 KB: what most lines start with, a tab, or two
//	spaces or more (one space is a block comment's " * ", not an indent).
//
TextConfig GetTextConfig(TextDocument &document, const seqfilechar *filename, bool discover);

// What a file's .editorconfig files say about it (EditorConfig.cpp)
TextConfig ReadEditorConfig(const seqfilechar *filename);
#endif

#endif
