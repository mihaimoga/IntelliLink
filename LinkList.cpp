/* Copyright (C) 2014-2026 Stefan-Mihai MOGA
This file is part of IntelliLink application developed by Stefan-Mihai MOGA.
IntelliLink is an alternative Windows version to Online Link Managers!

IntelliLink is free software: you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the Open
Source Initiative, either version 3 of the License, or any later version.

IntelliLink is distributed in the hope that it will be useful, but
WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

You should have received a copy of the GNU General Public License along with
IntelliLink. If not, see <http://www.opensource.org/licenses/gpl-3.0.html>*/

/**
 * @file LinkList.cpp
 * @brief Implementation of CLinkData, one hyperlink entry that can check itself, and of CLinkSnapshot, the set
 *        of links that is stored in the ConfigLink.xml file.
 *
 * The file has three parts:
 *   - the helpers in the anonymous namespace, which download the source page of a link with WinINet and
 *     search it for the link; they serve CLinkData::IsValidLink,
 *   - CLinkData, and
 *   - CLinkSnapshot, which ends with the functions that read and write the configuration file with TinyXML2.
 */

#include "stdafx.h"
#include "IntelliLink.h"
#include "LinkList.h"
#include "tinyxml2.h"
#include <wininet.h>

// WinINet downloads the source pages for CLinkData::IsValidLink
#pragma comment(lib, "wininet.lib")

// Run-time type information (CObject::IsKindOf, diagnostics) for the two classes of this file
IMPLEMENT_DYNAMIC(CLinkData, CObject)

IMPLEMENT_DYNAMIC(CLinkSnapshot, CObject)

/**
 * The last link ID that was handed out.
 *
 * It is shared by all snapshots and only ever grows, so an ID is never used twice in the process.
 * 0 is never handed out; CLinkData uses it for a link that has no ID yet.
 */
DWORD CLinkSnapshot::m_dwLastID = 0;

/**
 * How CLinkData::IsValidLink works. Everything in the anonymous namespace below serves it:
 *
 *   1. FetchPage   downloads the source page into memory with WinINet; the download can be cancelled
 *                  and is limited in size and in time
 *   2. DecodePage  turns the downloaded bytes into UTF-16 text, using the character set the page declares
 *   3. HasLink     walks through the anchors of the text with CHtmlReader and compares the href and the
 *                  text of each one with the expected ones (ResolveURL, SameURL, DecodeEntities and
 *                  NormalizeText make the comparison work on what a reader sees, not on the raw markup)
 *
 * The helpers keep no state that is shared between checks, apart from the one time WinINet setup in
 * AllowParallelConnections, so any number of links can be checked at the same time from different threads.
 */
namespace
{
	// Limits that keep a single check from tying up a worker thread for too long

	/** how long to wait for a server to accept the connection (milliseconds) */
	constexpr DWORD CONNECT_TIMEOUT = 15 * 1000;
	/** how long a single send or receive may stall before the request fails (milliseconds) */
	constexpr DWORD TRANSFER_TIMEOUT = 20 * 1000;
	/** how long the whole download may last, however steadily the data keeps arriving (milliseconds) */
	constexpr ULONGLONG DOWNLOAD_DEADLINE = 60 * 1000;
	/** the most bytes of a page that are read; anything beyond is ignored */
	constexpr size_t MAX_PAGE_SIZE = 8 * 1024 * 1024;

	// Sizes of the buffers and of the parts of a page that are examined

	/** the size of the buffer that receives one read (bytes) */
	constexpr size_t READ_CHUNK_SIZE = 16 * 1024;
	/** how many bytes at the start of a page are searched for a <meta> tag that declares the charset */
	constexpr size_t CHARSET_SNIFF_LENGTH = 4096;
	/** a character reference is looked for at most this many characters after its '&' */
	constexpr size_t MAX_ENTITY_LENGTH = 32;
	/** the size of the buffers that receive a URL (characters) */
	constexpr DWORD URL_BUFFER_LENGTH = 4096;

	/** the agent name that WinINet sends as the User-Agent header; it tells the servers who is asking */
	constexpr LPCWSTR USER_AGENT = L"Mozilla/5.0 (compatible; IntelliLink)";
	/** the Accept header of every request: it asks for an HTML page, the way a browser does */
	constexpr LPCWSTR ACCEPT_HEADER = L"Accept: text/html,application/xhtml+xml;q=0.9,*/*;q=0.8\r\n";

	/**
	 * HTML 4 named references for U+00A0..U+00FF, in code point order: the name at index i stands for
	 * U+00A0 + i, which is how LookupEntity finds the code point
	 */
	constexpr LPCWSTR LATIN1_ENTITIES[96] =
	{
		L"nbsp", L"iexcl", L"cent", L"pound", L"curren", L"yen", L"brvbar", L"sect",
		L"uml", L"copy", L"ordf", L"laquo", L"not", L"shy", L"reg", L"macr",
		L"deg", L"plusmn", L"sup2", L"sup3", L"acute", L"micro", L"para", L"middot",
		L"cedil", L"sup1", L"ordm", L"raquo", L"frac14", L"frac12", L"frac34", L"iquest",
		L"Agrave", L"Aacute", L"Acirc", L"Atilde", L"Auml", L"Aring", L"AElig", L"Ccedil",
		L"Egrave", L"Eacute", L"Ecirc", L"Euml", L"Igrave", L"Iacute", L"Icirc", L"Iuml",
		L"ETH", L"Ntilde", L"Ograve", L"Oacute", L"Ocirc", L"Otilde", L"Ouml", L"times",
		L"Oslash", L"Ugrave", L"Uacute", L"Ucirc", L"Uuml", L"Yacute", L"THORN", L"szlig",
		L"agrave", L"aacute", L"acirc", L"atilde", L"auml", L"aring", L"aelig", L"ccedil",
		L"egrave", L"eacute", L"ecirc", L"euml", L"igrave", L"iacute", L"icirc", L"iuml",
		L"eth", L"ntilde", L"ograve", L"oacute", L"ocirc", L"otilde", L"ouml", L"divide",
		L"oslash", L"ugrave", L"uacute", L"ucirc", L"uuml", L"yacute", L"thorn", L"yuml"
	};

	/** A named character reference that is not one of the Latin-1 ones */
	struct SEntity
	{
		/** the name between the '&' and the ';' */
		LPCWSTR pszName;
		/** the character it stands for; all of them are in the basic multilingual plane */
		wchar_t chValue;
	};

	/**
	 * The other named references that show up in link texts: markup characters, typographic
	 * punctuation, currency and arrows
	 */
	constexpr SEntity OTHER_ENTITIES[] =
	{
		{ L"amp", L'&' }, { L"lt", L'<' }, { L"gt", L'>' }, { L"quot", L'"' }, { L"apos", L'\'' },
		{ L"OElig", 0x0152 }, { L"oelig", 0x0153 }, { L"Scaron", 0x0160 }, { L"scaron", 0x0161 },
		{ L"Yuml", 0x0178 }, { L"fnof", 0x0192 }, { L"circ", 0x02C6 }, { L"tilde", 0x02DC },
		{ L"ensp", 0x2002 }, { L"emsp", 0x2003 }, { L"thinsp", 0x2009 }, { L"zwnj", 0x200C },
		{ L"zwj", 0x200D }, { L"lrm", 0x200E }, { L"rlm", 0x200F }, { L"ndash", 0x2013 },
		{ L"mdash", 0x2014 }, { L"lsquo", 0x2018 }, { L"rsquo", 0x2019 }, { L"sbquo", 0x201A },
		{ L"ldquo", 0x201C }, { L"rdquo", 0x201D }, { L"bdquo", 0x201E }, { L"dagger", 0x2020 },
		{ L"Dagger", 0x2021 }, { L"bull", 0x2022 }, { L"hellip", 0x2026 }, { L"permil", 0x2030 },
		{ L"lsaquo", 0x2039 }, { L"rsaquo", 0x203A }, { L"euro", 0x20AC }, { L"trade", 0x2122 },
		{ L"larr", 0x2190 }, { L"rarr", 0x2192 }
	};

	/**
	 * Browsers do not show the numeric references &#128; to &#159; as the control characters
	 * U+0080..U+009F but as these Windows-1252 characters; entry i is the character for 0x80 + i.
	 * The five codes that Windows-1252 leaves undefined stay the control characters.
	 */
	constexpr wchar_t WINDOWS_1252_HIGH[32] =
	{
		0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
		0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
		0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
		0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178
	};

	/** @return true for the ASCII letters 'a'-'z' and 'A'-'Z'; no locale rules, unlike iswalpha */
	bool IsAsciiAlpha(wchar_t chValue) noexcept
	{
		return (chValue >= L'a' && chValue <= L'z') || (chValue >= L'A' && chValue <= L'Z');
	}

	/** @return true for an ASCII letter or digit */
	bool IsAsciiAlphaNumeric(wchar_t chValue) noexcept
	{
		return IsAsciiAlpha(chValue) || (chValue >= L'0' && chValue <= L'9');
	}

	/** @return the character in lower case if it is an ASCII capital letter, otherwise unchanged; no locale rules */
	wchar_t ToLowerAscii(wchar_t chValue) noexcept
	{
		return (chValue >= L'A' && chValue <= L'Z') ? static_cast<wchar_t>(chValue + (L'a' - L'A')) : chValue;
	}

	/**
	 * The characters that separate tag names and attributes in HTML
	 *
	 * @return true for a space, tab, line feed, carriage return or form feed
	 */
	bool IsHtmlSpace(wchar_t chValue) noexcept
	{
		return chValue == L' ' || chValue == L'\t' || chValue == L'\n' || chValue == L'\r' || chValue == L'\f';
	}

	/**
	 * Everything a reader sees as a blank, including the no-break space and the typographic spaces
	 *
	 * @return true for the ASCII white space (tab to carriage return, space), U+00A0, U+2000..U+200A,
	 *         U+202F, U+205F and U+3000
	 */
	bool IsTextSpace(wchar_t chValue) noexcept
	{
		return chValue == L' ' || (chValue >= L'\t' && chValue <= L'\r') || chValue == 0x00A0
			|| (chValue >= 0x2000 && chValue <= 0x200A) || chValue == 0x202F || chValue == 0x205F || chValue == 0x3000;
	}

	/**
	 * Appends a Unicode code point to a UTF-16 string.
	 *
	 * A value that cannot be text is replaced with U+FFFD, the replacement character: zero, one of the
	 * surrogate halves and anything above U+10FFFF. The values 0x80 to 0x9F are taken to be Windows-1252
	 * characters, as browsers do. A code point above U+FFFF becomes a surrogate pair.
	 *
	 * @param strText - the string to append to
	 * @param ulCode - the code point
	 */
	void AppendCodePoint(std::wstring& strText, unsigned long ulCode)
	{
		// NUL, a lone surrogate half or a value beyond Unicode cannot be text; the numbers 128 to 159 are
		// what Windows-1252 has in that range (a browser shows &#150; as an en dash, for instance)
		if (ulCode == 0 || ulCode > 0x10FFFF || (ulCode >= 0xD800 && ulCode <= 0xDFFF))
			ulCode = 0xFFFD;
		else if (ulCode >= 0x80 && ulCode <= 0x9F)
			ulCode = WINDOWS_1252_HIGH[ulCode - 0x80];

		if (ulCode > 0xFFFF)
		{
			// Beyond the basic multilingual plane UTF-16 needs two code units, with 10 bits of the code point in each
			ulCode -= 0x10000;
			strText += static_cast<wchar_t>(0xD800 + (ulCode >> 10));
			strText += static_cast<wchar_t>(0xDC00 + (ulCode & 0x3FF));
		}
		else
		{
			strText += static_cast<wchar_t>(ulCode);
		}
	}

	/**
	 * Translates the text between the '&' and the ';' of a character reference.
	 *
	 * Understands the names in LATIN1_ENTITIES and OTHER_ENTITIES ("amp", "nbsp", ...), decimal numbers
	 * ("#38") and hexadecimal numbers ("#x26" or "#X26").
	 *
	 * @param strName - the text between the '&' and the ';'
	 * @param ulCode - receives the code point; a number above U+10FFFF is reported as 0x110000, which
	 *                 AppendCodePoint turns into the replacement character
	 * @return false if the text is not a reference that is known
	 */
	bool LookupEntity(std::wstring_view strName, unsigned long& ulCode)
	{
		if (strName.empty())
			return false;

		// A number: '#' followed by decimal digits, or by 'x' and hexadecimal digits
		if (strName[0] == L'#')
		{
			strName.remove_prefix(1);
			unsigned long ulBase = 10;
			if (!strName.empty() && (strName[0] == L'x' || strName[0] == L'X'))
			{
				ulBase = 16;
				strName.remove_prefix(1);
			}
			if (strName.empty())
				return false;

			// Any character that is not a digit of the base makes the whole text a non-reference
			unsigned long ulValue = 0;
			for (const wchar_t chDigit : strName)
			{
				unsigned long ulDigit = 0;
				if (chDigit >= L'0' && chDigit <= L'9')
					ulDigit = static_cast<unsigned long>(chDigit - L'0');
				else if (ulBase == 16 && chDigit >= L'a' && chDigit <= L'f')
					ulDigit = static_cast<unsigned long>(chDigit - L'a') + 10;
				else if (ulBase == 16 && chDigit >= L'A' && chDigit <= L'F')
					ulDigit = static_cast<unsigned long>(chDigit - L'A') + 10;
				else
					return false;

				// Stay above the last code point without ever overflowing
				ulValue = ulValue * ulBase + ulDigit;
				if (ulValue > 0x10FFFF)
					ulValue = 0x110000;
			}
			ulCode = ulValue;
			return true;
		}

		// A name: the Latin-1 ones come in code point order starting at U+00A0, so the index gives the code point
		for (size_t nIndex = 0; nIndex < std::size(LATIN1_ENTITIES); ++nIndex)
		{
			if (strName == LATIN1_ENTITIES[nIndex])
			{
				ulCode = 0xA0 + static_cast<unsigned long>(nIndex);
				return true;
			}
		}
		// The remaining names carry their code point in the table
		for (const SEntity& entity : OTHER_ENTITIES)
		{
			if (strName == entity.pszName)
			{
				ulCode = entity.chValue;
				return true;
			}
		}
		return false;
	}

	/**
	 * Replaces the character references of a text with the characters they stand for.
	 *
	 * A reference that is not recognized, or that has no closing ';' nearby, is left exactly as written,
	 * so the same text always decodes to the same result.
	 *
	 * @param strText - text that may contain references such as "&amp;", "&#38;" or "&#x26;"
	 * @return the decoded text
	 */
	std::wstring DecodeEntities(std::wstring_view strText)
	{
		std::wstring strResult;
		strResult.reserve(strText.size());

		for (size_t nPos = 0; nPos < strText.size(); ++nPos)
		{
			const wchar_t chValue = strText[nPos];
			if (chValue != L'&')
			{
				strResult += chValue;
				continue;
			}

			// Look for the ';' that ends the reference, but no farther than the longest reference reaches,
			// so that a lone '&' in a long text costs next to nothing
			size_t nEnd = nPos + 1;
			while (nEnd < strText.size() && nEnd - nPos <= MAX_ENTITY_LENGTH && strText[nEnd] != L';')
				++nEnd;

			unsigned long ulCode = 0;
			if (nEnd < strText.size() && strText[nEnd] == L';' && LookupEntity(strText.substr(nPos + 1, nEnd - nPos - 1), ulCode))
			{
				// A known reference: write its character and continue after the ';'
				AppendCodePoint(strResult, ulCode);
				nPos = nEnd;
			}
			else
			{
				// Not a reference after all: the '&' is an ordinary character
				strResult += chValue;
			}
		}
		return strResult;
	}

	/**
	 * Cleans up the blanks of a text the way a browser displays them: no blanks at the start or at the
	 * end, and every run of blanks inside (line breaks and no-break spaces included) becomes one space.
	 *
	 * @param strText - the text to clean up
	 * @return the cleaned up text
	 */
	std::wstring NormalizeText(std::wstring_view strText)
	{
		std::wstring strResult;
		strResult.reserve(strText.size());

		// A blank is not written at once but remembered, and only written when more text follows. That turns
		// a run into one space and drops the blanks at the end; at the start nothing is remembered at all
		bool bPendingSpace = false;
		for (const wchar_t chValue : strText)
		{
			if (IsTextSpace(chValue))
			{
				bPendingSpace = !strResult.empty();
				continue;
			}
			if (bPendingSpace)
			{
				strResult += L' ';
				bPendingSpace = false;
			}
			strResult += chValue;
		}
		return strResult;
	}

	/**
	 * Removes the blanks around a URL; they are easily pasted in by accident (a trailing space or line break).
	 *
	 * @param strURL - the URL as typed or as found in a page
	 * @return the URL without leading and trailing blanks
	 */
	std::wstring TrimURL(std::wstring_view strURL)
	{
		size_t nBegin = 0;
		size_t nEnd = strURL.size();
		while (nBegin < nEnd && IsTextSpace(strURL[nBegin]))
			++nBegin;
		while (nEnd > nBegin && IsTextSpace(strURL[nEnd - 1]))
			--nEnd;
		return std::wstring(strURL.substr(nBegin, nEnd - nBegin));
	}

	/**
	 * Tells whether a URL is absolute, i.e. starts with "scheme:".
	 *
	 * @param strURL - the URL or href to examine
	 * @return true if it starts with a scheme such as "https:" or "mailto:"
	 */
	bool HasScheme(std::wstring_view strURL) noexcept
	{
		if (strURL.empty() || !IsAsciiAlpha(strURL[0]))
			return false;

		// A scheme is a letter followed by letters, digits, '+', '-' or '.', and it ends at the first ':'
		for (size_t nPos = 1; nPos < strURL.size(); ++nPos)
		{
			const wchar_t chValue = strURL[nPos];
			if (chValue == L':')
				return true;
			if (!IsAsciiAlphaNumeric(chValue) && chValue != L'+' && chValue != L'-' && chValue != L'.')
				return false;
		}
		return false;
	}

	/**
	 * Tells whether a page can be downloaded from the URL. WinINet would also open ftp: and file:
	 * addresses, which have nothing to do with the links of a web page, so only "http://" and
	 * "https://" are accepted (the scheme is not case sensitive).
	 *
	 * @param strURL - the URL to examine
	 * @return true for an http or https URL
	 */
	bool IsWebURL(const std::wstring& strURL) noexcept
	{
		return _wcsnicmp(strURL.c_str(), L"http://", 7) == 0 || _wcsnicmp(strURL.c_str(), L"https://", 8) == 0;
	}

	/**
	 * Works out what a link on a page really points to.
	 *
	 * An empty href points at the page itself and an absolute one (with a scheme) is complete already.
	 * A protocol-relative one ("//host/path") takes the scheme of the page, and anything else is combined
	 * with the address of the page the way a browser does ("../a.html", "/a.html", "?q=1", ...).
	 *
	 * @param strBaseURL - the address of the page that contains the link
	 * @param strHref - the href as written in the page
	 * @return the absolute URL, or strHref unchanged if it cannot be combined with the base
	 */
	std::wstring ResolveURL(const std::wstring& strBaseURL, const std::wstring& strHref)
	{
		if (strHref.empty())
			return strBaseURL;
		if (strBaseURL.empty() || HasScheme(strHref))
			return strHref;

		if (strHref.compare(0, 2, L"//") == 0)
		{
			const size_t nScheme = strBaseURL.find(L':');
			return (nScheme == std::wstring::npos) ? strHref : strBaseURL.substr(0, nScheme + 1) + strHref;
		}

		// ICU_NO_ENCODE keeps the characters as written (no %XX conversion) and ICU_BROWSER_MODE leaves
		// whatever follows a '?' or '#' alone
		WCHAR szURL[URL_BUFFER_LENGTH] = {};
		DWORD dwLength = URL_BUFFER_LENGTH;
		if (InternetCombineUrl(strBaseURL.c_str(), strHref.c_str(), szURL, &dwLength, ICU_BROWSER_MODE | ICU_NO_ENCODE))
			return szURL;
		return strHref;
	}

	/**
	 * Compares two URLs: they are the same if they differ only in letter case or in a final slash.
	 *
	 * The comparison is ordinal (no locale rules) and ignores the case of the whole URL, the path and
	 * the query included.
	 *
	 * @param strLeft - the first URL
	 * @param strRight - the second URL
	 * @return true if both name the same address
	 */
	bool SameURL(std::wstring_view strLeft, std::wstring_view strRight)
	{
		// "http://host/" and "http://host" are the same address
		if (!strLeft.empty() && strLeft.back() == L'/')
			strLeft.remove_suffix(1);
		if (!strRight.empty() && strRight.back() == L'/')
			strRight.remove_suffix(1);

		// An empty URL equals only another empty one
		if (strLeft.empty() || strRight.empty())
			return strLeft.empty() && strRight.empty();
		return CompareStringOrdinal(strLeft.data(), static_cast<int>(strLeft.size()),
			strRight.data(), static_cast<int>(strRight.size()), TRUE) == CSTR_EQUAL;
	}

	/**
	 * Walks through the tags of an HTML document and reports its anchors the way a browser would see
	 * them: tag and attribute names in any letter case, values in double quotes, single quotes or none
	 * at all, tags spread over several lines, and nothing found inside comments, scripts or style sheets.
	 *
	 * It builds no tree: NextAnchor scans forward to the next link and ReadAnchorText then looks only
	 * at the text of the anchor that was just found. The document is not copied, so the string it was
	 * created from has to outlive the reader.
	 */
	class CHtmlReader
	{
	public:
		/** @param strHtml - the document to read */
		explicit CHtmlReader(std::wstring_view strHtml) noexcept : m_strHtml(strHtml), m_nPos(0) {}

		/** Moves on to the next anchor that has an href attribute; see the definition */
		bool NextAnchor(std::wstring& strHref, size_t& nContent);

		/** The text the anchor shows: what is between its start tag and its end tag, without any markup; see the definition */
		std::wstring ReadAnchorText(size_t nContent) const;

	private:
		/** What ParseStartTag found out about a start tag */
		struct STag
		{
			/** the tag name in lower case */
			std::wstring strName;
			/** the value of the first href attribute, exactly as written (references are not decoded) */
			std::wstring strHref;
			/** true if the tag has an href attribute */
			bool bHasHref = false;
			/** the position right after the closing '>' */
			size_t nEnd = 0;
		};

		/** Reads the name and the attributes of the start tag at nOpen; see the definition */
		bool ParseStartTag(size_t nOpen, STag& tag) const;
		/** @return true if the lower case name sits at nPos as a whole tag name, in any letter case */
		bool IsTagNamed(size_t nPos, std::wstring_view strLowerName) const noexcept;
		/** @return the position of the next end tag with that name, or the end of the document */
		size_t FindEndTag(size_t nFrom, std::wstring_view strLowerName) const noexcept;

		/** the document that is read; not owned */
		std::wstring_view m_strHtml;
		/** where the next call of NextAnchor carries on */
		size_t m_nPos;
	};

	/**
	 * NextAnchor - moves on to the next anchor that has an href attribute
	 *
	 * Skips everything that cannot hold a link: comments, end tags, the doctype, processing instructions,
	 * anchors without an href (such as named anchors) and the contents of <script> and <style>. A '<'
	 * that does not start a tag is taken as text.
	 *
	 * @param strHref - receives the href exactly as written; references such as &amp; are not decoded
	 * @param nContent - receives the position right after the start tag, where the anchor text begins
	 * @return false when the end of the document is reached (or a tag is never closed), true otherwise
	 */
	bool CHtmlReader::NextAnchor(std::wstring& strHref, size_t& nContent)
	{
		const size_t nSize = m_strHtml.size();
		while (m_nPos < nSize)
		{
			// Everything up to the next '<' is text, which does not matter here
			const size_t nOpen = m_strHtml.find(L'<', m_nPos);
			if (nOpen == std::wstring_view::npos)
				break;

			// A comment can hold anything, tags included; one that is never closed swallows the rest of the document
			if (m_strHtml.compare(nOpen, 4, L"<!--") == 0)
			{
				const size_t nClose = m_strHtml.find(L"-->", nOpen + 4);
				m_nPos = (nClose == std::wstring_view::npos) ? nSize : nClose + 3;
				continue;
			}

			const wchar_t chNext = (nOpen + 1 < nSize) ? m_strHtml[nOpen + 1] : L'\0';
			if (!IsAsciiAlpha(chNext))
			{
				// End tags, the doctype and processing instructions carry nothing we need; a lone '<' is just text
				if (chNext == L'/' || chNext == L'!' || chNext == L'?')
				{
					const size_t nClose = m_strHtml.find(L'>', nOpen + 1);
					m_nPos = (nClose == std::wstring_view::npos) ? nSize : nClose + 1;
				}
				else
				{
					m_nPos = nOpen + 1;
				}
				continue;
			}

			// A start tag: read its name and attributes. m_nPos moves past it, so the next call carries on after this anchor
			STag tag;
			if (!ParseStartTag(nOpen, tag))
				break;
			m_nPos = tag.nEnd;

			if (tag.strName == L"a")
			{
				// Only an anchor with an href is a link; the others, such as <a name="top">, are skipped
				if (tag.bHasHref)
				{
					strHref = std::move(tag.strHref);
					nContent = tag.nEnd;
					return true;
				}
			}
			else if (tag.strName == L"script" || tag.strName == L"style")
			{
				// What is inside is code, not markup: continue after the matching end tag
				m_nPos = FindEndTag(tag.nEnd, tag.strName);
			}
		}
		// No more anchors: stay at the end, so that every further call returns false at once
		m_nPos = nSize;
		return false;
	}

	/**
	 * ReadAnchorText - the text an anchor shows
	 *
	 * Collects what is between the start tag of the anchor and its end tag, without any markup: a <br>
	 * counts as a blank, comments and other tags are dropped but their text is kept. The text also ends
	 * where another anchor starts, because anchors do not nest and a missing </a> must not pull the
	 * text of the next link into this one.
	 *
	 * @param nContent - the position right after the start tag, as reported by NextAnchor
	 * @return the text, not decoded or cleaned up yet (see DecodeEntities and NormalizeText)
	 */
	std::wstring CHtmlReader::ReadAnchorText(size_t nContent) const
	{
		const size_t nSize = m_strHtml.size();
		std::wstring strText;
		size_t nPos = nContent;
		while (nPos < nSize)
		{
			const size_t nOpen = m_strHtml.find(L'<', nPos);
			if (nOpen == std::wstring_view::npos)
			{
				// No more tags: the rest of the document is the text
				strText.append(m_strHtml.substr(nPos));
				break;
			}
			// The text in front of the tag is part of what the anchor shows
			strText.append(m_strHtml.substr(nPos, nOpen - nPos));

			// A comment is not shown
			if (m_strHtml.compare(nOpen, 4, L"<!--") == 0)
			{
				const size_t nClose = m_strHtml.find(L"-->", nOpen + 4);
				nPos = (nClose == std::wstring_view::npos) ? nSize : nClose + 3;
				continue;
			}

			// The text ends at the end tag of the anchor, or where another anchor starts
			const bool bEndTag = (nOpen + 1 < nSize) && m_strHtml[nOpen + 1] == L'/';
			if (IsTagNamed(nOpen + (bEndTag ? 2 : 1), L"a"))
				break;

			const wchar_t chNext = (nOpen + 1 < nSize) ? m_strHtml[nOpen + 1] : L'\0';
			if (IsAsciiAlpha(chNext))
			{
				STag tag;
				if (!ParseStartTag(nOpen, tag))
					break;
				// A line break separates words like a blank does; any other tag is dropped and its text kept
				if (tag.strName == L"br")
					strText += L' ';
				nPos = tag.nEnd;
			}
			else if (chNext == L'/' || chNext == L'!' || chNext == L'?')
			{
				// An end tag, the doctype or a processing instruction: nothing to show in there
				const size_t nClose = m_strHtml.find(L'>', nOpen + 1);
				if (nClose == std::wstring_view::npos)
					break;
				nPos = nClose + 1;
			}
			else
			{
				// A lone '<' is just a character of the text
				strText += L'<';
				nPos = nOpen + 1;
			}
		}
		return strText;
	}

	/**
	 * ParseStartTag - reads the name and the attributes of a start tag
	 *
	 * Only the first href is remembered. A quoted attribute value may hold anything, '>' and line breaks
	 * included, so the end of the tag is found by reading the attributes, not by looking for a '>'.
	 *
	 * @param nOpen - the position of the '<' that opens the tag
	 * @param tag - receives the lower case name, the first href and the position after the '>'
	 * @return false if the document ends before the tag is closed
	 */
	bool CHtmlReader::ParseStartTag(size_t nOpen, STag& tag) const
	{
		const size_t nSize = m_strHtml.size();
		size_t nPos = nOpen + 1;

		// The tag name runs up to the first blank, '/' or '>'; it is kept in lower case
		while (nPos < nSize && !IsHtmlSpace(m_strHtml[nPos]) && m_strHtml[nPos] != L'/' && m_strHtml[nPos] != L'>')
			tag.strName += ToLowerAscii(m_strHtml[nPos++]);

		// One attribute per round; blanks and stray slashes between attributes (as in <br/>) are skipped
		while (true)
		{
			while (nPos < nSize && (IsHtmlSpace(m_strHtml[nPos]) || m_strHtml[nPos] == L'/'))
				++nPos;
			if (nPos >= nSize)
				return false;
			if (m_strHtml[nPos] == L'>')
			{
				tag.nEnd = nPos + 1;
				return true;
			}

			// The first character always belongs to the name, even when it is a '='
			std::wstring strAttribute(1, ToLowerAscii(m_strHtml[nPos++]));
			while (nPos < nSize && !IsHtmlSpace(m_strHtml[nPos]) && m_strHtml[nPos] != L'/'
				&& m_strHtml[nPos] != L'>' && m_strHtml[nPos] != L'=')
			{
				strAttribute += ToLowerAscii(m_strHtml[nPos++]);
			}

			// The name may stand alone (as in <a download>) or be followed by an '=' and a value
			while (nPos < nSize && IsHtmlSpace(m_strHtml[nPos]))
				++nPos;

			std::wstring_view strValue;
			if (nPos < nSize && m_strHtml[nPos] == L'=')
			{
				++nPos;
				while (nPos < nSize && IsHtmlSpace(m_strHtml[nPos]))
					++nPos;
				if (nPos >= nSize)
					return false;

				// The value is quoted with " or ', or not quoted at all
				const wchar_t chDelimiter = m_strHtml[nPos];
				if (chDelimiter == L'"' || chDelimiter == L'\'')
				{
					// A quoted value may hold anything, including '>' and line breaks
					const size_t nClose = m_strHtml.find(chDelimiter, nPos + 1);
					if (nClose == std::wstring_view::npos)
						return false;
					strValue = m_strHtml.substr(nPos + 1, nClose - nPos - 1);
					nPos = nClose + 1;
				}
				else
				{
					// An unquoted value runs up to the next blank or '>'; a '/' belongs to it, as in href=http://host/
					const size_t nStart = nPos;
					while (nPos < nSize && !IsHtmlSpace(m_strHtml[nPos]) && m_strHtml[nPos] != L'>')
						++nPos;
					strValue = m_strHtml.substr(nStart, nPos - nStart);
				}
			}

			// Only the first href counts, as in a browser
			if (!tag.bHasHref && strAttribute == L"href")
			{
				tag.bHasHref = true;
				tag.strHref.assign(strValue);
			}
		}
	}

	/**
	 * IsTagNamed - tells whether a complete tag name sits at a position
	 *
	 * @param nPos - the position right after the '<' or the "</"
	 * @param strLowerName - the tag name to look for, in lower case
	 * @return true if the name is there in any letter case and ends there ("<abbr" is not an "a" tag)
	 */
	bool CHtmlReader::IsTagNamed(size_t nPos, std::wstring_view strLowerName) const noexcept
	{
		const size_t nEnd = nPos + strLowerName.size();
		if (nEnd > m_strHtml.size())
			return false;

		for (size_t nIndex = 0; nIndex < strLowerName.size(); ++nIndex)
		{
			if (ToLowerAscii(m_strHtml[nPos + nIndex]) != strLowerName[nIndex])
				return false;
		}
		return nEnd == m_strHtml.size() || IsHtmlSpace(m_strHtml[nEnd]) || m_strHtml[nEnd] == L'/' || m_strHtml[nEnd] == L'>';
	}

	/**
	 * FindEndTag - finds the end tag that closes an element
	 *
	 * @param nFrom - where to start looking
	 * @param strLowerName - the tag name, in lower case
	 * @return the position of the next "</name" at or after nFrom, or the end of the document if there is none
	 */
	size_t CHtmlReader::FindEndTag(size_t nFrom, std::wstring_view strLowerName) const noexcept
	{
		size_t nPos = nFrom;
		while ((nPos = m_strHtml.find(L"</", nPos)) != std::wstring_view::npos)
		{
			if (IsTagNamed(nPos + 2, strLowerName))
				return nPos;
			nPos += 2;
		}
		return m_strHtml.size();
	}

	/**
	 * HasLink - tells whether a page contains the link
	 *
	 * An anchor matches when its href is the target URL, either as written or once resolved against the
	 * address of the page, and its text is the expected name. Both are compared the way a reader sees
	 * them: references are decoded and blanks are collapsed, and URLs ignore the letter case and a final
	 * slash (see SameURL). The name is compared case sensitively; an empty name accepts any text.
	 *
	 * @param strHtml - the decoded text of the page
	 * @param strPageURL - the address the page was served from, the base of the relative hrefs
	 * @param strTargetURL - the address the link has to point to
	 * @param strURLName - the text the link has to show; empty accepts any text
	 * @return true if the page has at least one matching anchor
	 */
	bool HasLink(std::wstring_view strHtml, const std::wstring& strPageURL, const std::wstring& strTargetURL, const std::wstring& strURLName)
	{
		// An empty target would otherwise match an anchor with an empty href
		if (strTargetURL.empty())
			return false;

		// The expected name goes through the same cleanup as the text of the anchors it is compared with
		const std::wstring strExpectedName = NormalizeText(DecodeEntities(strURLName));

		CHtmlReader reader(strHtml);
		std::wstring strHref;
		size_t nContent = 0;
		while (reader.NextAnchor(strHref, nContent))
		{
			// The href is compared as written first, because a target that was saved exactly as in the page (a
			// relative one, for instance) must keep matching, and then as a browser would resolve it
			const std::wstring strLinkURL = TrimURL(DecodeEntities(strHref));
			if (!SameURL(strLinkURL, strTargetURL) && !SameURL(ResolveURL(strPageURL, strLinkURL), strTargetURL))
				continue;

			// The address fits; the text is only read for such anchors, which keeps the scan cheap
			if (strExpectedName.empty() || NormalizeText(DecodeEntities(reader.ReadAnchorText(nContent))) == strExpectedName)
				return true;
		}
		return false;
	}

	/**
	 * AllowParallelConnections - raises the number of connections WinINet opens to one server
	 *
	 * WinINet lets a process open only 2 connections per HTTP/1.1 server (4 per HTTP/1.0 server) and keeps
	 * any further request waiting for a free one while its connect timeout runs. A couple of hung links on
	 * one host would then make every other link on that host fail. The limit can only be changed for the
	 * whole process, so it is raised once, to the most checks that run at the same time.
	 *
	 * Safe to call from every thread and any number of times; only the first call does anything.
	 */
	void AllowParallelConnections() noexcept
	{
		static std::once_flag raised;
		std::call_once(raised, []() noexcept
		{
			// Only a NULL handle changes the process wide default; WinINet refuses the option on a session handle
			DWORD dwMaxConnections = static_cast<DWORD>(CLinkData::MAX_PARALLEL_CHECKS);
			InternetSetOption(nullptr, INTERNET_OPTION_MAX_CONNS_PER_SERVER, &dwMaxConnections, sizeof(dwMaxConnections));
			// The same for the servers that answer with HTTP/1.0
			InternetSetOption(nullptr, INTERNET_OPTION_MAX_CONNS_PER_1_0_SERVER, &dwMaxConnections, sizeof(dwMaxConnections));
		});
	}

	/**
	 * A WinINet session together with the request opened on it, closed automatically when it goes out of scope.
	 *
	 * Abort() may be called from any thread to cancel a call that is blocked in WinINet: closing the
	 * session also invalidates the request opened on it, which makes the blocked call fail at once.
	 * Exactly one of Abort() and Close() gets to close the handles, whichever takes the session handle
	 * first. Everything else is meant to be used by the thread that runs the request.
	 */
	class CWebRequest
	{
	public:
		/** Creates an object that holds no handle yet */
		CWebRequest() noexcept : m_hSession(nullptr), m_hRequest(nullptr) {}
		CWebRequest(const CWebRequest&) = delete;
		CWebRequest& operator=(const CWebRequest&) = delete;
		/** Closes whatever is still open */
		~CWebRequest() { Close(); }

		/**
		 * OpenSession - opens the WinINet session, with the proxy settings of the user
		 *
		 * @return false if WinINet could not open a session
		 */
		bool OpenSession() noexcept
		{
			AllowParallelConnections();
			const HINTERNET hSession = InternetOpen(USER_AGENT, INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0);
			if (hSession == nullptr)
				return false;

			// Timeouts for the connection and for every send and receive; if an option is refused, the default applies
			DWORD dwTimeout = CONNECT_TIMEOUT;
			InternetSetOption(hSession, INTERNET_OPTION_CONNECT_TIMEOUT, &dwTimeout, sizeof(dwTimeout));
			dwTimeout = TRANSFER_TIMEOUT;
			InternetSetOption(hSession, INTERNET_OPTION_SEND_TIMEOUT, &dwTimeout, sizeof(dwTimeout));
			InternetSetOption(hSession, INTERNET_OPTION_RECEIVE_TIMEOUT, &dwTimeout, sizeof(dwTimeout));
			// One connection attempt per address: a repeated attempt would only double the time a dead server takes
			DWORD dwRetries = 1;
			InternetSetOption(hSession, INTERNET_OPTION_CONNECT_RETRIES, &dwRetries, sizeof(dwRetries));

			// From here on Abort() can find the session
			m_hSession.store(hSession);
			return true;
		}

		/**
		 * OpenURL - sends the request and waits for the response headers
		 *
		 * This is the call that blocks while the connection is made. WinINet follows redirects by itself.
		 *
		 * @param pszURL - the address to request
		 * @return false if the request failed, or if the session was aborted or never opened
		 */
		bool OpenURL(LPCWSTR pszURL) noexcept
		{
			// Abort() may have closed the session already
			const HINTERNET hSession = m_hSession.load();
			if (hSession == nullptr)
				return false;

			// Always ask the origin server, keep the page out of the cache, never show a dialog,
			// and follow a redirect from http to https without asking
			constexpr DWORD dwFlags = INTERNET_FLAG_RELOAD | INTERNET_FLAG_NO_CACHE_WRITE | INTERNET_FLAG_PRAGMA_NOCACHE
				| INTERNET_FLAG_NO_UI | INTERNET_FLAG_IGNORE_REDIRECT_TO_HTTPS;
			// A header length of -1 means that the Accept header is a null terminated string
			m_hRequest = InternetOpenUrl(hSession, pszURL, ACCEPT_HEADER, static_cast<DWORD>(-1), dwFlags, 0);
			return m_hRequest != nullptr;
		}

		/** @return the handle for the calls that read the response; null until OpenURL has succeeded */
		HINTERNET GetRequest() const noexcept { return m_hRequest; }

		/**
		 * Abort - cancels the calls that are blocked on this request; callable from any thread
		 *
		 * Closing the session invalidates the request opened on it, so the thread that is blocked in WinINet
		 * gets an error instead of waiting for the server. Close() then finds the session gone and leaves it be.
		 */
		void Abort() noexcept
		{
			// Whoever swaps the handle out of the atomic owns it, so it is closed exactly once
			const HINTERNET hSession = m_hSession.exchange(nullptr);
			if (hSession != nullptr)
				InternetCloseHandle(hSession);
		}

		/**
		 * Close - releases the handles; called by the thread that runs the request
		 *
		 * When Abort() took the session handle first, the session and with it the request are closed already,
		 * so there is nothing left to do (and nothing leaks).
		 */
		void Close() noexcept
		{
			const HINTERNET hSession = m_hSession.exchange(nullptr);
			if (hSession != nullptr)
			{
				// The request first, then the session it was opened on
				if (m_hRequest != nullptr)
					InternetCloseHandle(m_hRequest);
				InternetCloseHandle(hSession);
			}
			m_hRequest = nullptr;
		}

	private:
		/** the session; atomic so that Abort() can take it from another thread; null once it has been closed */
		std::atomic<HINTERNET> m_hSession;
		/** the request opened on the session; only used by the thread that runs the request */
		HINTERNET m_hRequest;
	};

	/** How FetchPage ended */
	enum class EFetch
	{
		/** a page was read, completely or as far as it came before the connection broke or a limit was reached */
		Done,
		/** no page could be fetched: not a web address, no connection, or an HTTP status other than 2xx */
		Failed,
		/** a stop was requested, so nothing can be said about the page */
		Cancelled
	};

	/** A downloaded page */
	struct SPage
	{
		/** the bytes of the page exactly as they came in; not decoded yet */
		std::string strBody;
		/** the Content-Type header of the response, such as "text/html; charset=utf-8"; empty if there was none */
		std::wstring strContentType;
		/** the address that was finally served, after any redirects; empty if WinINet could not tell */
		std::wstring strFinalURL;
	};

	/**
	 * QueryContentType - reads the Content-Type header of a response
	 *
	 * @param hRequest - the open request
	 * @return the header value, or an empty string if the server sent none (or an unusually long one)
	 */
	std::wstring QueryContentType(HINTERNET hRequest)
	{
		WCHAR szValue[512] = {};
		DWORD dwSize = sizeof(szValue);
		if (!HttpQueryInfo(hRequest, HTTP_QUERY_CONTENT_TYPE, szValue, &dwSize, nullptr))
			return std::wstring();
		return szValue;
	}

	/**
	 * QueryFinalURL - reads the address that was finally served, after any redirects
	 *
	 * @param hRequest - the open request
	 * @return the address, or an empty string if WinINet could not tell
	 */
	std::wstring QueryFinalURL(HINTERNET hRequest)
	{
		WCHAR szURL[URL_BUFFER_LENGTH] = {};
		DWORD dwSize = URL_BUFFER_LENGTH;
		if (!InternetQueryOption(hRequest, INTERNET_OPTION_URL, szURL, &dwSize))
			return std::wstring();
		return szURL;
	}

	/**
	 * FetchPage - downloads a page into memory
	 *
	 * A page that breaks off halfway is still returned, because the link may well be in the part that did
	 * arrive. An error is reported only when no page could be opened: a bad address, no connection or an
	 * HTTP status other than 2xx. A stop request closes the connection, which wakes up whatever call is
	 * blocked on it, so a cancel takes effect at once and not when the server finally answers.
	 *
	 * @param strURL - the address of the page; only http and https are accepted
	 * @param stopToken - cancels the download
	 * @param page - receives the bytes, the Content-Type and the final address
	 * @return EFetch::Done if a page was read (completely or in part), EFetch::Cancelled if a stop was
	 *         requested, EFetch::Failed otherwise
	 */
	EFetch FetchPage(const std::wstring& strURL, std::stop_token stopToken, SPage& page)
	{
		if (!IsWebURL(strURL))
			return EFetch::Failed;

		// From now on a stop request closes the session, which makes a blocked WinINet call fail at once
		CWebRequest request;
		const std::stop_callback onStop(stopToken, [&request]() noexcept { request.Abort(); });

		if (!request.OpenSession())
			return EFetch::Failed;
		// A stop request that came in before the session existed had nothing to close
		if (stopToken.stop_requested())
			return EFetch::Cancelled;

		// The deadline of the whole download starts here
		const ULONGLONG ullStart = GetTickCount64();
		// This is the call that waits for the connection and the response headers; a failure caused by a stop is a cancel
		if (!request.OpenURL(strURL.c_str()))
			return stopToken.stop_requested() ? EFetch::Cancelled : EFetch::Failed;

		// Only a successful answer is a page; an error page is not the page the link is on
		DWORD dwStatus = 0;
		DWORD dwSize = sizeof(dwStatus);
		if (!HttpQueryInfo(request.GetRequest(), HTTP_QUERY_STATUS_CODE | HTTP_QUERY_FLAG_NUMBER, &dwStatus, &dwSize, nullptr))
			return stopToken.stop_requested() ? EFetch::Cancelled : EFetch::Failed;
		if (dwStatus < 200 || dwStatus >= 300)
			return EFetch::Failed;

		// The Content-Type tells how to decode the bytes, the final address what the relative links are relative to
		page.strContentType = QueryContentType(request.GetRequest());
		page.strFinalURL = QueryFinalURL(request.GetRequest());

		// Read the body piece by piece, up to the size limit and the deadline
		std::vector<char> arrChunk(READ_CHUNK_SIZE);
		while (page.strBody.size() < MAX_PAGE_SIZE && GetTickCount64() - ullStart < DOWNLOAD_DEADLINE)
		{
			if (stopToken.stop_requested())
				return EFetch::Cancelled;

			// Ask for no more than has arrived. WinINet may otherwise wait for the rest of the buffer and, when that
			// wait times out, throw away what it already had, so a page that broke off halfway would be lost whole.
			DWORD dwAvailable = 0;
			if (!InternetQueryDataAvailable(request.GetRequest(), &dwAvailable, 0, 0))
				break;
			// With nothing available yet a whole chunk is requested: that read waits for data and returns 0 only at the end of the page
			DWORD dwWanted = static_cast<DWORD>(arrChunk.size());
			if (dwAvailable > 0 && dwAvailable < dwWanted)
				dwWanted = dwAvailable;

			DWORD dwRead = 0;
			if (!InternetReadFile(request.GetRequest(), arrChunk.data(), dwWanted, &dwRead))
				break;
			// Nothing more to read: the whole page has arrived
			if (dwRead == 0)
				break;
			page.strBody.append(arrChunk.data(), dwRead);
		}
		// However the loop ended (end of the page, broken connection, a limit), what arrived is used; only a cancel says nothing
		return stopToken.stop_requested() ? EFetch::Cancelled : EFetch::Done;
	}

	/**
	 * ParseCharset - reads the value of a "charset=" parameter
	 *
	 * Works on text that is already in lower case, such as a Content-Type header ("text/html; charset=utf-8")
	 * or a whole <meta> tag, so that both the short form of the tag and the http-equiv form are understood.
	 * Only the first occurrence of "charset" counts.
	 *
	 * @param strLowerText - the lower case text to search
	 * @return the character set name, for example "utf-8"; an empty string if there is none
	 */
	std::wstring ParseCharset(std::wstring_view strLowerText)
	{
		const size_t nKey = strLowerText.find(L"charset");
		if (nKey == std::wstring_view::npos)
			return std::wstring();

		// Skip the word itself (7 characters), then any blanks; the equals sign must follow
		size_t nPos = nKey + 7;
		while (nPos < strLowerText.size() && IsHtmlSpace(strLowerText[nPos]))
			++nPos;
		if (nPos >= strLowerText.size() || strLowerText[nPos] != L'=')
			return std::wstring();

		// Skip the blanks and the opening quote that may stand between the equals sign and the name
		++nPos;
		while (nPos < strLowerText.size() && (IsHtmlSpace(strLowerText[nPos]) || strLowerText[nPos] == L'"' || strLowerText[nPos] == L'\''))
			++nPos;

		// The name is made of letters, digits and the characters - _ . :
		const size_t nStart = nPos;
		while (nPos < strLowerText.size() && (IsAsciiAlphaNumeric(strLowerText[nPos]) || strLowerText[nPos] == L'-'
			|| strLowerText[nPos] == L'_' || strLowerText[nPos] == L'.' || strLowerText[nPos] == L':'))
		{
			++nPos;
		}
		return std::wstring(strLowerText.substr(nStart, nPos - nStart));
	}

	/**
	 * SniffMetaCharset - finds the character set that a page declares for itself in a <meta> tag
	 *
	 * Only the first CHARSET_SNIFF_LENGTH bytes are looked at, because the declaration belongs in the head of
	 * the page. The bytes are not decoded: a <meta> tag is plain ASCII in every character set that matters
	 * here, so each byte can be taken as one character.
	 *
	 * @param strBody - the raw bytes of the page
	 * @return the character set name in lower case; an empty string if no <meta> tag declares one
	 */
	std::wstring SniffMetaCharset(const std::string& strBody)
	{
		// Work on a lower case copy of the beginning of the page, one wide character per byte
		const size_t nLength = (strBody.size() < CHARSET_SNIFF_LENGTH) ? strBody.size() : CHARSET_SNIFF_LENGTH;
		std::wstring strHead;
		strHead.reserve(nLength);
		for (size_t nIndex = 0; nIndex < nLength; ++nIndex)
			strHead += ToLowerAscii(static_cast<wchar_t>(static_cast<unsigned char>(strBody[nIndex])));

		// Go through the <meta> tags one by one and take the first one that declares a charset
		size_t nPos = 0;
		while ((nPos = strHead.find(L"<meta", nPos)) != std::wstring::npos)
		{
			// A tag that is cut off by the end of the sniffed part extends to the end of it
			const size_t nClose = strHead.find(L'>', nPos);
			const size_t nTagLength = (nClose == std::wstring::npos) ? std::wstring::npos : nClose - nPos;
			std::wstring strCharset = ParseCharset(std::wstring_view(strHead).substr(nPos, nTagLength));
			if (!strCharset.empty())
				return strCharset;
			// A tag without a closing bracket was the last one
			if (nClose == std::wstring::npos)
				break;
			// Continue behind this tag
			nPos = nClose;
		}
		return std::wstring();
	}

	/**
	 * CodePageFromCharset - finds the code page that Windows registers for a character set name
	 *
	 * The registry key HKEY_CLASSES_ROOT\MIME\Database\Charset\<name> holds the code page in its
	 * InternetEncoding value. A name that is only an alias points to the name that has the code page through
	 * AliasForCharset; that is followed at most 4 times, so that a loop in the registry cannot hang the check.
	 *
	 * @param strCharset - the character set name in lower case, for example "iso-8859-2"
	 * @return the code page identifier; 0 if the name is empty or unknown
	 */
	UINT CodePageFromCharset(const std::wstring& strCharset)
	{
		if (strCharset.empty())
			return 0;

		std::wstring strName = strCharset;
		// An alias leads to another name, which may be an alias itself; the depth limit is the guard against a loop
		for (int nDepth = 0; nDepth < 4; ++nDepth)
		{
			const std::wstring strKey = L"MIME\\Database\\Charset\\" + strName;

			// A name that has a code page of its own is the answer
			DWORD dwCodePage = 0;
			DWORD dwSize = sizeof(dwCodePage);
			if (RegGetValue(HKEY_CLASSES_ROOT, strKey.c_str(), L"InternetEncoding", RRF_RT_REG_DWORD, nullptr, &dwCodePage, &dwSize) == ERROR_SUCCESS)
				return dwCodePage;

			// Many names are only an alias of the one the code page is registered under; a name that is neither is unknown
			WCHAR szAlias[128] = {};
			dwSize = sizeof(szAlias);
			if (RegGetValue(HKEY_CLASSES_ROOT, strKey.c_str(), L"AliasForCharset", RRF_RT_REG_SZ, nullptr, szAlias, &dwSize) != ERROR_SUCCESS)
				break;
			// Look the code page up again under the name that the alias stands for
			strName = szAlias;
		}
		// An unknown name, or more aliases in a row than the depth limit allows
		return 0;
	}

	/**
	 * BytesToWide - converts bytes in a given code page to UTF-16 text
	 *
	 * @param nCodePage - the code page of the bytes, for example CP_UTF8
	 * @param dwFlags - the flags of MultiByteToWideChar; MB_ERR_INVALID_CHARS turns invalid bytes into an error
	 * @param pData - the first byte
	 * @param nSize - the number of bytes
	 * @param strResult - receives the text; only meaningful when the function returns true
	 * @return true if the bytes were converted (an empty input gives an empty text); false if they are not
	 *         valid in that code page or the code page cannot be used
	 */
	bool BytesToWide(UINT nCodePage, DWORD dwFlags, const char* pData, size_t nSize, std::wstring& strResult)
	{
		// An empty input is a valid, empty text
		if (nSize == 0)
		{
			strResult.clear();
			return true;
		}

		// The first call only measures how many wide characters the text needs; it is also where invalid bytes are refused
		const int nLength = MultiByteToWideChar(nCodePage, dwFlags, pData, static_cast<int>(nSize), nullptr, 0);
		if (nLength <= 0)
			return false;

		// The second call converts into a buffer of exactly that size
		strResult.assign(static_cast<size_t>(nLength), L'\0');
		return MultiByteToWideChar(nCodePage, dwFlags, pData, static_cast<int>(nSize), strResult.data(), nLength) == nLength;
	}

	/**
	 * DecodePage - turns the bytes of a page into text
	 *
	 * The character set is taken from the first of these sources that gives an answer:
	 *   1. a byte order mark (UTF-8, or UTF-16 in either byte order);
	 *   2. the charset parameter of the Content-Type header;
	 *   3. a <meta> tag near the top of the page;
	 *   4. the bytes themselves, when they are valid UTF-8;
	 *   5. the ANSI code page of the machine, as the last resort.
	 *
	 * @param strBody - the raw bytes of the page
	 * @param strContentType - the Content-Type header of the response; may be empty
	 * @return the text of the page; empty if nothing could be decoded
	 */
	std::wstring DecodePage(const std::string& strBody, const std::wstring& strContentType)
	{
		const char* pData = strBody.data();
		const size_t nSize = strBody.size();
		// Bytes are compared as unsigned values, so that the sign of char cannot get in the way
		const auto byteAt = [pData](size_t nIndex) { return static_cast<unsigned char>(pData[nIndex]); };
		std::wstring strResult;

		// 1. UTF-8 byte order mark (EF BB BF): it is not part of the text, which starts behind it
		if (nSize >= 3 && byteAt(0) == 0xEF && byteAt(1) == 0xBB && byteAt(2) == 0xBF)
		{
			BytesToWide(CP_UTF8, 0, pData + 3, nSize - 3, strResult);
			return strResult;
		}
		// 1. UTF-16 byte order mark: FF FE means little endian, FE FF big endian. The bytes need no conversion by
		// Windows, they only have to be put together two at a time in the right order.
		if (nSize >= 2 && ((byteAt(0) == 0xFF && byteAt(1) == 0xFE) || (byteAt(0) == 0xFE && byteAt(1) == 0xFF)))
		{
			const bool bBigEndian = (byteAt(0) == 0xFE);
			// One character per pair of bytes behind the mark; a lone last byte is dropped
			strResult.assign((nSize - 2) / 2, L'\0');
			for (size_t nIndex = 0; nIndex < strResult.size(); ++nIndex)
			{
				// Little endian stores the low byte of a character first, big endian the high byte
				const unsigned low = byteAt(2 + nIndex * 2 + (bBigEndian ? 1 : 0));
				const unsigned high = byteAt(2 + nIndex * 2 + (bBigEndian ? 0 : 1));
				strResult[nIndex] = static_cast<wchar_t>((high << 8) | low);
			}
			return strResult;
		}

		// ParseCharset expects lower case text
		std::wstring strLowerType = strContentType;
		for (wchar_t& chValue : strLowerType)
			chValue = ToLowerAscii(chValue);

		// 2. The header comes first; 3. only when it names no known charset is the <meta> tag consulted
		UINT nCodePage = CodePageFromCharset(ParseCharset(strLowerType));
		if (nCodePage == 0)
			nCodePage = CodePageFromCharset(SniffMetaCharset(strBody));

		// A declared code page is used unless Windows cannot convert with it, in which case the remaining methods get their turn
		if (nCodePage != 0 && BytesToWide(nCodePage, 0, pData, nSize, strResult))
			return strResult;
		// 4. Without a usable declaration, bytes that are valid UTF-8 are taken as UTF-8, because other 8-bit text is rarely valid UTF-8
		if (BytesToWide(CP_UTF8, MB_ERR_INVALID_CHARS, pData, nSize, strResult))
			return strResult;
		// 5. The last resort is the ANSI code page of the machine; with no flags, bytes that do not fit are replaced, not refused
		BytesToWide(CP_ACP, 0, pData, nSize, strResult);
		return strResult;
	}
}

///////////////////////////////////////////////////////////////////////////////
// CLinkData member functions
///////////////////////////////////////////////////////////////////////////////

/**
 * Default constructor - Initializes a link data object with default values
 *
 * The ID is 0, the page rank is 0 and the status is false; the URLs and the name are empty strings.
 */
CLinkData::CLinkData()
{
	// The CString members start out empty by themselves; only the plain values need a start value
	m_dwLinkID = 0;
	m_nPageRank = 0;
	m_bStatus = false;
}

/**
 * Parameterized constructor - Initializes a link data object with specific values
 *
 * The strings are copied, so the object does not depend on the arguments afterwards.
 *
 * @param dwLinkID - Unique identifier for the link
 * @param strSourceURL - URL of the page that has to contain the link
 * @param strTargetURL - URL that the link has to point to
 * @param strURLName - Text the link has to show; empty accepts any text
 * @param nPageRank - PageRank value of the link, supplied by the user
 * @param bStatus - Result of the last check (true = the link was found)
 */
CLinkData::CLinkData(DWORD dwLinkID, CString strSourceURL, CString strTargetURL, CString strURLName, int nPageRank, bool bStatus)
{
	m_dwLinkID = dwLinkID;
	m_strSourceURL = strSourceURL;
	m_strTargetURL = strTargetURL;
	m_strURLName = strURLName;
	m_nPageRank = nPageRank;
	m_bStatus = bStatus;
}

/**
 * Destructor
 *
 * Nothing has to be released by hand: the CString members free themselves.
 */
CLinkData::~CLinkData()
{
}

/**
 * IsValidLink - Validates if the link exists on the source page
 *
 * The check goes through these steps:
 *   1. the URLs and the name are taken from the members and cleaned up (see TrimURL and DecodeEntities);
 *   2. the source page is downloaded into memory (see FetchPage);
 *   3. the bytes are decoded with the character set that the page declares (see DecodePage);
 *   4. the text is searched for an anchor that points to the target and shows the expected name (see HasLink).
 *
 * Only http and https pages can be checked. The function reads nothing but the members of this object and
 * changes none of them, so it can run on a worker thread against a private copy of the link. It does not
 * catch exceptions (a failed allocation, for one); the caller has to, as CLinkVerifier::Work does.
 *
 * @param stopToken - Lets another thread cancel the check, even while the download waits for the server
 * @return true if the link is found on the source page; false if it is not, if the page cannot be
 *         downloaded, if the target is empty or if the check is cancelled
 */
bool CLinkData::IsValidLink(std::stop_token stopToken) const
{
	// Step 1: surrounding blanks are cut off, and the target is entity-decoded (&amp; and the like) just as the hrefs
	// of the page are before they are compared with it, so that both sides are in the same form
	const std::wstring strSourceURL = TrimURL(std::wstring_view(m_strSourceURL.GetString(), static_cast<size_t>(m_strSourceURL.GetLength())));
	const std::wstring strTargetURL = TrimURL(DecodeEntities(std::wstring_view(m_strTargetURL.GetString(), static_cast<size_t>(m_strTargetURL.GetLength()))));
	const std::wstring strURLName(m_strURLName.GetString(), static_cast<size_t>(m_strURLName.GetLength()));
	// A link without a target cannot be found on any page
	if (strTargetURL.empty())
		return false;

	TRACE(_T("Checking %s...\n"), strSourceURL.c_str());

	// Step 2: download the page; anything but a finished download (a bad address, an error status, a cancel) leaves the link unverified
	SPage page;
	const EFetch eFetch = FetchPage(strSourceURL, stopToken, page);
	if (eFetch != EFetch::Done)
	{
		TRACE(_T("FetchPage(%s) has %s\n"), strSourceURL.c_str(), (eFetch == EFetch::Cancelled) ? _T("been cancelled") : _T("failed"));
		return false;
	}

	// The links on the page are relative to the address that was finally served, which a redirect may have changed;
	// when WinINet could not tell that address, the source address is the best guess
	const std::wstring& strPageURL = page.strFinalURL.empty() ? strSourceURL : page.strFinalURL;
	// Steps 3 and 4: decode the page into text and look for the link in it
	if (!HasLink(DecodePage(page.strBody, page.strContentType), strPageURL, strTargetURL, strURLName))
	{
		TRACE(_T("HasLink(%s) has failed\n"), strSourceURL.c_str());
		return false;
	}
	return true;
}

///////////////////////////////////////////////////////////////////////////////
// CLinkSnapshot member functions
///////////////////////////////////////////////////////////////////////////////

/**
 * Default constructor - Creates an empty snapshot
 */
CLinkSnapshot::CLinkSnapshot()
{
}

/**
 * Destructor - Cleans up all link data objects
 *
 * The snapshot owns its links, so they are deleted together with it.
 */
CLinkSnapshot::~CLinkSnapshot()
{
	// RemoveAll always succeeds; VERIFY keeps the call in the release build too
	VERIFY(RemoveAll());
}

/**
 * RemoveAll - Deletes all link data objects and clears the array
 *
 * The identifier counter is not reset, so an identifier is not handed out again after this call.
 *
 * @return always true
 */
bool CLinkSnapshot::RemoveAll()
{
	// The array holds only pointers, so every object has to be deleted by hand
	const int nSize = (int)m_arrLinkList.GetSize();
	for (int nIndex = 0; nIndex < nSize; nIndex++)
	{
		CLinkData* pLinkData = m_arrLinkList.GetAt(nIndex);
		ASSERT(pLinkData != nullptr);
		delete pLinkData;
		pLinkData = nullptr;
	}
	// The pointers in the array are dangling now, so the array is emptied
	m_arrLinkList.RemoveAll();
	return true;
}

/**
 * Refresh - Refreshes the link snapshot (placeholder for future implementation)
 *
 * Does nothing yet. The links are checked by CLinkView::RefreshList(), not by the snapshot.
 *
 * @return always true
 */
bool CLinkSnapshot::Refresh()
{
	return true;
}

/**
 * SelectLink - Finds and returns a link by its ID
 *
 * @param dwLinkID - The unique identifier of the link to find
 * @return Pointer to the CLinkData object if found, nullptr otherwise; the object stays owned by the snapshot
 */
CLinkData* CLinkSnapshot::SelectLink(DWORD dwLinkID)
{
	// Linear search: the array is kept in insertion order, it is not indexed by ID
	const int nSize = (int)m_arrLinkList.GetSize();
	for (int nIndex = 0; nIndex < nSize; nIndex++)
	{
		CLinkData* pLinkData = m_arrLinkList.GetAt(nIndex);
		ASSERT(pLinkData != nullptr);
		if (pLinkData->GetLinkID() == dwLinkID)
		{
			return pLinkData;
		}
	}
	// No link has that ID
	return nullptr;
}

/**
 * InsertLink - Creates and adds a new link to the snapshot
 *
 * The new link goes to the end of the list and is owned by the snapshot from then on.
 *
 * @param strSourceURL - URL of the page that has to contain the link
 * @param strTargetURL - URL that the link has to point to
 * @param strURLName - Text the link has to show; empty accepts any text
 * @param nPageRank - PageRank value of the link
 * @param bStatus - Initial validation status
 * @return The ID assigned to the new link
 */
DWORD CLinkSnapshot::InsertLink(CString strSourceURL, CString strTargetURL, CString strURLName, int nPageRank, bool bStatus)
{
	// The counter is incremented before it is used, so the first link of the process gets ID 1 and 0 is never handed out
	CLinkData* pLinkData = new CLinkData(++m_dwLastID, strSourceURL, strTargetURL, strURLName, nPageRank, bStatus);
	// From here on the array owns the object; RemoveAll or DeleteLink will delete it
	m_arrLinkList.Add(pLinkData);
	return m_dwLastID;
}

/**
 * DeleteLink - Removes a link from the snapshot by its ID
 *
 * The object is deleted, so a pointer to it that was obtained earlier (from GetAt or SelectLink) is not
 * valid any more.
 *
 * @param dwLinkID - The unique identifier of the link to delete
 * @return true if the link was found and deleted, false otherwise
 */
bool CLinkSnapshot::DeleteLink(DWORD dwLinkID)
{
	// Linear search for the link
	const int nSize = (int)m_arrLinkList.GetSize();
	for (int nIndex = 0; nIndex < nSize; nIndex++)
	{
		CLinkData* pLinkData = m_arrLinkList.GetAt(nIndex);
		ASSERT(pLinkData != nullptr);
		if (pLinkData->GetLinkID() == dwLinkID)
		{
			// The pointer leaves the array before the object is deleted, so the array never holds a dangling pointer
			m_arrLinkList.RemoveAt(nIndex);
			delete pLinkData;
			pLinkData = nullptr;
			return true;
		}
	}
	// No link has that ID
	return false;
}

///////////////////////////////////////////////////////////////////////////////
// Text conversion and configuration file helpers (used by LoadConfig and SaveConfig)
///////////////////////////////////////////////////////////////////////////////

/**
 * utf8_to_wstring - Converts a UTF-8 encoded string to a wide string
 *
 * An empty string gives an empty result.
 *
 * @param string - The UTF-8 encoded string to convert
 * @return The converted wide string
 * @throws std::runtime_error if conversion fails
 */
std::wstring utf8_to_wstring(const std::string& string)
{
	// There is nothing to convert, and the Windows function reports an input length of 0 as an error
	if (string.empty())
	{
		return L"";
	}

	// The first call, without an output buffer, only returns how many wide characters are needed
	const auto size_needed = MultiByteToWideChar(CP_UTF8, 0, string.data(), (int)string.size(), nullptr, 0);
	if (size_needed <= 0)
	{
		throw std::runtime_error("MultiByteToWideChar() failed: " + std::to_string(size_needed));
	}

	// The second call fills a string of exactly that size
	std::wstring result(size_needed, 0);
	MultiByteToWideChar(CP_UTF8, 0, string.data(), (int)string.size(), result.data(), size_needed);
	return result;
}

/**
 * wstring_to_utf8 - Converts a wide string to UTF-8 encoding
 *
 * An empty string gives an empty result.
 *
 * @param wide_string - The wide string to convert
 * @return The UTF-8 encoded string
 * @throws std::runtime_error if conversion fails
 */
std::string wstring_to_utf8(const std::wstring& wide_string)
{
	// There is nothing to convert, and the Windows function reports an input length of 0 as an error
	if (wide_string.empty())
	{
		return "";
	}

	// The first call, without an output buffer, only returns how many bytes are needed
	const auto size_needed = WideCharToMultiByte(CP_UTF8, 0, wide_string.data(), (int)wide_string.size(), nullptr, 0, nullptr, nullptr);
	if (size_needed <= 0)
	{
		throw std::runtime_error("WideCharToMultiByte() failed: " + std::to_string(size_needed));
	}

	// The second call fills a string of exactly that size
	std::string result(size_needed, 0);
	WideCharToMultiByte(CP_UTF8, 0, wide_string.data(), (int)wide_string.size(), result.data(), size_needed, nullptr, nullptr);
	return result;
}

/**
 * GetModuleFileName - Returns the full path of the running executable; defined in IntelliLink.cpp
 *
 * @param pdwLastError - Optional; receives ERROR_SUCCESS, or the error code when the path cannot be obtained
 * @return The full path of the executable, or an empty string on failure
 */
CString GetModuleFileName(_Inout_opt_ DWORD* pdwLastError = nullptr);

/**
 * GetConfigFilePath - Determines the path to the configuration XML file
 *
 * The file is called ConfigLink.xml and lives in the profile folder of the current user. When that folder
 * cannot be determined, the file is looked for next to the executable instead. The path is UTF-8 encoded,
 * because the file functions of TinyXML2 take narrow strings.
 *
 * @return The full path to ConfigLink.xml in the user's profile directory,
 *         or in the application directory if profile path is unavailable
 * @throws std::runtime_error if the path cannot be converted to UTF-8
 */
const CStringA GetConfigFilePath()
{
	WCHAR* lpszSpecialFolderPath = nullptr;

	// Try to get the user's profile directory
	if ((SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &lpszSpecialFolderPath)) == S_OK)
	{
		// Copy the path, then give the memory that the shell allocated back
		std::wstring result(lpszSpecialFolderPath);
		CoTaskMemFree(lpszSpecialFolderPath);
		result += _T("\\ConfigLink.xml");
		return wstring_to_utf8(result).c_str();
	}

	// Fallback: use the application directory; the name of the executable is replaced by ConfigLink.xml
	CString strFilePath{ GetModuleFileName() };
	std::filesystem::path strFullPath{ strFilePath.GetString() };
	strFullPath.replace_filename(_T("ConfigLink"));
	strFullPath.replace_extension(_T(".xml"));
	return wstring_to_utf8(strFullPath).c_str();
}

/**
 * LoadConfig - Loads link data from the XML configuration file
 *
 * This function uses TinyXML2 to parse the XML file and populate the link list with stored link data.
 * The links that the snapshot holds are discarded first, so the snapshot is empty afterwards even when the
 * file cannot be loaded.
 *
 * The file has to be laid out as SaveConfig writes it: the XML declaration, a root element named
 * APPLICATION_NAME and, inside it, one URL element for each link with the attributes Source, Target, Name
 * and PageRank. A URL element that lacks one of the attributes is skipped. The ID that SaveConfig wrote as
 * the text of the element is not read: the links are numbered again, and every link starts as not verified,
 * because the status is not stored.
 * Reference: https://shilohjames.wordpress.com/2014/04/27/tinyxml2-tutorial/
 *
 * @return true if the file was read and has a root element (even when it holds no links), false otherwise
 * @throws std::runtime_error if a stored string cannot be converted from UTF-8
 */
bool CLinkSnapshot::LoadConfig()
{
	// Clear existing data
	VERIFY(RemoveAll());

	// Filled in by QueryAttribute for each element; the strings stay owned by the document
	const char* lpszSource = nullptr;
	const char* lpszTarget = nullptr;
	const char* lpszURL_Name = nullptr;
	int nPageRank = 0;

	tinyxml2::XMLDocument xmlDocument;

	// Load the XML configuration file
	if (xmlDocument.LoadFile(GetConfigFilePath()) == tinyxml2::XML_SUCCESS)
	{
		// Get the XML declaration node
		tinyxml2::XMLNode* xmlNode = xmlDocument.FirstChild();
		if (xmlNode != nullptr)
		{
			// Get the root element (APPLICATION_NAME)
			tinyxml2::XMLNode* xmlRoot = xmlNode->NextSibling();
			if (xmlRoot != nullptr)
			{
				// Iterate through all URL elements
				tinyxml2::XMLElement* xmlElement = xmlRoot->FirstChildElement("URL");
				while (xmlElement != nullptr)
				{
					// Read the attributes; an element that lacks one of them is skipped
					if ((xmlElement->QueryAttribute("Source", &lpszSource) == tinyxml2::XML_SUCCESS) &&
						(xmlElement->QueryAttribute("Target", &lpszTarget) == tinyxml2::XML_SUCCESS) &&
						(xmlElement->QueryAttribute("Name", &lpszURL_Name) == tinyxml2::XML_SUCCESS) &&
						(xmlElement->QueryAttribute("PageRank", &nPageRank) == tinyxml2::XML_SUCCESS))
					{
						// Convert UTF-8 strings to wide strings
						CString strSourceURL = utf8_to_wstring(lpszSource).c_str();
						CString strTargetURL = utf8_to_wstring(lpszTarget).c_str();
						CString strURL_Name = utf8_to_wstring(lpszURL_Name).c_str();

						// Create and add the link data object. The IDs come from the same counter as InsertLink, so they never
						// collide, and the status is not stored in the file, so every link starts as not verified
						CLinkData* pLinkData = new CLinkData(++m_dwLastID, strSourceURL, strTargetURL, strURL_Name, nPageRank, false);
						m_arrLinkList.Add(pLinkData);
					}

					// Move to the next URL element
					xmlElement = xmlElement->NextSiblingElement("URL");
				}
				// A file with a root element is a valid configuration, even if it holds no links
				return true;
			}
		}
	}
	// The file is missing, damaged or not laid out the way SaveConfig writes it
	return false;
}

/**
 * SaveConfig - Saves the current link data to the XML configuration file
 *
 * This function uses TinyXML2 to create an XML document and serialize all link data to the configuration
 * file, replacing what the file held before. It writes the XML declaration, a root element named
 * APPLICATION_NAME and one URL element for each link, with the attributes Source, Target, Name and
 * PageRank and the ID of the link as the text of the element. The verification status is not saved.
 * Reference: https://shilohjames.wordpress.com/2014/04/27/tinyxml2-tutorial/
 *
 * @return true if the configuration was successfully saved, false otherwise
 * @throws std::runtime_error if a string cannot be converted to UTF-8
 */
bool CLinkSnapshot::SaveConfig()
{
	tinyxml2::XMLDocument xmlDocument;

	// Create the XML declaration
	tinyxml2::XMLNode* xmlNode = xmlDocument.InsertFirstChild(xmlDocument.NewDeclaration());

	// Create the root element
	tinyxml2::XMLElement* xmlRoot = xmlDocument.NewElement(APPLICATION_NAME);
	if (xmlRoot != nullptr)
	{
		xmlDocument.InsertAfterChild(xmlNode, xmlRoot);

		// Iterate through all links and save them
		const int nSize = (int)m_arrLinkList.GetSize();
		for (int nIndex = 0; nIndex < nSize; nIndex++)
		{
			CLinkData* pLinkData = m_arrLinkList.GetAt(nIndex);
			ASSERT(pLinkData != nullptr);

			// Create a URL element for each link
			tinyxml2::XMLElement* xmlElement = xmlDocument.NewElement("URL");
			if (xmlElement != nullptr)
			{
				// Set attributes with UTF-8 encoded strings
				xmlElement->SetAttribute("Source", wstring_to_utf8(std::wstring(pLinkData->GetSourceURL())).c_str());
				xmlElement->SetAttribute("Target", wstring_to_utf8(std::wstring(pLinkData->GetTargetURL())).c_str());
				xmlElement->SetAttribute("Name", wstring_to_utf8(std::wstring(pLinkData->GetURLName())).c_str());
				xmlElement->SetAttribute("PageRank", pLinkData->GetPageRank());
				// The ID is written for reference only; LoadConfig does not read it
				xmlElement->SetText((int)pLinkData->GetLinkID());
				xmlRoot->InsertEndChild(xmlElement);
			}
		}

		// Save the document to file
		if (xmlDocument.SaveFile(GetConfigFilePath()) == tinyxml2::XML_SUCCESS)
			return true;
	}
	// The document could not be built or the file could not be written
	return false;
}
