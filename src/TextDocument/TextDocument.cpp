// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		TextDocument.cpp
//
//	PURPOSE:	Basic implementation of a text data-sequence class
//
//	NOTES:		www.catch22.net
//

#include <limits.h>
#include <string.h>
#include "TextDocument.h"
#include "TextRegex.h"
#include "SaveFile.h"
#include "sequence_state.h"
#include "Unicode.h"

//
//	The byte-order marks that identify a file's encoding, as the bytes that
//	start the file
//
struct BOM_LOOKUP
{
	uint8_t		  bom[4];
	uint32_t	  len;
	TEXT_ENCODING encoding;
};

static const BOM_LOOKUP BOMLOOK[] =
{
	// define longest headers first
	{ { 0xFF, 0xFE, 0x00, 0x00 }, 4, NCP_UTF32   },
	{ { 0x00, 0x00, 0xFE, 0xFF }, 4, NCP_UTF32BE },
	{ { 0xEF, 0xBB, 0xBF },       3, NCP_UTF8    },
	{ { 0xFE, 0xFF },             2, NCP_UTF16BE },
	{ { 0xFF, 0xFE },             2, NCP_UTF16   },
	{ { 0 },                      0, NCP_ASCII   },
};

//
//	What TextDocument needs to know about each encoding
//
struct TEXT_ENCODING_INFO
{
	TEXT_ENCODING encoding;
	uint32_t	  code_unit_bits;
	bool		  fixed_width;

	// TextDocument character offsets are UTF-16 code units.
	bool		  byte_offset_equals_char_offset;
};

static const TEXT_ENCODING_INFO ENCODINGINFO[] =
{
	{ NCP_ASCII,   8,  true,  true  },
	{ NCP_UTF8,    8,  false, false },
	{ NCP_UTF16,  16, true,  false },
	{ NCP_UTF16BE,16, true,  false },
	{ NCP_UTF32,  32, true,  false },
	{ NCP_UTF32BE,32, true,  false },
};

static const TEXT_ENCODING_INFO * encoding_info(TEXT_ENCODING encoding)
{
	for(size_t i = 0; i < sizeof(ENCODINGINFO) / sizeof(ENCODINGINFO[0]); i++)
	{
		if(ENCODINGINFO[i].encoding == encoding)
			return &ENCODINGINFO[i];
	}

	return &ENCODINGINFO[0];
}

static sequence::line_scan_mode line_scan_mode_from_encoding(TEXT_ENCODING encoding)
{
	switch(encoding)
	{
	case NCP_UTF16:
		return sequence::line_scan_utf16le;

	case NCP_UTF16BE:
		return sequence::line_scan_utf16be;

	case NCP_UTF32:
		return sequence::line_scan_utf32le;

	case NCP_UTF32BE:
		return sequence::line_scan_utf32be;

	case NCP_UTF8:
		return sequence::line_scan_utf8;

	case NCP_ASCII:
	default:
		return sequence::line_scan_bytes;
	}
}

//
//	TextDocument constructor
//
TextDocument::TextDocument()
{
//	buffer			= 0;

	m_nFileFormat		= NCP_UTF8;
	m_nHeaderSize		= 0;
	m_fBom				= false;
	m_nInMemoryLimit	= 0;

	// empty and ready to edit, before any file is opened
	clear();
}

//
//	TextDocument destructor
//
TextDocument::~TextDocument()
{
	clear();
}

//
//	The byte-order mark of an encoding, or the empty entry that ends BOMLOOK
//	for an encoding without one
//
static const BOM_LOOKUP * bom_for(TEXT_ENCODING encoding)
{
	const BOM_LOOKUP *bom = BOMLOOK;

	while(bom->len && bom->encoding != encoding)
		bom++;

	return bom;
}

static bool known_encoding(TEXT_ENCODING encoding)
{
	return encoding_info(encoding)->encoding == encoding;
}

//
//	Initialize the TextDocument with the specified file
//
bool TextDocument::init(const seqfilechar *filename, bool read_only)
{
	clear();

	if(!m_seq.open(filename, read_only, m_nInMemoryLimit))
		return false;

    m_recoverySource = filename;
    // try to detect if this is an ascii/unicode/utf8 file
	m_nFileFormat = detect_file_format(&m_nHeaderSize);
	m_fBom = m_nHeaderSize > 0;
	m_seq.set_line_scan_mode(line_scan_mode_from_encoding(m_nFileFormat));
	m_seq.index_lines(0, min_of(m_seq.size(), OPEN_INDEX_LENGTH));
	return true;
}

void TextDocument::set_in_memory_limit(size_w bytes)
{
	m_nInMemoryLimit = bytes;
}

bool TextDocument::read_only() const
{
	return m_seq.read_only();
}

bool TextDocument::grow(size_w *added)
{
	return m_seq.grow(added);
}

//
//	Initialize the TextDocument with a file in the given encoding, whatever its
//	byte-order mark says. The encoding's own byte-order mark is skipped.
//
bool TextDocument::init(const seqfilechar *filename, TEXT_ENCODING encoding)
{
	const BOM_LOOKUP *bom = bom_for(encoding);
	uint8_t header[4] = { 0 };

	if(!known_encoding(encoding) || !init(filename))
		return false;

	if(m_nFileFormat != encoding)
	{
		m_seq.render(0, header, 4);

		m_nFileFormat = encoding;
		m_nHeaderSize = m_seq.size() >= bom->len && memcmp(header, bom->bom, bom->len) == 0 ? bom->len : 0;
		m_fBom = m_nHeaderSize > 0;
		m_seq.set_line_scan_mode(line_scan_mode_from_encoding(m_nFileFormat));
		m_seq.index_lines(0, min_of(m_seq.size(), OPEN_INDEX_LENGTH));
	}

	return true;
}

//
//	Save the document to a file. Kept in the encoding it was read in, with its
//	line breaks, its bytes are written as they are - after the encoding's own
//	byte-order mark, if wanted, rather than the one they were read with - and
//	the undo history carries on. Otherwise the text is converted as it's written.
//
bool TextDocument::save(const seqfilechar *filename, TEXT_ENCODING encoding, bool bom, uint32_t linebreak)
{
	const BOM_LOOKUP *header = bom_for(bom ? encoding : NCP_ASCII);	// ASCII has none
	bool  same_encoding = encoding == m_nFileFormat && linebreak == 0;
	SaveFile file;

	if(!known_encoding(encoding) || !file.open(filename) || !file.write(header->bom, header->len))
		return false;

	// does the destination encoding match this open file's encoding?
	if(same_encoding)
	{
		size_w length = m_seq.size() - m_nHeaderSize;

		if(m_seq.render(m_nHeaderSize, [&file](const seqchar *block, size_t blocklen) { return file.write(block, blocklen); }, length) != length)
			return false;
	}
	// otherwise convert
	else if(!write_converted(file, encoding, linebreak))
	{
		return false;
	}

	if(!file.commit())
		return false;

	if(same_encoding)
	{
		m_seq.mark_saved();
		m_fBom = header->len > 0;
	}

	return true;
}

bool TextDocument::has_bom()
{
	return m_fBom;
}

// Prepend encoding/BOM metadata to the view metadata already attached to out.
// The document header is four uint32_t values; supported targets are little-endian.
bool TextDocument::save_state(state_writer &out) const
{
    try
    {
        const uint32_t       fields[]       = {(uint32_t)m_nFileFormat, (uint32_t)m_nHeaderSize, m_fBom ? 1U : 0U, 0};
        std::vector<uint8_t> previous       = out.get_context();
        auto                 previousSource = out.get_original_file();
        std::vector<uint8_t> context(sizeof(fields));

        memcpy(context.data(), fields, sizeof(fields));
        context.insert(context.end(), previous.begin(), previous.end());
        out.set_context(context);
        out.set_original_file(m_recoverySource);

        bool saved = m_seq.save_state(out);
        out.set_context(previous);
        out.set_original_file(previousSource);

        return saved;
    }
    catch (...)
    {
        return false;
    }
}

// Loaded into a new TextDocument by the view; it adopts the document only
// after its encoding, state and view context have all been validated.
bool TextDocument::load_state(state_reader &in)
{
    std::vector<uint8_t> context;
    uint32_t             fields[4];

    if (!in.read_context(context) || context.size() < sizeof(fields))
        return false;

    memcpy(fields, context.data(), sizeof(fields));

    TEXT_ENCODING format = (TEXT_ENCODING)fields[0];

    if (!known_encoding(format) || (fields[1] && fields[1] != bom_for(format)->len) || fields[2] > 1 || fields[3] ||
        !m_seq.load_state(in))
        return false;

    if (fields[1] > m_seq.size())
        return false;

    if (fields[1])
    {
        seqchar header[4];
        if (m_seq.render(0, header, fields[1]) != fields[1] || memcmp(header, bom_for(format)->bom, fields[1]))
            return false;
    }
    m_nFileFormat = format;
    m_nHeaderSize = (int)fields[1];
    m_fBom        = fields[2] != 0;
    m_seq.set_line_scan_mode(line_scan_mode_from_encoding(format));
    m_seq.index_lines(0, min_of(m_seq.size(), MEM_BLOCK_SIZE));

    return true;
}

//
//	From the unicode.org FAQ:
//
//	00 00 FE FF			UTF-32, big-endian 
//	FF FE 00 00			UTF-32, little-endian 
//	FE FF				UTF-16, big-endian 
//	FF FE				UTF-16, little-endian 
//	EF BB BF			UTF-8 
//
//	Match the first x bytes of the file against the
//  Byte-Order-Mark (BOM) lookup table. Without one, the file is UTF-8 if its
//	start is valid UTF-8 - which plain ASCII is - and ANSI otherwise.
//
TEXT_ENCODING TextDocument::detect_file_format(int *headersize)
{
	uint8_t header[4] = { 0 };
	m_seq.render(0, header, 4);

	for(int i = 0; BOMLOOK[i].len; i++)
	{
		if(m_seq.size() >= BOMLOOK[i].len &&
		   memcmp(header, BOMLOOK[i].bom, BOMLOOK[i].len) == 0)
		{
			*headersize = BOMLOOK[i].len;
			return BOMLOOK[i].encoding;
		}
	}

	*headersize = 0;

	// The start is the first block, which opening the file has already read
	// to count its lines. A character the block cuts short isn't an error:
	// the rest of it follows.
	size_w sample = min_of(m_seq.size(), MEM_BLOCK_SIZE);
	std::vector<uint8_t> start((size_t)sample);

	m_seq.render(0, start.data(), sample);

	size_t whole = sample < m_seq.size() ? utf8_complete_length(start.data(), (size_t)sample) : (size_t)sample;

	return utf8_is_valid(start.data(), whole) ? NCP_UTF8 : NCP_ASCII;
}


//
//	Empty the data-TextDocument
//
bool TextDocument::clear()
{
	m_seq.clear();
	m_seq.init();
    m_recoverySource.clear();

    // a new document is UTF-8, without a byte-order mark
	m_nFileFormat = NCP_UTF8;
	m_nHeaderSize = 0;
	m_fBom		  = false;
	m_seq.set_line_scan_mode(line_scan_mode_from_encoding(m_nFileFormat));
	return true;
}

//
//	The UTF-32 value of the character that starts raw data in an encoding.
//	Returns the bytes it takes, or 0 if they aren't all there.
//
static size_t decode_raw_char(TEXT_ENCODING encoding, const uint8_t *rawdata, size_t lenbytes, uint32_t *pch32)
{
	switch(encoding)
	{
	case NCP_ASCII:
		{
			UTF16  ch16;
			size_t len16 = 1;

			ascii_to_utf16(rawdata, 1, &ch16, &len16);
			*pch32 = ch16;
			return 1;
		}

	case NCP_UTF16:
		return utf16_to_utf32_char(rawdata, lenbytes, pch32);

	case NCP_UTF16BE:
		return utf16be_to_utf32_char(rawdata, lenbytes, pch32);

	case NCP_UTF8:
		return utf8_to_utf32(rawdata, lenbytes, pch32);

	case NCP_UTF32:
		return utf32_to_utf32_char(rawdata, lenbytes, pch32);

	case NCP_UTF32BE:
		return utf32be_to_utf32_char(rawdata, lenbytes, pch32);

	default:
		return 0;
	}
}

//
//	Return a UTF-32 character value
//
size_w TextDocument::decode_char(size_w offset, size_t lenbytes, uint32_t *pch32)
{
//	uint8_t	*rawdata   = (uint8_t *)(buffer + offset + m_nHeaderSize);
	uint8_t	rawdata[16];
	size_w	rendered;

	lenbytes = min_of(sizeof(rawdata), lenbytes);
	rendered = m_seq.render(offset + m_nHeaderSize, rawdata, lenbytes);
	lenbytes = min_of(lenbytes, (size_t)rendered);

	if(lenbytes == 0 || pch32 == 0)
		return 0;

	return decode_raw_char(m_nFileFormat, rawdata, lenbytes, pch32);
}

//
//	Return the UTF-32 character value that ends at the specified offset,
//	without reading back past lower_bound
//
//	returns the number of bytes the character occupies
//
size_w TextDocument::decode_prev_char(size_w offset, size_w lower_bound, uint32_t *pch32)
{
	uint8_t	rawdata[4];
	size_t	lenbytes;

	if(offset <= lower_bound || pch32 == 0)
		return 0;

	// no character is longer than 4 bytes in any encoding
	lenbytes = (size_t)min_of(offset - lower_bound, (size_w)sizeof(rawdata));

	if(m_seq.render(offset - lenbytes + m_nHeaderSize, rawdata, lenbytes) != lenbytes)
		return 0;

	switch(m_nFileFormat)
	{
	case NCP_ASCII:
		return decode_char(offset - 1, 1, pch32);

	case NCP_UTF8:
		return utf8_to_utf32_prev(rawdata, lenbytes, pch32);

	case NCP_UTF16:
		return utf16_to_utf32_prev(rawdata, lenbytes, pch32);

	case NCP_UTF16BE:
		return utf16be_to_utf32_prev(rawdata, lenbytes, pch32);

	// fixed-width, so only a whole unit will do
	case NCP_UTF32:
		return lenbytes == 4 ? utf32_to_utf32_char(rawdata, lenbytes, pch32) : 0;

	case NCP_UTF32BE:
		return lenbytes == 4 ? utf32be_to_utf32_char(rawdata, lenbytes, pch32) : 0;

	default:
		return 0;
	}
}

//
//	Fetch a buffer of UTF-16 text from the specified byte offset - 
//  returns the number of characters stored in buf
//
//	Depending on how Neatpad was compiled (UNICODE vs ANSI) this function
//  will always return text in the "native" format - i.e. Unicode or Ansi -
//  so the necessary conversions will take place here.
//
//  TODO: make sure the CR/LF is always fetched in one go
//        make sure utf-16 surrogates kept together
//		  make sure that combining chars kept together
//		  make sure that bidirectional text kep together (will be *hard*) 
//
//	offset   - uint8_t offset within underlying data sequence
//	lenbytes - max number of bytes to process (i.e. to limit to a line)
//  buf		 - UTF16/ASCII output buffer
//	plen	 - [in] - length of buffer, [out] - number of code-units stored
//
//	returns  - number of bytes processed
//
size_w TextDocument::decode_text(size_w offset, size_w lenbytes, tchar_t *buf, uint32_t *buflen)
{
//	uint8_t	*rawdata = (uint8_t *)(buffer + offset + m_nHeaderSize);

	uint32_t chars_copied = 0;
	size_w bytes_processed = 0;

	if(offset >= m_seq.size())
	{
		*buflen = 0;
		return 0;
	}

	while(lenbytes > 0 && *buflen > 0)
	{
		uint8_t   rawdata[0x100];
		size_w rawlen = min_of(lenbytes, (size_w)sizeof(rawdata));
		size_w rendered;

		// get next block of data from the piece-table
		rendered = m_seq.render(offset + m_nHeaderSize, rawdata, rawlen);

		if(rendered == 0)
			break;

		// with more of the range to come, end the block on a whole character
		// rather than decode one cut short by the block
		if(rendered == rawlen && rawlen < lenbytes)
		{
			size_t whole = rawdata_complete_length(rawdata, (size_t)rendered);

			if(whole > 0)
				rendered = whole;
		}

		// convert to tchar_t text
		size_t tmplen = *buflen;
		rawlen = rawdata_to_text(rawdata, (size_t)rendered, buf, &tmplen);

		// Stop before consuming a raw character that will not fit in the output buffer.
		if(rawlen == 0 && tmplen == 0)
			break;

		lenbytes		-= rawlen;
		offset			+= rawlen;
		bytes_processed += rawlen;

		buf				+= tmplen;
		*buflen			-= (uint32_t)tmplen;
		chars_copied	+= (uint32_t)tmplen;
	}

	// A UTF-16 file is copied to UTF-16 text a unit at a time, so a full buffer
	// can end between the halves of a pair: leave the first half for next time.
	// (Everything else converts only whole characters.)
	if(!TCHAR_UTF8 && (m_nFileFormat == NCP_UTF16 || m_nFileFormat == NCP_UTF16BE) && chars_copied > 0 &&
	   lenbytes >= sizeof(UTF16))
	{
		uint32_t ch32;

		if(decode_char(offset - sizeof(UTF16), 2 * sizeof(UTF16), &ch32) == 2 * sizeof(UTF16))
		{
			chars_copied	-= 1;
			bytes_processed -= sizeof(UTF16);
		}
	}

	*buflen = chars_copied;
	return bytes_processed;
}

TEXT_ENCODING TextDocument::getformat()
{
	return m_nFileFormat;
}

//
//	The bytes in one code unit of the file's encoding
//
size_w TextDocument::code_unit_size()
{
	return encoding_info(m_nFileFormat)->code_unit_bits / 8;
}

//
//	Length of the document in bytes, excluding any BOM/header
//
size_w TextDocument::byte_length()
{
	return m_seq.size() - m_nHeaderSize;
}

size_w TextDocument::file_length()
{
	return m_seq.size();
}

TextReader TextDocument::text_from_range(TextPos from, TextPos to)
{
	return TextReader(this, min_of(from, to), max_of(from, to));
}

TextReader::TextReader()
	: m_doc(0)
{
}

TextReader::TextReader(TextDocument *doc, TextPos from, TextPos to)
	: m_doc(doc), m_pos(from), m_end(to)
{
}

uint32_t TextReader::read(tchar_t *buf, uint32_t buflen)
{
	size_w bytes;

	if(at_end())
		return 0;

	bytes = m_doc->decode_text(m_pos.byte_offset, m_end - m_pos, buf, &buflen);
	m_pos = TextPos(m_pos.byte_offset + bytes);

	return buflen;
}

TextPos TextReader::pos() const
{
	return m_pos;
}

bool TextReader::at_end() const
{
	return m_doc == 0 || m_pos >= m_end;
}

//
//	Retrieve the whole of a coordinate's line
//
uint32_t TextDocument::getline(const TextCoord &line, tchar_t *buf, uint32_t buflen)
{
	size_w begin     = line.line_begin.byte_offset;
	size_w len_bytes = line.line_next >= line.line_begin ? line.line_next - line.line_begin : 0;

	if(begin + len_bytes > byte_length())
		len_bytes = byte_length() - begin;

	decode_text(begin, len_bytes, buf, &buflen);
	return buflen;
}

// Compare raw byte ranges, then translate just the visible inserted text to
// UTF-16 columns. The sequence owns the saved baseline and comparison cache.
uint32_t TextDocument::line_diff(const TextCoord &line, const std::function<void(size_w, size_w)> &inserted,
                                 size_w columns)
{
    size_w   begin   = line.line_begin.byte_offset;
    size_w   next    = line.line_next.byte_offset;
    size_w   shown   = next;
    size_w   decoded = begin;
    size_w   column  = 0;
    bool     bounded = false;
    uint32_t flags   = 0;

    if (begin > next || next > byte_length())
    {
        return false;
    }

    auto compare = [&](const sequence::diff_range &range)
    {
        size_w at    = range.offset <= (size_w)m_nHeaderSize ? 0 : range.offset - m_nHeaderSize;
        size_w end   = range.offset + range.inserted;
        size_w first = max_of(range.offset, begin + m_nHeaderSize);
        size_w last  = min_of(end, next + m_nHeaderSize);

        if (first < last)
        {
            flags |= diff_inserted;

            if (inserted)
            {
                if (!bounded && columns != (size_w)-1)
                {
                    shown   = begin + min_of(count_chars(begin, &columns), next - begin);
                    bounded = true;
                }

                if (first < shown + m_nHeaderSize)
                {
                    last = min_of(last, shown + m_nHeaderSize);

                    size_w from   = first - m_nHeaderSize;
                    size_w length = count_code_units(from, last - first);

                    column += count_code_units(decoded, from - decoded);

                    if (length)
                    {
                        inserted(column, length);
                    }

                    column  += length;
                    decoded  = last - m_nHeaderSize;
                }
            }
        }

        // EOF belongs to this line only when it has no final line break.
        // Reading that last code unit avoids decoding a long line's prefix.
        if (range.erased && at >= begin &&
            (at < next || (at == next && next == byte_length() && !linebreak_from_coord(&line))))
        {
            flags |= at == byte_length() && at > begin ? diff_erased_after : diff_erased_before;
        }

        return true;
    };

    m_seq.diff(begin + m_nHeaderSize, next - begin, compare);

    return flags;
}

//
//	Convert raw data in an encoding to UTF-8, as many whole characters as fit.
//	A broken character becomes U+FFFD.
//
//	utf8len	- [in/out]	on input holds size of utf8str buffer,
//						on output holds number of bytes stored
//
//	returns bytes processed from rawdata
//
static size_t decode_utf8(TEXT_ENCODING encoding, const uint8_t *rawdata, size_t rawlen, UTF8 *utf8str, size_t *utf8len)
{
	size_t used   = 0;
	size_t stored = 0;

	while(used < rawlen)
	{
		uint32_t ch32;
		UTF8     ch8[4];
		size_t   len   = decode_raw_char(encoding, rawdata + used, rawlen - used, &ch32);
		size_t   len8;

		if(len == 0)
			break;

		len8 = utf32_to_utf8(ch8, sizeof(ch8), ch32);

		if(len8 == 0 || stored + len8 > *utf8len)
			break;

		memcpy(utf8str + stored, ch8, len8);
		stored += len8;
		used   += len;
	}

	*utf8len = stored;
	return used;
}

//
//	Convert the RAW buffer in underlying file-format to tchar_t text
//
//
//	textlen	- [in/out]	on input holds size of text buffer,
//						on output holds number of units stored
//
//	returns bytes processed from rawdata
//
size_t TextDocument::rawdata_to_text(uint8_t *rawdata, size_t rawlen, tchar_t *text, size_t *textlen)
{
	UTF16  *utf16str = (UTF16 *)text;
	size_t *utf16len = textlen;

	if(TCHAR_UTF8)
		return decode_utf8(m_nFileFormat, rawdata, rawlen, (UTF8 *)text, textlen);

	switch(m_nFileFormat)
	{
	// convert from ANSI->UNICODE
	case NCP_ASCII:
		return ascii_to_utf16(rawdata, rawlen, (UTF16 *)utf16str, utf16len);
		
	case NCP_UTF8:
		return utf8_to_utf16(rawdata, rawlen, (UTF16 *)utf16str, utf16len);

	// already unicode, do a straight memory copy
	case NCP_UTF16:
		rawlen /= sizeof(UTF16);
		return copy_utf16((UTF16 *)rawdata, rawlen, (UTF16 *)utf16str, utf16len) * sizeof(UTF16);

	// need to convert from big-endian to little-endian
	case NCP_UTF16BE:
		rawlen /= sizeof(UTF16);
		return swap_utf16((UTF16 *)rawdata, rawlen, (UTF16 *)utf16str, utf16len) * sizeof(UTF16);

	case NCP_UTF32:
		return utf32le_to_utf16(rawdata, rawlen, (UTF16 *)utf16str, utf16len);

	case NCP_UTF32BE:
		return utf32be_to_utf16(rawdata, rawlen, (UTF16 *)utf16str, utf16len);

	// error! we should *never* reach this point
	default:
		*utf16len = 0;
		return 0;
	}
}

//
//	The length of the RAW buffer up to the end of its last whole character, so
//	that text can be converted a block at a time without splitting a character
//	between two blocks
//
size_t TextDocument::rawdata_complete_length(uint8_t *rawdata, size_t rawlen)
{
	switch(m_nFileFormat)
	{
	case NCP_UTF8:
		return utf8_complete_length(rawdata, rawlen);

	// whole code units: to UTF-16 text, the halves of a surrogate pair convert
	// separately; to UTF-8, a pair is one character, so it stays whole
	case NCP_UTF16:
	case NCP_UTF16BE:
		{
			size_t  len  = rawlen & ~(size_t)1;
			uint8_t high = len < 2 ? 0 : rawdata[m_nFileFormat == NCP_UTF16 ? len - 1 : len - 2];

			if(TCHAR_UTF8 && high >= 0xD8 && high <= 0xDB)
				len -= 2;

			return len;
		}

	case NCP_UTF32:
	case NCP_UTF32BE:
		return rawlen & ~(size_t)3;

	case NCP_ASCII:
	default:
		return rawlen;
	}
}

//
//	A character in an encoding's raw form, in out. Returns the bytes it takes.
//	What the encoding can't hold becomes '?' in ASCII (Latin-1) and U+FFFD in
//	the others.
//
static size_t encode_raw_char(TEXT_ENCODING encoding, uint32_t ch32, uint8_t out[4])
{
	if(ch32 > UNI_MAX_LEGAL_UTF32 || (ch32 >= UNI_SUR_HIGH_START && ch32 <= UNI_SUR_LOW_END))
		ch32 = UNI_REPLACEMENT_CHAR;

	switch(encoding)
	{
	case NCP_ASCII:
		out[0] = ch32 < 0x100 ? (uint8_t)ch32 : '?';
		return 1;

	case NCP_UTF8:
		return utf32_to_utf8(out, 4, ch32);

	case NCP_UTF16:
	case NCP_UTF16BE:
		{
			uint32_t units[2] = { ch32, 0 };
			size_t   count    = 1;

			if(ch32 > UNI_MAX_BMP)
			{
				units[0] = UNI_SUR_HIGH_START + ((ch32 - 0x10000) >> 10);
				units[1] = UNI_SUR_LOW_START + ((ch32 - 0x10000) & 0x3FF);
				count    = 2;
			}

			for(size_t i = 0; i < count; i++)
			{
				uint8_t lo = (uint8_t)units[i];
				uint8_t hi = (uint8_t)(units[i] >> 8);

				out[i * 2]     = encoding == NCP_UTF16 ? lo : hi;
				out[i * 2 + 1] = encoding == NCP_UTF16 ? hi : lo;
			}

			return count * 2;
		}

	case NCP_UTF32:
	case NCP_UTF32BE:
		for(size_t i = 0; i < 4; i++)
			out[encoding == NCP_UTF32 ? i : 3 - i] = (uint8_t)(ch32 >> (i * 8));

		return 4;

	default:
		return 0;
	}
}

//
//	Converts UTF-8 text to an encoding's RAW format, as many whole characters
//	as fit
//
//	returns number of bytes processed from utf8str
//
static size_t encode_utf8(TEXT_ENCODING encoding, const UTF8 *utf8str, size_t utf8len, uint8_t *rawdata, size_t *rawlen)
{
	size_t used   = 0;
	size_t stored = 0;

	while(used < utf8len)
	{
		uint32_t ch32;
		uint8_t  out[4];
		size_t   len    = utf8_to_utf32(utf8str + used, utf8len - used, &ch32);
		size_t   outlen = encode_raw_char(encoding, ch32, out);

		if(len == 0 || outlen == 0 || stored + outlen > *rawlen)
			break;

		memcpy(rawdata + stored, out, outlen);
		stored += outlen;
		used   += len;
	}

	*rawlen = stored;
	return used;
}

//
//	Converts tchar_t text to an encoding's RAW format
//	(i.e. UTF-16 -> UTF-8
//		  UTF-16 -> UTF-32 etc)
//
//	returns number of units processed from text
//
static size_t encode_text(TEXT_ENCODING encoding, const tchar_t *text, size_t textlen, uint8_t *rawdata, size_t *rawlen)
{
	const UTF16 *utf16str = (const UTF16 *)text;
	size_t       utf16len = textlen;

	if(TCHAR_UTF8)
		return encode_utf8(encoding, (const UTF8 *)text, textlen, rawdata, rawlen);

	switch(encoding)
	{
	// convert from UTF16 -> ASCII
	case NCP_ASCII:
		return utf16_to_ascii((const UTF16 *)utf16str, utf16len, rawdata, rawlen);
		
	// convert from UTF16 -> UTF8
	case NCP_UTF8:
		return utf16_to_utf8((const UTF16 *)utf16str, utf16len, rawdata, rawlen);

	// already unicode, do a straight memory copy
	case NCP_UTF16:
		*rawlen /= sizeof(UTF16);
		utf16len = copy_utf16((const UTF16 *)utf16str, utf16len, (UTF16 *)rawdata, rawlen);
		*rawlen *= sizeof(UTF16);
		return utf16len;

	// need to convert from big-endian to little-endian
	case NCP_UTF16BE:
		*rawlen /= sizeof(UTF16);
		utf16len = swap_utf16((const UTF16 *)utf16str, utf16len, (UTF16 *)rawdata, rawlen);
		*rawlen *= sizeof(UTF16);
		return utf16len;

	case NCP_UTF32:
		return utf16_to_utf32le((const UTF16 *)utf16str, utf16len, rawdata, rawlen);

	case NCP_UTF32BE:
		return utf16_to_utf32be((const UTF16 *)utf16str, utf16len, rawdata, rawlen);

	// error! we should *never* reach this point
	default:
		*rawlen = 0;
		return 0;	
	}

}

//
//	Converts tchar_t text to the underlying RAW format of the text-document
//
size_t TextDocument::text_to_rawdata(const tchar_t *text, size_t textlen, uint8_t *rawdata, size_t *rawlen)
{
	return encode_text(m_nFileFormat, text, textlen, rawdata, rawlen);
}

//
//	Make every line break in text the same: linebreak, which is TXL_CR, TXL_LF
//	or TXL_CRLF. dest holds twice length. A CR that ends one piece of text and
//	an LF that starts the next are one CRLF; *after_cr carries that between them.
//
static size_t convert_linebreaks(const tchar_t *text, size_t length, uint32_t linebreak, tchar_t *dest, bool *after_cr)
{
	size_t n = 0;

	for(size_t i = 0; i < length; i++)
	{
		tchar_t ch = text[i];
		bool     lf_of_crlf = ch == '\n' && *after_cr;

		*after_cr = ch == '\r';

		if(lf_of_crlf)
			continue;

		if(ch == '\r' || ch == '\n')
		{
			if(linebreak != TXL_LF)
				dest[n++] = '\r';

			if(linebreak != TXL_CR)
				dest[n++] = '\n';
		}
		else
		{
			dest[n++] = ch;
		}
	}

	return n;
}

//
//	Write the text in another encoding, and with every line break made
//	linebreak (unless that is 0). It goes through tchar_t text, as it's displayed.
//
bool TextDocument::write_converted(SaveFile &file, TEXT_ENCODING encoding, uint32_t linebreak)
{
	const uint32_t CHUNK = 0x4000;

	std::vector<tchar_t> text(CHUNK);
	std::vector<tchar_t> lines(CHUNK * 2);		// each line break can become two
	std::vector<uint8_t>  raw(CHUNK * 2 * 4);	// four bytes a unit at most, as UTF-32
	TextReader reader = text_from_range(TextPos(0), TextPos(byte_length()));
	bool       after_cr = false;

	while(!reader.at_end())
	{
		size_t          len    = reader.read(&text[0], CHUNK);
		const tchar_t *src    = &text[0];
		size_t          rawlen = raw.size();

		// nothing read short of the end: the text can't be read
		if(len == 0)
			return false;

		if(linebreak)
		{
			len = convert_linebreaks(&text[0], len, linebreak, &lines[0], &after_cr);
			src = &lines[0];
		}

		// raw holds the most any encoding makes of it, so it all goes at once
		if(encode_text(encoding, src, len, &raw[0], &rawlen) != len || !file.write(&raw[0], rawlen))
			return false;
	}

	return true;
}

//
//	Make every line break in a range the same, as one edit. Like a converting
//	save, the text goes through tchar_t text, as it's displayed.
//
size_w TextDocument::replace_linebreaks(TextPos from, TextPos to, uint32_t linebreak, TextChange *change)
{
	const uint32_t CHUNK = 0x4000;

	std::vector<tchar_t> text(CHUNK);
	std::vector<tchar_t> lines;
	TextReader reader = text_from_range(from, to);
	bool       after_cr = false;
	size_w     inserted;

	while(!reader.at_end())
	{
		size_t len = reader.read(&text[0], CHUNK);
		size_t at  = lines.size();

		// nothing read short of the end: the text can't be read
		if(len == 0)
			return 0;

		// each line break can become two
		lines.resize(at + len * 2);
		lines.resize(at + convert_linebreaks(&text[0], len, linebreak, &lines[at], &after_cr));
	}

	undo_group_begin();
	inserted = replace_text(from, to, lines.data(), (uint32_t)lines.size(), change);
	undo_group_end();

	return inserted;
}

//
//	Insert tchar_t text at specified uint8_t offset
//
//	returns number of BYTEs stored
//
size_w TextDocument::insert_raw(size_w offset_bytes, const tchar_t *text, uint32_t length)
{
	uint8_t  buf[0x100];
	size_t buflen;
	size_t copied;
	size_w rawlen = 0;
	size_w offset = offset_bytes+ m_nHeaderSize;

	while(length)
	{
		buflen = 0x100;
		copied = text_to_rawdata(text, length, buf, &buflen);

		// do the piece-table insertion!
		if(!m_seq.insert(offset, buf, buflen))
			break;

		text   += copied;
		length -= (uint32_t)copied;
		rawlen += buflen;
		offset += buflen;
	}

	return rawlen;
}

size_w TextDocument::replace_raw(size_w offset_bytes, const tchar_t *text, uint32_t length, size_w erase_bytes)
{
	uint8_t  buf[0x100];
	size_t buflen;
	size_t copied;
	size_w rawlen = 0;
	size_w offset = offset_bytes + m_nHeaderSize;

	while(length)
	{
		buflen = 0x100;
		copied = text_to_rawdata(text, length, buf, &buflen);

		// do the piece-table replacement!
		if(!m_seq.replace(offset, buf, buflen, erase_bytes))
			break;

		text   += copied;
		length -= (uint32_t)copied;
		rawlen += buflen;
		offset += buflen;

		erase_bytes = 0;
	}

	return rawlen;
}

//
//	Insert text at a position
//
size_w TextDocument::insert_text(TextPos at, const tchar_t *text, uint32_t length, TextChange *change)
{
	size_w old_size = m_seq.size();
	size_w rawlen   = insert_raw(at.byte_offset, text, length);

	if(change)
	{
		change->at = at;
		change->erased = 0;
		change->inserted = m_seq.size() - old_size;
	}

	return rawlen;
}

//
//	Put replace in place of every match of text, as one edit that undoes in one
//	step. The matches are all found first, then replaced from the last: the
//	text before each one is then still in one piece, so the sequence finds it
//	at once, however many matches there are.
//
size_w TextDocument::replace_all(const tchar_t *text, uint32_t length, bool matchcase, const tchar_t *replace, uint32_t replace_length,
								 bool wholeword, bool regex)
{
	struct match { TextPos begin, end; std::basic_string<tchar_t> replace; };

	std::vector<match> matches;
	match found;
	TextPos from;
	const TextRegex *pattern = TextRegex::get(text, length, regex, matchcase, wholeword);

	while(find_text(text, length, from, TextPos(byte_length()), false, matchcase, &found.begin, &found.end, wholeword, regex))
	{
		// a regular expression's replacement, worked out before anything's replaced
		if(pattern)
			found.replace = pattern->replacement(this, found.begin, found.end, replace, replace_length);

		matches.push_back(found);
		from = found.end;
	}

	undo_group_begin();

	// replacing with nothing is erasing
	for(size_t i = matches.size(); i > 0; i--)
	{
		const match &m = matches[i - 1];

		if(pattern && !m.replace.empty())
			replace_text(m.begin, m.end, m.replace.data(), (uint32_t)m.replace.size(), 0);
		else if(!pattern && replace_length != 0)
			replace_text(m.begin, m.end, replace, replace_length, 0);
		else
			erase_text(m.begin, m.end, 0);
	}

	undo_group_end();
	undo_group_break();
	return matches.size();
}

//
//	Replace the text between two positions
//
size_w TextDocument::replace_text(TextPos from, TextPos to, const tchar_t *text, uint32_t length, TextChange *change)
{
	TextPos begin      = min_of(from, to);
	size_w erase_bytes = max_of(from, to) - begin;
	size_w old_size    = m_seq.size();
	size_w rawlen      = replace_raw(begin.byte_offset, text, length, erase_bytes);

	// The sequence clamps a replace that runs past the end, so measure what it erased.
	if(change)
	{
		change->at = begin;
		change->erased = old_size + rawlen - m_seq.size();
		change->inserted = rawlen;
	}

	return rawlen;
}

//
//	Erase the text between two positions
//
size_w TextDocument::erase_text(TextPos from, TextPos to, TextChange *change)
{
	TextPos begin      = min_of(from, to);
	size_w erase_bytes = max_of(from, to) - begin;
	size_w erased      = 0;

	if(erase_bytes && m_seq.erase(begin.byte_offset + m_nHeaderSize, erase_bytes))
		erased = erase_bytes;

	if(change)
	{
		change->at = begin;
		change->erased = erased;
		change->inserted = 0;
	}

	return erased;
}

//
//	Report the bytes changed by the last undo/redo in document coordinates
//
void TextDocument::event_change(TextChange *change)
{
	size_w offset;
	size_w erased;
	size_w inserted;

	if(change == 0)
		return;

	m_seq.event_change(&offset, &erased, &inserted);

	change->at = TextPos(offset > (size_w)m_nHeaderSize ? offset - m_nHeaderSize : 0);
	change->erased = erased;
	change->inserted = inserted;
}

//
//	Undo/redo by coordinate: the change says which bytes came back
//
bool TextDocument::undo(TextChange *change)
{
	if(!m_seq.undo())
		return false;

	event_change(change);
	return true;
}

bool TextDocument::redo(TextChange *change)
{
	if(!m_seq.redo())
		return false;

	event_change(change);
	return true;
}

bool TextDocument::can_undo()
{
	return m_seq.canundo();
}

bool TextDocument::can_redo()
{
	return m_seq.canredo();
}

void TextDocument::undo_group_begin()
{
	m_seq.group();
}

void TextDocument::undo_group_end()
{
	m_seq.ungroup();
}

void TextDocument::undo_group_break()
{
	m_seq.breakopt();
}

bool TextDocument::modified()
{
	return m_seq.modified();
}
