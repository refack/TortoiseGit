// TortoiseGit - a Windows shell extension for easy version control

// Copyright (C) 2008-2026 - TortoiseGit
// wildmatch: Copyright Rich $alz (1986), Wayne Davison, and the git project
// dir.c pattern matching: Copyright the git project

// This program is free software; you can redistribute it and/or
// modify it under the terms of the GNU General Public License
// as published by the Free Software Foundation; either version 2
// of the License, or (at your option) any later version.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.

// You should have received a copy of the GNU General Public License
// along with this program; if not, write to the Free Software Foundation,
// 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301 USA.
//

// The exclude-list verbs, in process. TortoiseShell (inside explorer.exe) and
// TGitCache call them per path and never call git_init, so they cannot go to a
// per-working-copy git server (doc\GitServer.md, open question 1, option a).
//
// This is a line-for-line port of git v2.56.1's wildmatch.c (dowild) and of
// dir.c's parse_path_pattern, simple_length, no_wildcard, add_pattern,
// match_basename, match_pathname, fnmatch_icase_mem,
// last_matching_pattern_from_list and path_matches_pattern_list (the non-cone
// branch). Character classes use git's own sane_ctype table (ctype.c), never
// <cctype> or _strnicmp: the host process's locale is not "C", and git's
// isspace() excludes \v and \f.
//
// Differences from the in-process original, all deliberate:
// - ignorecase is honoured per call; no git global is written (gitdll.c:713
//   wrote ignore_case, a data race, and does not compile on v2.56).
// - The pattern *and* the base are copied into the list; nothing points into
//   the caller's buffer any more.
// - A MUSTBEDIR pattern ("dir/") checked with *dtype == DT_UNKNOWN does not
//   match: git would resolve the type from the index or lstat(), and with no
//   index (git passed NULL) the original dereferenced a null index_state.
//   TortoiseGit always passes DT_DIR or DT_REG (gitindex.ixx:1635).

#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

#include "gitdll.h"

namespace
{

using uchar = unsigned char;

// ---- git's sane ctype (sane-ctype.h, ctype.c) ------------------------------

namespace ctype
{
enum : uchar
{
	S = 0x01, // GIT_SPACE
	D = 0x02, // GIT_DIGIT
	A = 0x04, // GIT_ALPHA
	G = 0x08, // GIT_GLOB_SPECIAL: *, ?, [, backslash
	R = 0x10, // GIT_REGEX_SPECIAL: $, (, ), +, ., ^, {, |
	P = 0x20, // GIT_PATHSPEC_MAGIC: other non-alnum, except for ] and }
	X = 0x40, // GIT_CNTRL
	U = 0x80, // GIT_PUNCT
	Z = X | S,
};

// ctype.c, verbatim; nothing in the 128..255 range.
constexpr uchar table[256] = {
	X, X, X, X, X, X, X, X, X, Z, Z, X, X, Z, X, X, /*   0.. 15 */
	X, X, X, X, X, X, X, X, X, X, X, X, X, X, X, X, /*  16.. 31 */
	S, P, P, P, R, P, P, P, R, R, G, R, P, P, R, P, /*  32.. 47 */
	D, D, D, D, D, D, D, D, D, D, P, P, P, P, P, G, /*  48.. 63 */
	P, A, A, A, A, A, A, A, A, A, A, A, A, A, A, A, /*  64.. 79 */
	A, A, A, A, A, A, A, A, A, A, A, G, G, U, R, P, /*  80.. 95 */
	P, A, A, A, A, A, A, A, A, A, A, A, A, A, A, A, /*  96..111 */
	A, A, A, A, A, A, A, A, A, A, A, R, R, U, P, X, /* 112..127 */
};

constexpr bool test(const uchar c, const unsigned mask) { return (table[c] & mask) != 0; }

constexpr bool is_ascii(const uchar c) { return (c & ~0x7Fu) == 0; }
constexpr bool is_space(const uchar c) { return test(c, S); }
constexpr bool is_digit(const uchar c) { return test(c, D); }
constexpr bool is_alpha(const uchar c) { return test(c, A); }
constexpr bool is_alnum(const uchar c) { return test(c, A | D); }
constexpr bool is_print(const uchar c) { return c >= 0x20 && c <= 0x7E; }
constexpr bool is_cntrl(const uchar c) { return test(c, X); }
constexpr bool is_punct(const uchar c) { return test(c, U | R | G | P); }
constexpr bool is_xdigit(const uchar c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
constexpr bool is_glob_special(const uchar c) { return test(c, G); }

constexpr bool is_case(const uchar c, const bool lower)
{
	if (!test(c, A))
		return false;
	return lower ? (c & 0x20) != 0 : (c & 0x20) == 0;
}
constexpr bool is_lower(const uchar c) { return is_case(c, true); }
constexpr bool is_upper(const uchar c) { return is_case(c, false); }
constexpr uchar to_lower(const uchar c) { return test(c, A) ? static_cast<uchar>((c & ~0x20) | 0x20) : c; }
constexpr uchar to_upper(const uchar c) { return test(c, A) ? static_cast<uchar>(c & ~0x20) : c; }
} // namespace ctype

// ---- wildmatch.c ------------------------------------------------------------

constexpr unsigned WM_CASEFOLD = 1;
constexpr unsigned WM_PATHNAME = 2;
constexpr int WM_NOMATCH = 1;
constexpr int WM_MATCH = 0;
constexpr int WM_ABORT_ALL = -1;
constexpr int WM_ABORT_TO_STARSTAR = -2;

constexpr uchar NEGATE_CLASS = '!';
constexpr uchar NEGATE_CLASS2 = '^';

// wildmatch.c's ISxxx macros: STDC_HEADERS is not defined there, so ISASCII is
// git's isascii; isblank and isgraph are not git macros (their #ifdef
// fallbacks), which in the "C" locale give the same sets.
bool ISBLANK(const uchar c) { return c == ' ' || c == '\t'; }
bool ISGRAPH(const uchar c) { return ctype::is_ascii(c) && ctype::is_print(c) && !ctype::is_space(c); }
bool ISPRINT(const uchar c) { return ctype::is_ascii(c) && ctype::is_print(c); }
bool ISDIGIT(const uchar c) { return ctype::is_ascii(c) && ctype::is_digit(c); }
bool ISALNUM(const uchar c) { return ctype::is_ascii(c) && ctype::is_alnum(c); }
bool ISALPHA(const uchar c) { return ctype::is_ascii(c) && ctype::is_alpha(c); }
bool ISCNTRL(const uchar c) { return ctype::is_ascii(c) && ctype::is_cntrl(c); }
bool ISLOWER(const uchar c) { return ctype::is_ascii(c) && ctype::is_lower(c); }
bool ISPUNCT(const uchar c) { return ctype::is_ascii(c) && ctype::is_punct(c); }
bool ISSPACE(const uchar c) { return ctype::is_ascii(c) && ctype::is_space(c); }
bool ISUPPER(const uchar c) { return ctype::is_ascii(c) && ctype::is_upper(c); }
bool ISXDIGIT(const uchar c) { return ctype::is_ascii(c) && ctype::is_xdigit(c); }

bool CC_EQ(const uchar* cls, const int len, const char* litmatch)
{
	const size_t litlen = std::strlen(litmatch);
	return static_cast<size_t>(len) == litlen && *cls == static_cast<uchar>(*litmatch)
		&& std::strncmp(reinterpret_cast<const char*>(cls), litmatch, litlen) == 0;
}

/* Match pattern "p" against "text" */
int dowild(const uchar* p, const uchar* text, const unsigned flags)
{
	uchar p_ch;
	const uchar* pattern = p;

	for (; (p_ch = *p) != '\0'; text++, p++)
	{
		int matched, match_slash, negated;
		uchar t_ch, prev_ch;
		if ((t_ch = *text) == '\0' && p_ch != '*')
			return WM_ABORT_ALL;
		if ((flags & WM_CASEFOLD) && ISUPPER(t_ch))
			t_ch = ctype::to_lower(t_ch);
		if ((flags & WM_CASEFOLD) && ISUPPER(p_ch))
			p_ch = ctype::to_lower(p_ch);
		switch (p_ch)
		{
		case '\\':
			/* Literal match with following character.  Note that the test
			 * in "default" handles the p[1] == '\0' failure case. */
			p_ch = *++p;
			[[fallthrough]];
		default:
			if (t_ch != p_ch)
				return WM_NOMATCH;
			continue;
		case '?':
			/* Match anything but '/'. */
			if ((flags & WM_PATHNAME) && t_ch == '/')
				return WM_NOMATCH;
			continue;
		case '*':
			if (*++p == '*')
			{
				const uchar* prev_p = p;
				while (*++p == '*')
				{
				}
				if (!(flags & WM_PATHNAME))
					/* without WM_PATHNAME, '*' == '**' */
					match_slash = 1;
				else if ((prev_p - pattern < 2 || *(prev_p - 2) == '/') && (*p == '\0' || *p == '/' || (p[0] == '\\' && p[1] == '/')))
				{
					/*
					 * Assuming we already match 'foo/' and are at
					 * <star star slash>, just assume it matches
					 * nothing and go ahead match the rest of the
					 * pattern with the remaining string. This
					 * helps make foo/<*><*>/bar (<> because
					 * otherwise it breaks C comment syntax) match
					 * both foo/bar and foo/a/bar.
					 */
					if (p[0] == '/' && dowild(p + 1, text, flags) == WM_MATCH)
						return WM_MATCH;
					match_slash = 1;
				}
				else /* WM_PATHNAME is set */
					match_slash = 0;
			}
			else
				/* without WM_PATHNAME, '*' == '**' */
				match_slash = flags & WM_PATHNAME ? 0 : 1;
			if (*p == '\0')
			{
				/* Trailing "**" matches everything.  Trailing "*" matches
				 * only if there are no more slash characters. */
				if (!match_slash)
				{
					if (std::strchr(reinterpret_cast<const char*>(text), '/'))
						return WM_ABORT_TO_STARSTAR;
				}
				return WM_MATCH;
			}
			else if (!match_slash && *p == '/')
			{
				/*
				 * _one_ asterisk followed by a slash
				 * with WM_PATHNAME matches the next
				 * directory
				 */
				const char* slash = std::strchr(reinterpret_cast<const char*>(text), '/');
				if (!slash)
					return WM_ABORT_ALL;
				text = reinterpret_cast<const uchar*>(slash);
				/* the slash is consumed by the top-level for loop */
				break;
			}
			while (true)
			{
				if (t_ch == '\0')
					break;
				/*
				 * Try to advance faster when an asterisk is
				 * followed by a literal. We know in this case
				 * that the string before the literal
				 * must belong to "*".
				 * If match_slash is false, do not look past
				 * the first slash as it cannot belong to '*'.
				 */
				if (!ctype::is_glob_special(*p))
				{
					p_ch = *p;
					if ((flags & WM_CASEFOLD) && ISUPPER(p_ch))
						p_ch = ctype::to_lower(p_ch);
					while ((t_ch = *text) != '\0' && (match_slash || t_ch != '/'))
					{
						if ((flags & WM_CASEFOLD) && ISUPPER(t_ch))
							t_ch = ctype::to_lower(t_ch);
						if (t_ch == p_ch)
							break;
						text++;
					}
					if (t_ch != p_ch)
					{
						if (match_slash)
							return WM_ABORT_ALL;
						else
							return WM_ABORT_TO_STARSTAR;
					}
				}
				if ((matched = dowild(p, text, flags)) != WM_NOMATCH)
				{
					if (!match_slash || matched != WM_ABORT_TO_STARSTAR)
						return matched;
				}
				else if (!match_slash && t_ch == '/')
					return WM_ABORT_TO_STARSTAR;
				t_ch = *++text;
			}
			return WM_ABORT_ALL;
		case '[':
			p_ch = *++p;
			if (p_ch == NEGATE_CLASS2)
				p_ch = NEGATE_CLASS;
			/* Assign literal 1/0 because of "matched" comparison. */
			negated = p_ch == NEGATE_CLASS ? 1 : 0;
			if (negated)
			{
				/* Inverted character class. */
				p_ch = *++p;
			}
			prev_ch = 0;
			matched = 0;
			do
			{
				if (!p_ch)
					return WM_ABORT_ALL;
				if (p_ch == '\\')
				{
					p_ch = *++p;
					if (!p_ch)
						return WM_ABORT_ALL;
					if (t_ch == p_ch)
						matched = 1;
				}
				else if (p_ch == '-' && prev_ch && p[1] && p[1] != ']')
				{
					p_ch = *++p;
					if (p_ch == '\\')
					{
						p_ch = *++p;
						if (!p_ch)
							return WM_ABORT_ALL;
					}
					if (t_ch <= p_ch && t_ch >= prev_ch)
						matched = 1;
					else if ((flags & WM_CASEFOLD) && ISLOWER(t_ch))
					{
						const uchar t_ch_upper = ctype::to_upper(t_ch);
						if (t_ch_upper <= p_ch && t_ch_upper >= prev_ch)
							matched = 1;
					}
					p_ch = 0; /* This makes "prev_ch" get set to 0. */
				}
				else if (p_ch == '[' && p[1] == ':')
				{
					const uchar* s;
					for (s = p += 2; (p_ch = *p) && p_ch != ']'; p++)
					{
					} /*SHARED ITERATOR*/
					if (!p_ch)
						return WM_ABORT_ALL;
					const int i = static_cast<int>(p - s - 1);
					if (i < 0 || p[-1] != ':')
					{
						/* Didn't find ":]", so treat like a normal set. */
						p = s - 2;
						p_ch = '[';
						if (t_ch == p_ch)
							matched = 1;
						goto next;
					}
					if (CC_EQ(s, i, "alnum"))
					{
						if (ISALNUM(t_ch))
							matched = 1;
					}
					else if (CC_EQ(s, i, "alpha"))
					{
						if (ISALPHA(t_ch))
							matched = 1;
					}
					else if (CC_EQ(s, i, "blank"))
					{
						if (ISBLANK(t_ch))
							matched = 1;
					}
					else if (CC_EQ(s, i, "cntrl"))
					{
						if (ISCNTRL(t_ch))
							matched = 1;
					}
					else if (CC_EQ(s, i, "digit"))
					{
						if (ISDIGIT(t_ch))
							matched = 1;
					}
					else if (CC_EQ(s, i, "graph"))
					{
						if (ISGRAPH(t_ch))
							matched = 1;
					}
					else if (CC_EQ(s, i, "lower"))
					{
						if (ISLOWER(t_ch))
							matched = 1;
					}
					else if (CC_EQ(s, i, "print"))
					{
						if (ISPRINT(t_ch))
							matched = 1;
					}
					else if (CC_EQ(s, i, "punct"))
					{
						if (ISPUNCT(t_ch))
							matched = 1;
					}
					else if (CC_EQ(s, i, "space"))
					{
						if (ISSPACE(t_ch))
							matched = 1;
					}
					else if (CC_EQ(s, i, "upper"))
					{
						if (ISUPPER(t_ch))
							matched = 1;
						else if ((flags & WM_CASEFOLD) && ISLOWER(t_ch))
							matched = 1;
					}
					else if (CC_EQ(s, i, "xdigit"))
					{
						if (ISXDIGIT(t_ch))
							matched = 1;
					}
					else /* malformed [:class:] string */
						return WM_ABORT_ALL;
					p_ch = 0; /* This makes "prev_ch" get set to 0. */
				}
				else if (t_ch == p_ch)
					matched = 1;
			next:
				prev_ch = p_ch;
				p_ch = *++p;
			} while (p_ch != ']');
			if (matched == negated || ((flags & WM_PATHNAME) && t_ch == '/'))
				return WM_NOMATCH;
			continue;
		}
	}

	return *text ? WM_NOMATCH : WM_MATCH;
}

/* Match the "pattern" against the "text" string. */
int wildmatch(const char* pattern, const char* text, const unsigned flags)
{
	const int res = dowild(reinterpret_cast<const uchar*>(pattern), reinterpret_cast<const uchar*>(text), flags);
	return res == WM_MATCH ? WM_MATCH : WM_NOMATCH;
}

// ---- dir.c --------------------------------------------------------------------

constexpr unsigned PATTERN_FLAG_NODIR = 1;
constexpr unsigned PATTERN_FLAG_ENDSWITH = 4;
constexpr unsigned PATTERN_FLAG_MUSTBEDIR = 8;
constexpr unsigned PATTERN_FLAG_NEGATIVE = 16;

struct PathPattern
{
	std::string pattern; // patternlen bytes, NUL-terminated (FLEX_ALLOC_MEM)
	int patternlen = 0;
	int nowildcardlen = 0;
	std::string base; // a copy of the caller's base[0..baselen)
	int baselen = 0;
	unsigned flags = 0;
	int srcpos = 0;
};

struct PatternList
{
	std::vector<PathPattern> patterns;
};

/*
 * git's fspathncmp with the ignore-case decision passed in: strncasecmp is
 * _strnicmp in the "C" locale, i.e. an ASCII-only fold. Stops at NUL like
 * strncmp.
 */
int fspathncmp(const char* a, const char* b, const size_t count, const bool icase)
{
	for (size_t i = 0; i < count; ++i)
	{
		uchar ca = static_cast<uchar>(a[i]);
		uchar cb = static_cast<uchar>(b[i]);
		if (icase)
		{
			ca = ctype::to_lower(ca);
			cb = ctype::to_lower(cb);
		}
		if (ca != cb)
			return ca < cb ? -1 : 1;
		if (!ca)
			return 0;
	}
	return 0;
}

/*
 * Return the length of the "simple" part of a path match limiter.
 */
int simple_length(const char* match)
{
	int len = -1;

	for (;;)
	{
		const uchar c = static_cast<uchar>(*match++);
		len++;
		if (c == '\0' || ctype::is_glob_special(c))
			return len;
	}
}

bool no_wildcard(const char* string)
{
	return string[simple_length(string)] == '\0';
}

void parse_path_pattern(const char** pattern, int* patternlen, unsigned* flags, int* nowildcardlen)
{
	const char* p = *pattern;
	size_t i, len;

	*flags = 0;
	if (*p == '!')
	{
		*flags |= PATTERN_FLAG_NEGATIVE;
		p++;
	}
	len = std::strlen(p);
	if (len && p[len - 1] == '/')
	{
		len--;
		*flags |= PATTERN_FLAG_MUSTBEDIR;
	}
	for (i = 0; i < len; i++)
	{
		if (p[i] == '/')
			break;
	}
	if (i == len)
		*flags |= PATTERN_FLAG_NODIR;
	*nowildcardlen = simple_length(p);
	/*
	 * we should have excluded the trailing slash from 'p' too,
	 * but that's one more allocation. Instead just make sure
	 * nowildcardlen does not exceed real patternlen
	 */
	if (static_cast<size_t>(*nowildcardlen) > len)
		*nowildcardlen = static_cast<int>(len);
	if (*p == '*' && no_wildcard(p + 1))
		*flags |= PATTERN_FLAG_ENDSWITH;
	*pattern = p;
	*patternlen = static_cast<int>(len);
}

int fnmatch_icase_mem(const char* pattern, const int patternlen, const char* string, const int stringlen, unsigned flags, const bool icase)
{
	std::string pat_buf;
	std::string str_buf;
	const char* use_pat = pattern;
	const char* use_str = string;

	if (pattern[patternlen])
	{
		pat_buf.assign(pattern, static_cast<size_t>(patternlen));
		use_pat = pat_buf.c_str();
	}
	if (string[stringlen])
	{
		str_buf.assign(string, static_cast<size_t>(stringlen));
		use_str = str_buf.c_str();
	}

	if (icase)
		flags |= WM_CASEFOLD;
	return wildmatch(use_pat, use_str, flags);
}

bool match_basename(const char* basename, const int basenamelen, const char* pattern, const int prefix, const int patternlen, const unsigned flags, const bool icase)
{
	if (prefix == patternlen)
	{
		if (patternlen == basenamelen && !fspathncmp(pattern, basename, static_cast<size_t>(basenamelen), icase))
			return true;
	}
	else if (flags & PATTERN_FLAG_ENDSWITH)
	{
		/* "*literal" matching against "fooliteral" */
		if (patternlen - 1 <= basenamelen && !fspathncmp(pattern + 1, basename + basenamelen - (patternlen - 1), static_cast<size_t>(patternlen - 1), icase))
			return true;
	}
	else
	{
		if (fnmatch_icase_mem(pattern, patternlen, basename, basenamelen, 0, icase) == 0)
			return true;
	}
	return false;
}

bool match_pathname(const char* pathname, const int pathlen, const char* base, const int baselen, const char* pattern, int prefix, int patternlen, const bool icase)
{
	/*
	 * match with FNM_PATHNAME; the pattern has base implicitly
	 * in front of it.
	 */
	if (*pattern == '/')
	{
		pattern++;
		patternlen--;
		prefix--;
	}

	/*
	 * baselen does not count the trailing slash. base[] may or
	 * may not end with a trailing slash though.
	 */
	if (pathlen < baselen + 1 || (baselen && pathname[baselen] != '/') || fspathncmp(pathname, base, static_cast<size_t>(baselen), icase))
		return false;

	int namelen = baselen ? pathlen - baselen - 1 : pathlen;
	const char* name = pathname + pathlen - namelen;

	if (prefix)
	{
		/*
		 * if the non-wildcard part is longer than the
		 * remaining pathname, surely it cannot match.
		 */
		if (prefix > namelen)
			return false;

		if (fspathncmp(pattern, name, static_cast<size_t>(prefix), icase))
			return false;

		/*
		 * If the whole pattern did not have a wildcard,
		 * then our prefix match is all we need; we
		 * do not need to call fnmatch at all.
		 */
		if (patternlen == prefix && namelen == prefix)
			return true;

		/*
		 * Retain one character of the prefix to
		 * pass to fnmatch, which lets it distinguish
		 * the start of a directory component correctly.
		 */
		prefix--;
		pattern += prefix;
		patternlen -= prefix;
		name += prefix;
		namelen -= prefix;
	}

	return fnmatch_icase_mem(pattern, patternlen, name, namelen, WM_PATHNAME, icase) == 0;
}

/*
 * Scan the given exclude list in reverse to see whether pathname
 * should be ignored.  The first match (i.e. the last on the list), if
 * any, determines the fate.  Returns the exclude_list element which
 * matched, or NULL for undecided.
 */
const PathPattern* last_matching_pattern_from_list(const char* pathname, const int pathlen, const char* basename, const int* dtype, const PatternList& pl, const bool icase)
{
	if (pl.patterns.empty())
		return nullptr; /* undefined */

	for (auto it = pl.patterns.crbegin(); it != pl.patterns.crend(); ++it)
	{
		const PathPattern& pattern = *it;
		const char* exclude = pattern.pattern.c_str();
		const int prefix = pattern.nowildcardlen;

		if (pattern.flags & PATTERN_FLAG_MUSTBEDIR)
		{
			// git: *dtype = resolve_dtype(*dtype, istate, pathname, pathlen).
			// There is no index here, so DT_UNKNOWN stays unknown and the
			// pattern does not apply (see the file comment).
			if (!dtype || *dtype != DT_DIR)
				continue;
		}

		if (pattern.flags & PATTERN_FLAG_NODIR)
		{
			if (match_basename(basename, pathlen - static_cast<int>(basename - pathname), exclude, prefix, pattern.patternlen, pattern.flags, icase))
				return &pattern;
			continue;
		}

		if (match_pathname(pathname, pathlen, pattern.base.c_str(), pattern.baselen ? pattern.baselen - 1 : 0, exclude, prefix, pattern.patternlen, icase))
			return &pattern;
	}
	return nullptr;
}

} // namespace

int git_create_exclude_list(EXCLUDE_LIST* which)
{
	if (!which)
		return -1;
	*which = new (std::nothrow) PatternList{};
	return *which ? 0 : -1;
}

int git_add_exclude(const char* string, const char* base, const int baselen, const EXCLUDE_LIST which, const int lineno)
{
	if (!string || !which || baselen < 0 || (baselen && !base))
		return -1;

	try
	{
		PathPattern pattern;
		int patternlen = 0;
		unsigned flags = 0;
		int nowildcardlen = 0;
		parse_path_pattern(&string, &patternlen, &flags, &nowildcardlen);
		pattern.pattern.assign(string, static_cast<size_t>(patternlen));
		pattern.patternlen = patternlen;
		pattern.nowildcardlen = nowildcardlen;
		pattern.base.assign(base ? base : "", static_cast<size_t>(baselen));
		pattern.baselen = baselen;
		pattern.flags = flags;
		pattern.srcpos = lineno;
		static_cast<PatternList*>(which)->patterns.push_back(std::move(pattern));
	}
	catch (const std::bad_alloc&)
	{
		return -1;
	}
	return 0;
}

int git_check_excluded_1(const char* pathname, const int pathlen, const char* basename, int* dtype, const EXCLUDE_LIST el, const int ignorecase)
{
	if (!el || !pathname || pathlen < 0)
		return UNDECIDED;
	if (!basename)
		basename = pathname;

	const PathPattern* pattern = last_matching_pattern_from_list(pathname, pathlen, basename, dtype, *static_cast<const PatternList*>(el), ignorecase != 0);
	if (pattern)
		return (pattern->flags & PATTERN_FLAG_NEGATIVE) ? NOT_MATCHED : MATCHED;

	return UNDECIDED;
}

int git_free_exclude_list(const EXCLUDE_LIST which)
{
	delete static_cast<PatternList*>(which);
	return 0;
}
