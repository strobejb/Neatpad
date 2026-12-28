// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextConfig.h
//
//	PURPOSE:	How a file is meant to be laid out, as far as the file itself
//				says: what its lines are indented with, and its line breaks.
//				Per file, not the app's settings: what this leaves unknown,
//				they decide.
//
#ifndef NEATPAD_TEXTCONFIG_INCLUDED
#define NEATPAD_TEXTCONFIG_INCLUDED

#include <stdint.h>

// What a file's lines are indented with
#define TEXTCONFIG_UNKNOWN 0
#define TEXTCONFIG_TABS    1
#define TEXTCONFIG_SPACES  2

typedef struct TextConfig
{
    int      indent;    // TEXTCONFIG_*
    uint32_t lineBreak; // TXL_CRLF, TXL_LF or TXL_CR: 0 where unknown
} TextConfig;

#ifdef __cplusplus
class TextDocument;

//
//	A document's configuration, from its first 64 KB: the indentation most of
//	its lines have, a tab, or two spaces or more (one space is a block
//	comment's " * ", not an indent), and the first line's ending
//
TextConfig GetTextConfig(TextDocument &document);
#endif

#endif
