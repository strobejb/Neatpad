// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextViewClipboard.cpp
//
//	PURPOSE:	Basic clipboard support for TextView, through its host. With
//				nothing selected, cut and copy take the caret's line, marked on
//				the clipboard as whole lines, which paste above a line.
//
//	NOTES:		www.catch22.net
//

#include "TextViewInternal.h"

//
//	Paste the clipboard's text. Whole lines, as copying with nothing selected
//	puts there, go above the caret's line, unless there's a selection, which
//	they replace as any text does.
//
bool TextView::OnPaste()
{
	if(m_nEditMode == MODE_READONLY)
		return false;

	return m_pHost->ReadClipboard([&](const tchar_t *szText, size_t length, bool lines)
	{
		uint32_t textlen = (uint32_t)length;

		if(lines && SelectionSize() == 0 && PasteLines(szText, length))
			return;

		EnterText((tchar_t *)szText, textlen);

		if(textlen > 1)
			m_pTextDoc->undo_group_break();
	}) ? true : false;
}

//
//	Copy the selected text to the clipboard, or with nothing selected, the
//	caret's line, as whole lines
//
bool TextView::OnCopy()
{
	TextCoord	selStart, selEnd;
	size_w		sellen;
	bool		lines = false;
	bool		addBreak;

	if(!GetSelection(&selStart, &selEnd))
	{
		if(!m_pTextDoc->coord_from_pos(m_cursorPos, &selStart))
			return false;

		selEnd   = selStart;
		selStart = TextCoord();

		m_pTextDoc->coord_from_pos(selEnd.line_begin, &selStart);
		m_pTextDoc->coord_from_pos(selEnd.line_next, &selEnd);
		lines = true;
	}

	// a last line without a line break gets one, so it pastes as a line
	addBreak = lines;

	// a byte never decodes to more than one UTF-16 unit, or three UTF-8 ones (as
	// U+FFFD), so this is always enough room
	sellen = (selEnd - selStart) * (TCHAR_UTF8 ? 3 : 1) + (addBreak ? 2 : 0);

	// reader.read takes a uint32_t, and (sellen + 1) units must not overflow the
	// allocation size (a 32-bit size_t on Win32 wraps at 2GB of text)
	if(sellen > (size_w)UINT32_MAX || sellen >= (size_w)((size_t)-1 / sizeof(tchar_t)))
		return false;

	uint32_t len = (uint32_t)sellen;

	return m_pHost->WriteClipboard(len, [&](tchar_t *ptr) -> size_t
	{
		TextReader reader = m_pTextDoc->text_from_range(selStart, selEnd);
		size_t     read   = reader.read(ptr, len);

		if(addBreak && (read == 0 || (ptr[read - 1] != '\n' && ptr[read - 1] != '\r')))
		{
			if(m_nCRLFMode != TXL_LF)
				ptr[read++] = '\r';

			if(m_nCRLFMode != TXL_CR)
				ptr[read++] = '\n';
		}

		return read;
	}, lines) ? true : false;
}

//
//	Remove the selection and copy it to the clipboard, or with nothing
//	selected, the caret's line
//
bool TextView::OnCut()
{
	bool success = false;

	if(m_nEditMode == MODE_READONLY)
		return false;

	if(SelectionSize() > 0)
	{
		// copy selected text to clipboard then erase current selection
		success = OnCopy();
		success = success && ForwardDelete();
	}
	else
	{
		success = OnCopy() && CutLine();
	}

	return success;
}

//
//	The caret's line gone, cut: the caret keeps its column, on the line that
//	takes its place. A last line goes with the line break before it.
//
bool TextView::CutLine()
{
	TextCoord line;
	size_w    lineno;
	size_w    column = m_cursorPos.column;

	if(!m_pTextDoc->coord_from_pos(m_cursorPos, &line) || !LineFromPos(line, &lineno))
		return false;

	TextPos from = line.line_begin;
	TextPos to   = line.line_next;

	if(to.byte_offset == m_pTextDoc->byte_length() && lineno > 0)
	{
		// the line before it, to its end, without its line break
		TextCoord              above;
		std::vector<tchar_t>   text;
		uint32_t               units;

		if(!m_pTextDoc->coord_from_pos(TextPos(from.byte_offset - 1), &above))
			return false;

		text.resize((size_t)(above.line_next - above.line_begin) * 3 + 1);
		units = m_pTextDoc->getline(above, text.data(), (uint32_t)text.size());

		while(units > 0 && (text[units - 1] == '\n' || text[units - 1] == '\r'))
			units--;

		if(!m_pTextDoc->coord_from_line_pos(&above, units, &line))
			return false;

		from = line;
		lineno--;
	}

	if(to.byte_offset == from.byte_offset)
		return false;

	ReplaceLines(from, to, 0, 0);
	PlaceCaret(lineno, column, lineno, column);
	return true;
}

//
//	Whole lines, pasted above the caret's line: the caret stays with its text,
//	so pasting again pastes another copy above it
//
bool TextView::PasteLines(const tchar_t *text, size_t length)
{
	std::basic_string<tchar_t> lines(text, length);
	TextCoord                  line;
	size_w                     lineno;
	size_w                     column = m_cursorPos.column;
	size_w                     count  = 0;

	if(length == 0 || !m_pTextDoc->coord_from_pos(m_cursorPos, &line) || !LineFromPos(line, &lineno))
		return false;

	// lines from elsewhere end with a line break too
	if(lines.back() != '\n' && lines.back() != '\r')
		lines += m_nCRLFMode == TXL_LF ? TSTR("\n") : m_nCRLFMode == TXL_CR ? TSTR("\r") : TSTR("\r\n");

	for(size_t i = 0; i < lines.size(); i++)
	{
		if(lines[i] == '\n' || (lines[i] == '\r' && (i + 1 == lines.size() || lines[i + 1] != '\n')))
			count++;
	}

	ReplaceLines(line.line_begin, line.line_begin, lines.data(), lines.size());
	PlaceCaret(lineno + count, column, lineno + count, column);
	return true;
}

//
//	Remove the current selection
//
bool TextView::OnClear()
{
	bool success = false;

	if(m_nEditMode == MODE_READONLY)
		return false;

	if(SelectionSize() > 0)
	{
		ForwardDelete();
		success = true;
	}

	return success;
}

