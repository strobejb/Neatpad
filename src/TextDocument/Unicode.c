// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	UNICODE.C
//
//	Unicode conversion routines
//
//	www.catch22.net
//	Written by J Brown 2006
//	

#include <limits.h>
#include <stdbool.h>
#include <string.h>
#include "Unicode.h"

//
//	The smaller of two sizes. A function rather than a macro, so each argument
//	is evaluated once, and not named min() so it can't collide with the macro
//	windows.h defines.
//
static size_t size_min(size_t a, size_t b)
{
	return a < b ? a : b;
}

//
//	utf8_to_utf32
//
//	Converts a single codepoint in the specified UTF-8 stream of text
//	into a UTF-32 value
//
//	Illegal sequences are converted to the unicode replacement character
//	
//	utf8str		- [in]   buffer containing UTF-8 text
//	utf8len		- [in]   number of code-units (bytes) available in buffer
//	pch32		- [out]  single UTF-32 value
//
//	Returns number of bytes processed from utf8str
//
size_t utf8_to_utf32(const UTF8 *utf8str, size_t utf8len, UTF32 *pch32)
{
	UTF8   ch       = *utf8str++;
	UTF32  val32    = 0;	
	size_t trailing = 0;
	size_t len      = 1;
	size_t i;
	
	static UTF32 nonshortest[] = 
	{ 
		0, 0x80, 0x800, 0x10000, 0xffffffff, 0xffffffff 
	};

	// validate parameters
	if(utf8str == 0 || utf8len <= 0 || pch32 == 0)
		return 0;

	// look for plain ASCII first as this is most likely
	if(ch < 0x80)
	{
		*pch32 = (UTF32)ch;
		return 1;
	}
	// LEAD-byte of 2-byte seq: 110xxxxx 10xxxxxx
	else if((ch & 0xE0) == 0xC0)			
	{
		trailing = 1;
		val32    = ch & 0x1F;
	}
	// LEAD-byte of 3-byte seq: 1110xxxx 10xxxxxx 10xxxxxx
	else if((ch & 0xF0) == 0xE0)	
	{
		trailing = 2;
		val32    = ch & 0x0F;
	}
	// LEAD-byte of 4-byte seq: 11110xxx 10xxxxxx 10xxxxxx 10xxxxxx
	else if((ch & 0xF8) == 0xF0)	
	{
		trailing = 3;
		val32    = ch & 0x07;
	}
	// ILLEGAL 5-byte seq: 111110xx 10xxxxxx 10xxxxxx 10xxxxxx 10xxxxxx
	else if((ch & 0xFC) == 0xF8)	
	{
		// range-checking the UTF32 result will catch this
		trailing = 4;
		val32    = ch & 0x03;
	}
	// ILLEGAL 6-byte seq: 1111110x 10xxxxxx 10xxxxxx 10xxxxxx 10xxxxxx 10xxxxxx
	else if((ch & 0xFE) == 0xFC)	
	{
		// range-checking the UTF32 result will catch this
		trailing = 5;
		val32    = ch & 0x01;
	}
	// ILLEGAL continuation (trailing) byte by itself
	else if((ch & 0xC0) == 0x80)
	{
		*pch32 = UNI_REPLACEMENT_CHAR;
		return 1;
	}
	// any other ILLEGAL form.
	else							
	{
		*pch32 = UNI_REPLACEMENT_CHAR;
		return 1;
	}

	// process trailing bytes
	for(i = 0; i < trailing && len < utf8len; i++)
	{
		ch = *utf8str++;

		// Valid trail-byte: 10xxxxxx
		if((ch & 0xC0) == 0x80)
		{
			val32 = (val32 << 6) + (ch & 0x7f);
			len++;
		}
		// Anything else is an error
		else
		{
			*pch32 = UNI_REPLACEMENT_CHAR;
			return len;
		}
	}

	// did we decode a full utf-8 sequence?
	if(val32 < nonshortest[trailing] || i != trailing)
		*pch32 = UNI_REPLACEMENT_CHAR;
	else
		*pch32 = val32;

	return len;
}

//
//	utf16_to_utf32_char
//
//	Converts a single codepoint in the specified UTF-16LE stream of text
//	into a UTF-32 value.
//
//	Returns number of bytes processed from utf16str.
//
size_t utf16_to_utf32_char(const UTF8 *utf16str, size_t utf16len, UTF32 *pch32)
{
	UTF32 ch;

	if(utf16str == 0 || utf16len < 2 || pch32 == 0)
		return 0;

	ch = (UTF32)utf16str[0] | ((UTF32)utf16str[1] << 8);

	if(ch >= UNI_SUR_HIGH_START && ch <= UNI_SUR_HIGH_END && utf16len >= 4)
	{
		UTF32 ch2 = (UTF32)utf16str[2] | ((UTF32)utf16str[3] << 8);

		if(ch2 >= UNI_SUR_LOW_START && ch2 <= UNI_SUR_LOW_END)
		{
			*pch32 = ((ch - UNI_SUR_HIGH_START) << 10) +
					 ((ch2 - UNI_SUR_LOW_START) + 0x00010000);
			return 4;
		}

		*pch32 = UNI_REPLACEMENT_CHAR;
		return 2;
	}

	*pch32 = ch;
	return 2;
}

//
//	utf16be_to_utf32_char
//
//	Converts a single codepoint in the specified UTF-16BE stream of text
//	into a UTF-32 value.
//
//	Returns number of bytes processed from utf16str.
//
size_t utf16be_to_utf32_char(const UTF8 *utf16str, size_t utf16len, UTF32 *pch32)
{
	UTF32 ch;

	if(utf16str == 0 || utf16len < 2 || pch32 == 0)
		return 0;

	ch = ((UTF32)utf16str[0] << 8) | (UTF32)utf16str[1];

	if(ch >= UNI_SUR_HIGH_START && ch <= UNI_SUR_HIGH_END && utf16len >= 4)
	{
		UTF32 ch2 = ((UTF32)utf16str[2] << 8) | (UTF32)utf16str[3];

		if(ch2 >= UNI_SUR_LOW_START && ch2 <= UNI_SUR_LOW_END)
		{
			*pch32 = ((ch - UNI_SUR_HIGH_START) << 10) +
					 ((ch2 - UNI_SUR_LOW_START) + 0x00010000);
			return 4;
		}

		*pch32 = UNI_REPLACEMENT_CHAR;
		return 2;
	}

	*pch32 = ch;
	return 2;
}

//
//	utf32_to_utf32_char
//
//	Converts a single codepoint in the specified UTF-32LE stream of text
//	into a UTF-32 value. Values beyond the Unicode range are converted
//	to the unicode replacement character.
//
//	Returns number of bytes processed from utf32str.
//
size_t utf32_to_utf32_char(const UTF8 *utf32str, size_t utf32len, UTF32 *pch32)
{
	UTF32 ch;

	if(utf32str == 0 || utf32len < 4 || pch32 == 0)
		return 0;

	ch = (UTF32)utf32str[0]         | ((UTF32)utf32str[1] << 8) |
		 ((UTF32)utf32str[2] << 16) | ((UTF32)utf32str[3] << 24);

	*pch32 = ch > UNI_MAX_LEGAL_UTF32 ? UNI_REPLACEMENT_CHAR : ch;
	return 4;
}

//
//	utf32be_to_utf32_char
//
//	Converts a single codepoint in the specified UTF-32BE stream of text
//	into a UTF-32 value. Values beyond the Unicode range are converted
//	to the unicode replacement character.
//
//	Returns number of bytes processed from utf32str.
//
size_t utf32be_to_utf32_char(const UTF8 *utf32str, size_t utf32len, UTF32 *pch32)
{
	UTF32 ch;

	if(utf32str == 0 || utf32len < 4 || pch32 == 0)
		return 0;

	ch = ((UTF32)utf32str[0] << 24) | ((UTF32)utf32str[1] << 16) |
		 ((UTF32)utf32str[2] << 8)  | (UTF32)utf32str[3];

	*pch32 = ch > UNI_MAX_LEGAL_UTF32 ? UNI_REPLACEMENT_CHAR : ch;
	return 4;
}

//
//	utf8_to_utf32_prev
//
//	Converts the single codepoint that ends the specified UTF-8 stream
//	of text into a UTF-32 value, by stepping back over the trailing bytes
//	to the lead byte.
//
//	Illegal sequences are converted to the unicode replacement character,
//	one byte at a time
//
//	utf8str		- [in]   buffer containing UTF-8 text
//	utf8len		- [in]   number of code-units (bytes) available in buffer
//	pch32		- [out]  single UTF-32 value
//
//	Returns number of bytes processed, counting back from the end of utf8str
//
size_t utf8_to_utf32_prev(const UTF8 *utf8str, size_t utf8len, UTF32 *pch32)
{
	size_t start;

	if(utf8str == 0 || utf8len == 0 || pch32 == 0)
		return 0;

	// a sequence is at most 4 bytes: a lead byte and up to 3 trailing bytes
	start = utf8len - 1;
	while(start > 0 && utf8len - start < 4 && (utf8str[start] & 0xC0) == 0x80)
		start--;

	// the lead byte must decode forwards to exactly the end of the buffer
	if(utf8_to_utf32(utf8str + start, utf8len - start, pch32) != utf8len - start)
	{
		*pch32 = UNI_REPLACEMENT_CHAR;
		return 1;
	}

	return utf8len - start;
}

//
//	The number of trailing bytes a UTF-8 lead byte calls for, as utf8_to_utf32
//	reads them (including the illegal 5 and 6-byte forms). 0 for anything that
//	is not a lead byte.
//
static size_t utf8_trailing_bytes(UTF8 ch)
{
	if((ch & 0xE0) == 0xC0)	return 1;
	if((ch & 0xF0) == 0xE0)	return 2;
	if((ch & 0xF8) == 0xF0)	return 3;
	if((ch & 0xFC) == 0xF8)	return 4;
	if((ch & 0xFE) == 0xFC)	return 5;
	return 0;
}

//
//	utf8_complete_length
//
//	The length of the specified UTF-8 stream of text up to the end of its last
//	whole sequence: a lead byte at the end whose trailing bytes are cut short
//	is left out, along with the trailing bytes it does have.
//
//	Lets a stream be converted a block at a time without splitting a sequence
//	between two blocks.
//
//	utf8str		- [in]   buffer containing UTF-8 text
//	utf8len		- [in]   number of code-units (bytes) available in buffer
//
//	Returns the number of bytes up to the end of the last whole sequence
//
size_t utf8_complete_length(const UTF8 *utf8str, size_t utf8len)
{
	size_t start;

	if(utf8str == 0)
		return 0;

	// find the last lead byte: a sequence is at most 6 bytes in utf8_to_utf32's eyes
	for(start = utf8len; start > 0 && utf8len - start < 6; start--)
	{
		if((utf8str[start - 1] & 0xC0) != 0x80)
		{
			// cut short if it calls for more trailing bytes than follow it
			if(utf8len - start < utf8_trailing_bytes(utf8str[start - 1]))
				return start - 1;

			break;
		}
	}

	return utf8len;
}

//
//	utf8_is_valid
//
//	Whether the specified UTF-8 stream of text decodes without errors: nothing
//	in it becomes a replacement character, unless it was one (EF BF BD) already.
//	A sequence cut short by the end of the buffer is an error: when more of the
//	stream follows, leave it out first with utf8_complete_length.
//
//	utf8str		- [in]   buffer containing UTF-8 text
//	utf8len		- [in]   number of code-units (bytes) available in buffer
//
bool utf8_is_valid(const UTF8 *utf8str, size_t utf8len)
{
	while(utf8len > 0)
	{
		UTF32  ch32;
		size_t len = utf8_to_utf32(utf8str, utf8len, &ch32);

		if(ch32 == UNI_REPLACEMENT_CHAR &&
		   !(len == 3 && utf8str[0] == 0xEF && utf8str[1] == 0xBF && utf8str[2] == 0xBD))
			return false;

		utf8str += len;
		utf8len -= len;
	}

	return true;
}

//
//	utf8_count_utf16
//
//	How many UTF-16 units a UTF-8 stream decodes to, by counting lead bytes.
//	Every byte but a trailing byte (10xxxxxx) starts a character, and a 4-byte
//	lead (11110xxx) starts one from U+10000, which takes two units. Trailing
//	bytes count nothing, so the counts of two stretches add up to the count of
//	both, wherever the join cuts a character.
//
//	It is exact for valid UTF-8. A broken sequence can count differently from
//	the U+FFFD utf8_to_utf16 makes of it: a stray trailing byte counts nothing,
//	and a cut-off 4-byte sequence counts two.
//
//	utf8str		- [in]   buffer containing UTF-8 text
//	utf8len		- [in]   number of code-units (bytes) available in buffer
//
size_t utf8_count_utf16(const UTF8 *utf8str, size_t utf8len)
{
	size_t units = 0;
	size_t i;

	for(i = 0; i < utf8len; i++)
		units += ((utf8str[i] & 0xC0) != 0x80) + ((utf8str[i] & 0xF8) == 0xF0);

	return units;
}

//
//	utf16_to_utf32_prev
//
//	Converts the single codepoint that ends the specified UTF-16LE stream
//	of text into a UTF-32 value.
//
//	Returns number of bytes processed, counting back from the end of utf16str.
//
size_t utf16_to_utf32_prev(const UTF8 *utf16str, size_t utf16len, UTF32 *pch32)
{
	UTF32 ch;

	if(utf16str == 0 || utf16len < 2 || pch32 == 0)
		return 0;

	ch = (UTF32)utf16str[utf16len - 2] | ((UTF32)utf16str[utf16len - 1] << 8);

	if(ch >= UNI_SUR_LOW_START && ch <= UNI_SUR_LOW_END && utf16len >= 4)
	{
		UTF32 ch1 = (UTF32)utf16str[utf16len - 4] | ((UTF32)utf16str[utf16len - 3] << 8);

		if(ch1 >= UNI_SUR_HIGH_START && ch1 <= UNI_SUR_HIGH_END)
		{
			*pch32 = ((ch1 - UNI_SUR_HIGH_START) << 10) +
					 ((ch - UNI_SUR_LOW_START) + 0x00010000);
			return 4;
		}
	}

	*pch32 = ch;
	return 2;
}

//
//	utf16be_to_utf32_prev
//
//	Converts the single codepoint that ends the specified UTF-16BE stream
//	of text into a UTF-32 value.
//
//	Returns number of bytes processed, counting back from the end of utf16str.
//
size_t utf16be_to_utf32_prev(const UTF8 *utf16str, size_t utf16len, UTF32 *pch32)
{
	UTF32 ch;

	if(utf16str == 0 || utf16len < 2 || pch32 == 0)
		return 0;

	ch = ((UTF32)utf16str[utf16len - 2] << 8) | (UTF32)utf16str[utf16len - 1];

	if(ch >= UNI_SUR_LOW_START && ch <= UNI_SUR_LOW_END && utf16len >= 4)
	{
		UTF32 ch1 = ((UTF32)utf16str[utf16len - 4] << 8) | (UTF32)utf16str[utf16len - 3];

		if(ch1 >= UNI_SUR_HIGH_START && ch1 <= UNI_SUR_HIGH_END)
		{
			*pch32 = ((ch1 - UNI_SUR_HIGH_START) << 10) +
					 ((ch - UNI_SUR_LOW_START) + 0x00010000);
			return 4;
		}
	}

	*pch32 = ch;
	return 2;
}

//
//	utf32_to_utf8
//
//	Converts the specified UTF-32 value to UTF-8
//
//	ch32		- [in]		single utf-32 value
//	utf8str		- [out]		buffer to receive UTF-8 text
//	utf8len		- [in]		size of utf8 buffer in bytes
//	
//	Returns number of bytes stored in utf8str
//
size_t utf32_to_utf8(UTF8 *utf8str, size_t utf8len, UTF32 ch32)
{
	size_t len = 0;

	// validate parameters
	if(utf8str == 0 || utf8len == 0)
		return 0;

	// ASCII is the easiest
	if(ch32 < 0x80)
	{
		*utf8str = (UTF8)ch32;
		return 1;
	}

	// make sure we have a legal utf32 char
	if(ch32 > UNI_MAX_LEGAL_UTF32)
		ch32 = UNI_REPLACEMENT_CHAR;

	// cannot encode the surrogate range
	if(ch32 >= UNI_SUR_HIGH_START && ch32 <= UNI_SUR_LOW_END)
		ch32 = UNI_REPLACEMENT_CHAR;

	// 2-byte sequence
	if(ch32 < 0x800 && utf8len >= 2)
	{
		*utf8str++ = (UTF8)((ch32 >> 6)			  | 0xC0);
		*utf8str++ = (UTF8)((ch32 & 0x3f)		  | 0x80);
		len = 2;
	}
	// 3-byte sequence
	else if(ch32 < 0x10000 && utf8len >= 3)
	{
		*utf8str++ = (UTF8)((ch32 >> 12)          | 0xE0);
		*utf8str++ = (UTF8)(((ch32 >> 6) & 0x3f)  | 0x80);
		*utf8str++ = (UTF8)((ch32 & 0x3f)         | 0x80);
		len = 3;
	}
	// 4-byte sequence
	else if(ch32 <= UNI_MAX_LEGAL_UTF32 && utf8len >= 4)
	{
		*utf8str++ = (UTF8)((ch32 >> 18)          | 0xF0);
		*utf8str++ = (UTF8)(((ch32 >> 12) & 0x3f) | 0x80);
		*utf8str++ = (UTF8)(((ch32 >> 6) & 0x3f)  | 0x80);
		*utf8str++ = (UTF8)((ch32 & 0x3f)         | 0x80);
		len = 4;
	}

	// 5/6 byte sequences never occur because we limit using UNI_MAX_LEGAL_UTF32

	return len;
}

//
//	utf8_to_utf16
//
//	Convert the specified UTF-8 stream of text to UTF-16
//
//	1. The maximum number possible of whole UTF-16 characters are stored in wstr
//	2. Illegal sequences are converted to the unicode replacement character
//	3. Returns the number of bytes processeed from utf8str
//
//	utf8str		- [in]		buffer containing utf-8 text
//	utf8len		- [in]		number of code-units (bytes) in buffer
//	utf16str	- [out]		receives resulting utf-16 text
//	utf16len	- [in/out]	on input, specifies the size (in UTF16s) of utf16str
//							on output, holds actual number of UTF16s stored in utf16str
//
//	Returns the number of bytes processed from utf8str
//
size_t utf8_to_utf16(const UTF8 *utf8str, size_t utf8len, UTF16 *utf16str, size_t *utf16len)
{
	UTF16 *utf16start = utf16str;
	const UTF8  *utf8start  = utf8str;

	size_t len;
	size_t tmp16len;
	UTF32  ch32;

	while(utf8len > 0 && *utf16len > 0)
	{
		// convert to utf-32
		len		     = utf8_to_utf32(utf8str, utf8len, &ch32);

		// convert to utf-16
		tmp16len     = *utf16len;
		utf32_to_utf16(&ch32, 1, utf16str, &tmp16len);

		if(tmp16len == 0)
			break;

		utf8str     += len;
		utf8len     -= len;
		utf16str    += tmp16len;
		(*utf16len) -= tmp16len;
	}

	*utf16len = utf16str - utf16start;
	return utf8str - utf8start;
}

//
//	utf16_to_utf8
//
//	Convert the specified UTF-16 stream of text to UTF-8
//
//	1. As many whole codepoints as possible are stored in utf8str 
//	2. Illegal sequences are converted to the unicode replacement character
//
//	utf16str		- [in]		buffer containing utf-16 text
//	utf16len		- [in]		number of code-units (UTF16s) in buffer
//	utf8str			- [out]		receives resulting utf-8 text
//	utf8len			- [in/out]	on input, specifies the size (in bytes) of utf8str
//								on output, holds actual number of bytes stored in utf8str
//
//	Returns the number of characters (UTF16s) processed from utf16str
//
size_t utf16_to_utf8(const UTF16 *utf16str, size_t utf16len, UTF8 *utf8str, size_t *utf8len)
{
	const UTF16 * utf16start = utf16str;
	UTF8  * utf8start  = utf8str;
	size_t  len;
	size_t  len16;
	UTF32	ch32;
	size_t	ch32len;

	while(utf16len > 0 && *utf8len > 0)
	{
		// convert to utf-32
		ch32len	    = 1;
		len16	    = utf16_to_utf32(utf16str, utf16len, &ch32, &ch32len);

		// convert to utf-8, leaving the character for next time if it doesn't fit
		len		    = utf32_to_utf8(utf8str, *utf8len, ch32);

		if(len == 0)
			break;

		utf16str   += len16;
		utf16len   -= len16;
		utf8str    += len;
		(*utf8len) -= len;
	}

	*utf8len = utf8str - utf8start;
	return utf16str - utf16start;
}

//
//	copy_utf16
//
//	Copies UTF-16 string from src to dest
//
//	src			- [in]		buffer containing utf-16 text
//	srclen		- [in]		number of code-units in src
//	dest		- [out]		receives resulting string
//	destlen		- [in/out]	on input, specifies length of dest buffer
//							on output, holds number of UTF16s stored in dest
//
//	returns number of WCHARs processed from src
//
size_t copy_utf16(const UTF16 *src, size_t srclen, UTF16 *dest, size_t *destlen)
{
	size_t len = size_min(*destlen, srclen);
	memcpy(dest, src, len * sizeof(UTF16));

	*destlen = len;
	return len;
}

//
//	swap_utf16
//
//	Copies UTF-16 string from src to dest, performing endianess swap
//	for each code-unit
//
//	src			- [in]		buffer containing utf-16 text
//	srclen		- [in]		number of code-units in src
//	dest		- [out]		receives resulting word-swapped string
//	destlen		- [in/out]	on input, specifies length of dest buffer
//							on output, holds number of UTF16s stored in dest
//
//	Returns number of WCHARs processed from src
//
size_t swap_utf16(const UTF16 *src, size_t srclen, UTF16 *dest, size_t *destlen)
{
	size_t len = size_min(*destlen, srclen);
	size_t i;
	
	for(i = 0; i < len; i++)
		dest[i] = SWAPWORD(src[i]);

	*destlen = len;
	return len;
}

//
//	utf32_to_utf16
//
//	Converts the specified UTF-32 stream of text to UTF-16
//
//	utf32str	- [in]		buffer containing utf-32 text
//	utf32len	- [in]		number of characters (UTF32s) in utf32str
//	utf16str	- [out]		receives resulting utf-16 text
//	utf16len	- [in/out]	on input, specifies the size (in UTF16s) of utf16str
//							on output, holds actual number of UTF16 values stored in utf16str
//
//	returns number of UTF32s processed from utf32str
//
size_t utf32_to_utf16(const UTF32 *utf32str, size_t utf32len, UTF16 *utf16str, size_t *utf16len)
{
	UTF16 *utf16start = utf16str;
	const UTF32 *utf32start = utf32str;

	while(utf32len > 0 && *utf16len > 0)
	{
		UTF32 ch32 = *utf32str++;
		utf32len--;

		// target is a character <= 0xffff
		if(ch32 < 0xfffe)
		{
			// make sure we don't represent anything in UTF16 surrogate range
			// (this helps protect against non-shortest forms)
			if(ch32 >= UNI_SUR_HIGH_START && ch32 <= UNI_SUR_LOW_END)
			{
				*utf16str++ = UNI_REPLACEMENT_CHAR;
				(*utf16len)--;
			}
			else
			{
				*utf16str++ = (UTF16)ch32;
				(*utf16len)--;
			}
		}
		// FFFE and FFFF are illegal mid-stream
		else if(ch32 == 0xfffe || ch32 == 0xffff)
		{
			*utf16str++ = UNI_REPLACEMENT_CHAR;
			(*utf16len)--;
		}
		// target is illegal Unicode value
		else if(ch32 > UNI_MAX_UTF16)
		{
			*utf16str++ = UNI_REPLACEMENT_CHAR;
			(*utf16len)--;
		}
		// target is in range 0xffff - 0x10ffff
		else if(*utf16len >= 2)
		{ 
			ch32 -= 0x0010000;

			*utf16str++ = (UTF16)((ch32 >> 10)   + UNI_SUR_HIGH_START);
			*utf16str++ = (UTF16)((ch32 & 0x3ff) + UNI_SUR_LOW_START);

			(*utf16len)-=2;
		}
		else
		{
			// no room to store result
			break;
		}
	}

	*utf16len = utf16str - utf16start;
	return utf32str - utf32start;
}

//
//	utf16_to_utf32
//
//	Converts the specified UTF-16 stream of text to UTF-32
//
//	utf16str	- [in]		buffer containing utf-16 text
//	utf16len	- [in]		number of code-units (UTF16s) in utf16str
//	utf32str	- [out]		receives resulting utf-32 text
//	utf32len	- [in/out]	on input, specifies the size (in UTF32s) of utf32str
//							on output, holds actual number of UTF32 values stored in utf32str
//
//	returns number of UTF16s processed from utf16str
//
size_t utf16_to_utf32(const UTF16 *utf16str, size_t utf16len, UTF32 *utf32str, size_t *utf32len)
{
	const UTF16 *utf16start = utf16str;
	UTF32 *utf32start = utf32str;

	while(utf16len > 0 && *utf32len > 0)
	{
		UTF32 ch = *utf16str;

		// first of a surrogate pair?
		if(ch >= UNI_SUR_HIGH_START && ch <= UNI_SUR_HIGH_END && utf16len >= 2)
		{
			// get the second half of the pair
			UTF32 ch2 = *(utf16str + 1);
			
			// valid trailing surrogate unit?
			if(ch2 >= UNI_SUR_LOW_START && ch2 <= UNI_SUR_LOW_END)
			{
				ch = ((ch  - UNI_SUR_HIGH_START) << 10) + 
					 ((ch2 - UNI_SUR_LOW_START) + 0x00010000);

				utf16str++;
				utf16len--;
			}
			// illegal character
			else
			{
				ch = UNI_REPLACEMENT_CHAR;
			}
		}

		*utf32str++ = ch;
		(*utf32len)--;		
		
		utf16str++;
		utf16len--;
	}

	*utf32len = utf32str - utf32start;
	return utf16str - utf16start;
}

//
//	utf16be_to_utf32
//
//	Converts the specified big-endian UTF-16 stream of text to UTF-32
//
//	utf16str	- [in]		buffer containing utf-16 big-endian text
//	utf16len	- [in]		number of code-units (UTF16s) in utf16str
//	utf32str	- [out]		receives resulting utf-32 text
//	utf32len	- [in/out]	on input, specifies the size (in UTF32s) of utf32str
//							on output, holds actual number of UTF32 values stored in utf32str
//
//	returns number of UTF16s processed from utf16str
//
size_t utf16be_to_utf32(const UTF16 *utf16str, size_t utf16len, UTF32 *utf32str, size_t *utf32len)
{
	const UTF16 *utf16start = utf16str;
	UTF32 *utf32start = utf32str;

	while(utf16len > 0 && *utf32len > 0)
	{
		UTF32 ch = SWAPWORD(*utf16str);

		// first of a surrogate pair?
		if(ch >= UNI_SUR_HIGH_START && ch <= UNI_SUR_HIGH_END && utf16len >= 2)
		{
			UTF32 ch2 = SWAPWORD(*(utf16str + 1));
			
			// valid trailing surrogate unit?
			if(ch2 >= UNI_SUR_LOW_START && ch2 <= UNI_SUR_LOW_END)
			{
				ch = ((ch  - UNI_SUR_HIGH_START) << 10) + 
					 ((ch2 - UNI_SUR_LOW_START) + 0x00010000);

				utf16str++;
				utf16len--;
			}
			// illegal character
			else
			{
				ch = UNI_REPLACEMENT_CHAR;
			}
		}

		*utf32str++ = ch;
		(*utf32len)--;
		
		utf16str++;
		utf16len--;
	}

	*utf32len = utf32str - utf32start;
	return utf16str - utf16start;
}

//
//	utf32le_to_utf16, utf32be_to_utf16
//
//	Convert the specified stream of UTF-32 bytes, in either byte order, to
//	UTF-16. Only whole characters are converted: a partial unit at the end of
//	utf32str, or a character with no room left in utf16str, is left for the
//	next call. Illegal values are converted to the unicode replacement character.
//
//	utf32str	- [in]		buffer containing utf-32 bytes
//	utf32len	- [in]		number of bytes in utf32str
//	utf16str	- [out]		receives resulting utf-16 text
//	utf16len	- [in/out]	on input, specifies the size (in UTF16s) of utf16str
//							on output, holds actual number of UTF16s stored in utf16str
//
//	Returns the number of bytes processed from utf32str
//
static size_t utf32bytes_to_utf16(const UTF8 *utf32str, size_t utf32len, UTF16 *utf16str, size_t *utf16len, bool bigendian)
{
	UTF16 *utf16start = utf16str;
	const UTF8  *utf32start = utf32str;
	size_t len16;
	UTF32  ch32;

	while(utf32len >= 4 && *utf16len > 0)
	{
		// convert to utf-32
		if(bigendian)
			utf32be_to_utf32_char(utf32str, utf32len, &ch32);
		else
			utf32_to_utf32_char(utf32str, utf32len, &ch32);

		// convert to utf-16, leaving the character for next time if it doesn't fit
		len16 = *utf16len;
		utf32_to_utf16(&ch32, 1, utf16str, &len16);

		if(len16 == 0)
			break;

		utf32str    += 4;
		utf32len    -= 4;
		utf16str    += len16;
		(*utf16len) -= len16;
	}

	*utf16len = utf16str - utf16start;
	return utf32str - utf32start;
}

size_t utf32le_to_utf16(const UTF8 *utf32str, size_t utf32len, UTF16 *utf16str, size_t *utf16len)
{
	return utf32bytes_to_utf16(utf32str, utf32len, utf16str, utf16len, false);
}

size_t utf32be_to_utf16(const UTF8 *utf32str, size_t utf32len, UTF16 *utf16str, size_t *utf16len)
{
	return utf32bytes_to_utf16(utf32str, utf32len, utf16str, utf16len, true);
}

//
//	utf16_to_utf32le, utf16_to_utf32be
//
//	Convert the specified UTF-16 stream of text to UTF-32 bytes, in either
//	byte order. As many whole characters as possible are stored in utf32str,
//	and illegal sequences are converted to the unicode replacement character.
//
//	utf16str	- [in]		buffer containing utf-16 text
//	utf16len	- [in]		number of code-units (UTF16s) in utf16str
//	utf32str	- [out]		receives resulting utf-32 bytes
//	utf32len	- [in/out]	on input, specifies the size (in bytes) of utf32str
//							on output, holds actual number of bytes stored in utf32str
//
//	Returns the number of UTF16s processed from utf16str
//
static size_t utf16_to_utf32bytes(const UTF16 *utf16str, size_t utf16len, UTF8 *utf32str, size_t *utf32len, bool bigendian)
{
	const UTF16 *utf16start = utf16str;
	UTF8  *utf32start = utf32str;
	size_t len;
	UTF32  ch32;
	size_t ch32len;

	while(utf16len > 0 && *utf32len >= 4)
	{
		// convert to utf-32
		ch32len = 1;
		len     = utf16_to_utf32(utf16str, utf16len, &ch32, &ch32len);

		// a surrogate on its own has no utf-32 form
		if(ch32 >= UNI_SUR_HIGH_START && ch32 <= UNI_SUR_LOW_END)
			ch32 = UNI_REPLACEMENT_CHAR;

		if(bigendian)
		{
			utf32str[0] = (UTF8)(ch32 >> 24);
			utf32str[1] = (UTF8)(ch32 >> 16);
			utf32str[2] = (UTF8)(ch32 >> 8);
			utf32str[3] = (UTF8)ch32;
		}
		else
		{
			utf32str[0] = (UTF8)ch32;
			utf32str[1] = (UTF8)(ch32 >> 8);
			utf32str[2] = (UTF8)(ch32 >> 16);
			utf32str[3] = (UTF8)(ch32 >> 24);
		}

		utf16str    += len;
		utf16len    -= len;
		utf32str    += 4;
		(*utf32len) -= 4;
	}

	*utf32len = utf32str - utf32start;
	return utf16str - utf16start;
}

size_t utf16_to_utf32le(const UTF16 *utf16str, size_t utf16len, UTF8 *utf32str, size_t *utf32len)
{
	return utf16_to_utf32bytes(utf16str, utf16len, utf32str, utf32len, false);
}

size_t utf16_to_utf32be(const UTF16 *utf16str, size_t utf16len, UTF8 *utf32str, size_t *utf32len)
{
	return utf16_to_utf32bytes(utf16str, utf16len, utf32str, utf32len, true);
}

//
//	Conversions between the Windows ANSI code page and UTF-16, and comparing
//	text without regard to case
//
//	These are the only routines here that need the operating system: the ANSI
//	code page comes from the user's Windows locale, and only Windows converts
//	it, and case is compared by the Windows invariant locale. They come last,
//	after windows.h, so that nothing above them can come to depend on it. Other
//	platforms take 8-bit text as Latin-1, and compare case with an invariant
//	UTF-8 locale.
//
#ifdef _WIN32

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

//
//	ascii_to_utf16
//
//	Converts plain ASCII string to UTF-16
//
//	asciistr	- [in]     buffer containing ASCII characters
//	asciilen	- [in]     number of characters in buffer
//	utf16str	- [out]    receives the resulting UTF-16 text
//	utf16len	- [in/out] on input, specifies length of utf16 buffer,
//						   on output, holds number of chars stored in utf16str
//
//	Returns number of characters processed from asciistr
//
size_t ascii_to_utf16(const UTF8 *asciistr, size_t asciilen, UTF16 *utf16str, size_t *utf16len)
{
	size_t len = size_min(*utf16len, asciilen);
	len = size_min(len, (size_t)INT_MAX);

	MultiByteToWideChar(CP_ACP, 0, (LPCCH)asciistr, (int)len, (WCHAR *)utf16str, (int)len);
	*utf16len = len;
	return len;
}

//
//	utf16_to_ascii
//
//	Converts UTF-16 to plain ASCII (lossy)
//
//	utf16str	- [in]     buffer containing UTF16 characters
//	utf16len	- [in]     number of WCHARs in buffer
//	asciistr	- [out]    receives the resulting UTF-16 text
//	asciilen	- [in/out] on input, specifies length of ascii buffer,
//						   on output, holds number of chars stored in asciistr
//
//	Returns number of characters processed from utf16str
//
size_t utf16_to_ascii(const UTF16 *utf16str, size_t utf16len, UTF8 *asciistr, size_t *asciilen)
{
	size_t len = size_min(utf16len, *asciilen);
	len = size_min(len, (size_t)INT_MAX);

	WideCharToMultiByte(CP_ACP, 0, utf16str, (int)len, (LPSTR)asciistr, (int)size_min(*asciilen, (size_t)INT_MAX), 0, 0);
	*asciilen = len;
	return len;
}

//
//	utf16_equal_nocase
//
//	Compares two UTF-16 strings of the same length, ignoring case as the
//	Windows invariant locale does
//
//	str1, str2	- [in]	buffers containing UTF-16 text
//	len			- [in]	number of UTF16s in each buffer
//
//	Returns true when the two match
//
bool utf16_equal_nocase(const UTF16 *str1, const UTF16 *str2, size_t len)
{
	if(len > INT_MAX)
		return false;

	return CompareStringW(LOCALE_INVARIANT, NORM_IGNORECASE, (LPCWCH)str1, (int)len, (LPCWCH)str2, (int)len) == CSTR_EQUAL;
}

#else

#include <locale.h>
#include <wctype.h>

#if defined(__APPLE__)
#include <xlocale.h>
#endif

//
//	ascii_to_utf16
//
//	Converts 8-bit text to UTF-16, each byte as the Latin-1 character of the
//	same value
//
size_t ascii_to_utf16(const UTF8 *asciistr, size_t asciilen, UTF16 *utf16str, size_t *utf16len)
{
	size_t len = size_min(*utf16len, asciilen);
	size_t i;

	for(i = 0; i < len; i++)
		utf16str[i] = asciistr[i];

	*utf16len = len;
	return len;
}

//
//	utf16_to_ascii
//
//	Converts UTF-16 to 8-bit Latin-1 (lossy): each UTF16 that isn't Latin-1
//	becomes a '?', as each half of a surrogate pair does on Windows
//
size_t utf16_to_ascii(const UTF16 *utf16str, size_t utf16len, UTF8 *asciistr, size_t *asciilen)
{
	size_t len = size_min(utf16len, *asciilen);
	size_t i;

	for(i = 0; i < len; i++)
		asciistr[i] = utf16str[i] < 0x100 ? (UTF8)utf16str[i] : '?';

	*asciilen = len;
	return len;
}

//
//	utf16_lower
//
//	A UTF16's lower case, as an invariant UTF-8 locale has it, so that it
//	doesn't depend on the user's locale. Systems name that locale differently;
//	without one, only ASCII has a case.
//	Surrogates stay as they are.
//
static UTF16 utf16_lower(UTF16 ch)
{
	static locale_t locale = (locale_t)0;
	static bool     looked = false;

	if(!looked)
	{
		static const char *const names[] = { "C.UTF-8", "C.utf8", "UTF-8", "en_US.UTF-8" };
		size_t i;

		for(i = 0; i < sizeof(names) / sizeof(names[0]) && locale == (locale_t)0; i++)
			locale = newlocale(LC_CTYPE_MASK, names[i], (locale_t)0);

		looked = true;
	}

	if(ch >= 0xD800 && ch <= 0xDFFF)
		return ch;

	if(locale == (locale_t)0)
		return ch >= 'A' && ch <= 'Z' ? (UTF16)(ch + ('a' - 'A')) : ch;

	return (UTF16)towlower_l(ch, locale);
}

//
//	utf16_equal_nocase
//
//	Compares two UTF-16 strings of the same length, ignoring case
//
//	str1, str2	- [in]	buffers containing UTF-16 text
//	len			- [in]	number of UTF16s in each buffer
//
//	Returns true when the two match
//
bool utf16_equal_nocase(const UTF16 *str1, const UTF16 *str2, size_t len)
{
	size_t i;

	for(i = 0; i < len; i++)
	{
		if(str1[i] != str2[i] && utf16_lower(str1[i]) != utf16_lower(str2[i]))
			return false;
	}

	return true;
}

#endif
