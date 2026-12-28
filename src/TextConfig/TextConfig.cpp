// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextConfig.cpp
//
//	PURPOSE:	How a file is meant to be laid out (TextConfig.h)
//
//	NOTES:		www.catch22.net
//

#include <algorithm>
#include <vector>

#include "../TextDocument/TextDocument.h"
#include "TextConfig.h"

// Bytes of a document read to find how it's indented
#define INDENT_SAMPLE (64 * 1024)

namespace
{
bool IsWhite(tchar_t ch)
{
    return ch == ' ' || ch == '\t';
}

// What most of the lines are indented with; blank lines don't count
int DetectIndent(const tchar_t *text, size_t length)
{
    int tabs   = 0;
    int spaces = 0;

    for (size_t start = 0; start < length;)
    {
        size_t end    = start;
        size_t indent = start;

        while (end < length && text[end] != '\r' && text[end] != '\n')
            end++;

        while (indent < end && IsWhite(text[indent]))
            indent++;

        if (indent < end && text[start] == '\t')
            tabs++;
        else if (indent < end && indent - start >= 2 && text[start] == ' ' && text[start + 1] == ' ')
            spaces++;

        start = end + 1;
    }

    if (tabs == spaces)
        return TEXTCONFIG_UNKNOWN;

    return tabs > spaces ? TEXTCONFIG_TABS : TEXTCONFIG_SPACES;
}
}

TextConfig GetTextConfig(TextDocument &document, const seqfilechar *filename, bool discover)
{
    TextConfig config = {};
    TextCoord  first;

    if (discover && filename)
        config = ReadEditorConfig(filename);

    if (config.lineBreak == 0 && document.coord_from_pos(TextPos(0), &first))
        config.lineBreak = document.linebreak_from_coord(&first);

    if (discover && config.indent == TEXTCONFIG_UNKNOWN)
    {
        size_w               length = std::min(document.byte_length(), (size_w)INDENT_SAMPLE);
        std::vector<tchar_t> sample((size_t)length * (TCHAR_UTF8 ? 3 : 1) + 1);
        TextReader           reader = document.text_from_range(TextPos(0), TextPos(length));
        uint32_t             units  = reader.read(sample.data(), (uint32_t)sample.size());

        config.indent = DetectIndent(sample.data(), units);
    }

    return config;
}
