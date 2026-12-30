// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	MODULE:		SyntaxLexer.cpp
//
//	PURPOSE:	Colours text a line at a time, by a syntax definition's rules.
//				At each place in a line the rules of the context it's in are
//				tried in order, and the first that matches colours its text.
//
#include "SyntaxLexer.h"
#include "../TextDocument/Unicode.h"

#include <type_traits>

namespace
{
// How deep contexts can be entered, so a definition can't enter for ever
const size_t MAX_DEPTH = 16;

uint32_t Unit(tchar_t ch)
{
    return (uint32_t)(std::make_unsigned<tchar_t>::type)ch;
}

bool IsDigit(uint32_t ch)
{
    return ch >= '0' && ch <= '9';
}

// A letter, _ or anything beyond ASCII starts a word; digits go on one
bool IsWordStart(uint32_t ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_' || ch >= 0x80;
}

bool IsWord(uint32_t ch)
{
    return IsWordStart(ch) || IsDigit(ch);
}

// A unit that continues a character, rather than starting one
bool IsContinuation(uint32_t ch)
{
    if (TCHAR_UTF8)
        return (ch & 0xC0) == 0x80;

    return ch >= UNI_SUR_LOW_START && ch <= UNI_SUR_LOW_END;
}

// How many units from at are a word: with hyphens, a - between two words
// joins them (background-color)
int WordLength(const tchar_t *text, int at, int length, bool hyphens)
{
    int end = at;

    while (end < length)
    {
        if (IsWord(Unit(text[end])))
            end++;
        else if (hyphens && text[end] == '-' && end + 1 < length && IsWord(Unit(text[end + 1])))
            end++;
        else
            break;
    }

    return end - at;
}

// How many spaces and tabs there are from end on, moving end past them
int Spaces(const tchar_t *text, int *end, int length)
{
    int from = *end;

    while (*end < length && (text[*end] == ' ' || text[*end] == '\t'))
        (*end)++;

    return *end - from;
}

// Whether a word ending at end has another word after it, as a declaration's
// type has its name: "BOOL fChecked", "TextView *view", "Foo& foo". A * or &
// between them must be against one word and spaced from the other, so "a * b"
// and "a*b" are left as sums.
bool WordFollows(const tchar_t *text, int end, int length)
{
    int before = Spaces(text, &end, length);
    int marks  = 0;
    int after  = 0;

    while (end < length && (text[end] == '*' || text[end] == '&'))
    {
        end++;
        marks++;
    }

    if (marks > 0)
    {
        after = Spaces(text, &end, length);

        if ((before > 0) == (after > 0))
            return false;
    }
    else if (before == 0)
    {
        return false;
    }

    return end < length && IsWordStart(Unit(text[end]));
}

bool IsCapital(uint32_t ch)
{
    return ch >= 'A' && ch <= 'Z';
}

// Whether the word of count units at at is capitalised, as a type's name
// often is: a capital, then a small letter somewhere after it (Foo, HashMap),
// or a lone capital (T). Capitals alone (MAX_SIZE) are usually a constant.
bool IsCapitalised(const tchar_t *text, int at, int count)
{
    if (!IsCapital(Unit(text[at])))
        return false;

    if (count == 1)
        return true;

    for (int i = at + 1; i < at + count; i++)
    {
        uint32_t ch = Unit(text[i]);

        if (ch >= 'a' && ch <= 'z')
            return true;
    }

    return false;
}

// How many units from at are a character in quotes, or 0: a quote, then one
// character or a backslash and what it escapes ('\n', '\x41', '\u{1F600}'),
// then a quote. A lifetime ('a) has no quote after it, so it isn't one.
int CharacterLength(const tchar_t *text, int at, int length)
{
    // an escape can't be longer than this: \u{10FFFF}
    const int LONGEST = 12;
    int       end     = at + 1;

    if (end >= length || text[end] == '\'')
        return 0;

    if (text[end] == '\\')
    {
        end += 2;

        while (end < length && end - at < LONGEST && text[end] != '\'')
            end++;
    }
    else
    {
        end++;

        while (end < length && IsContinuation(Unit(text[end])))
            end++;
    }

    return end < length && text[end] == '\'' ? end + 1 - at : 0;
}

// ASCII punctuation: what's printable but not a letter, digit, space or _
bool IsPunctuation(uint32_t ch)
{
    return ch > ' ' && ch < 0x7F && !IsWord(ch);
}

// How many digits there are from end on, moving end past them
int Digits(const tchar_t *text, int *end, int length)
{
    int from = *end;

    while (*end < length && IsDigit(Unit(text[*end])))
        (*end)++;

    return *end - from;
}

// How many units from at are a date or a time, as a log's lines start with:
// 2026-11-20, 20/11/2026, 12:34:56.789, or both as one, 2026-11-20T12:34:56Z.
// It's groups of digits joined by - or / (a date has two), or by : (a time:
// two digits after each, one or two before). A time can go on with a fraction
// (.789 or ,789) and a zone (Z or +01:00). Anything else is 0, for a number.
int TimestampLength(const tchar_t *text, int at, int length)
{
    int  end   = at;
    int  group = Digits(text, &end, length);
    int  dates = 0;
    bool time  = false;

    while (end + 1 < length && IsDigit(Unit(text[end + 1])))
    {
        tchar_t join  = text[end];
        int     next  = end + 1;
        int     after = Digits(text, &next, length);

        if (join == ':' && group <= 2 && after == 2)
            time = true;
        else if ((join == '-' || join == '/') && !time)
            dates++;
        else if (join == 'T' && dates >= 2 && !time)
            ;
        else if ((join == '.' || join == ',' || join == '+' || join == '-') && time)
            ;
        else
            break;

        end   = next;
        group = after;
    }

    if (time && end < length && text[end] == 'Z')
        end++;

    return time || dates >= 2 ? end - at : 0;
}

// Text from a definition (UTF-8) in the build's units
std::basic_string<tchar_t> FromUtf8(const std::string &text)
{
    std::basic_string<tchar_t> units;
    size_t                     length;

    if (TCHAR_UTF8)
        return std::basic_string<tchar_t>(text.begin(), text.end());

    length = utf8_count_utf16((const UTF8 *)text.data(), text.size());
    units.resize(length);
    utf8_to_utf16((const UTF8 *)text.data(), text.size(), (UTF16 *)&units[0], &length);
    units.resize(length);

    return units;
}

// Which list of rules a unit is in: its own for ASCII, one for the rest
int FirstUnit(uint32_t ch)
{
    return ch < 0x80 ? (int)ch : 0x80;
}

// Whether a rule can match at a character starting with this unit
bool CanStart(SyntaxPattern pattern, uint32_t first, uint32_t ch)
{
    switch (pattern)
    {
    case SyntaxPattern::Text:
        return FirstUnit(first) == FirstUnit(ch);

    case SyntaxPattern::Number:
        return IsDigit(ch) || ch == '.';

    case SyntaxPattern::Timestamp:
        return IsDigit(ch);

    case SyntaxPattern::Word:
    case SyntaxPattern::WordIn:
    case SyntaxPattern::WordBeforeWord:
    case SyntaxPattern::WordBeforeText:
        return IsWordStart(ch);

    case SyntaxPattern::Space:
        return ch == ' ' || ch == '\t';

    case SyntaxPattern::Escape:
        return ch == '\\';

    case SyntaxPattern::Punctuation:
        return IsPunctuation(ch);

    case SyntaxPattern::Character:
        return ch == '\'';

    case SyntaxPattern::Capitalised:
        return IsCapital(ch);
    }

    return false;
}

void Fill(SyntaxKind *kinds, int count, SyntaxKind kind)
{
    if (kinds == 0)
        return;

    for (int i = 0; i < count; i++)
        kinds[i] = kind;
}
}

//
//	The definition, ready to run: its text in the build's units, and its
//	lists looked up by number rather than name
//
SyntaxLexer::SyntaxLexer(const SyntaxDefinition &definition)
{
    std::map<std::string, int> listNumbers;

    for (const auto &list : definition.lists)
    {
        std::unordered_set<Text> words;

        for (const std::string &word : list.second)
            words.insert(FromUtf8(word));

        listNumbers[list.first] = (int)m_lists.size();
        m_lists.push_back(words);
    }

    m_hyphens = definition.hyphens;

    for (const SyntaxContext &context : definition.contexts)
    {
        Context ready = { context.kind, context.endOfLine, {} };

        for (const SyntaxRule &rule : context.rules)
        {
            Rule r = { rule.pattern, FromUtf8(rule.text), -1, rule.kind, rule.action, rule.enter, rule.lineStart,
                       rule.fileStart };

            if (rule.pattern == SyntaxPattern::WordIn)
                r.list = listNumbers[rule.text];

            ready.rules.push_back(r);
        }

        // for each first unit, the rules that can start there
        for (int ch = 0; ch < FIRST_UNITS; ch++)
        {
            for (size_t i = 0; i < ready.rules.size(); i++)
            {
                const Rule &r     = ready.rules[i];
                uint32_t    first = r.text.empty() ? 0 : Unit(r.text[0]);

                if (CanStart(r.pattern, first, (uint32_t)ch))
                    ready.first[ch].push_back((int)i);
            }
        }

        m_contexts.push_back(ready);
    }

    // the state lines start in: in the first context (START), and FIRST, the
    // same stack, which no line ends in
    State({ 0 });
    m_stacks.push_back({ 0 });
}

//
//	A line, from the state the line before ended in
//
int SyntaxLexer::Line(int state, const tchar_t *text, int length, SyntaxKind *kinds)
{
    std::vector<int> stack = m_stacks[state];
    bool             first = state == FIRST;
    int              at    = 0;

    while (at < length)
    {
        const Context &context = m_contexts[stack.back()];
        const Rule    *rule    = 0;
        int            matched = 0;

        for (int r : context.first[FirstUnit(Unit(text[at]))])
        {
            matched = Match(context.rules[r], text, at, length, first);

            if (matched > 0)
            {
                rule = &context.rules[r];
                break;
            }
        }

        // where no rule matches, a word is passed over whole, so no rule
        // starts part way through one
        if (rule == 0)
        {
            matched = IsWordStart(Unit(text[at])) ? WordLength(text, at, length, m_hyphens) : 1;
            Fill(kinds ? kinds + at : 0, matched, context.kind);
        }
        else
        {
            Fill(kinds ? kinds + at : 0, matched, rule->kind);

            if (rule->action == SyntaxAction::Enter && stack.size() < MAX_DEPTH)
                stack.push_back(rule->enter);

            if (rule->action == SyntaxAction::Leave && stack.size() > 1)
                stack.pop_back();
        }

        at += matched;
    }

    // contexts that last only to the end of the line
    while (stack.size() > 1 && m_contexts[stack.back()].endOfLine)
        stack.pop_back();

    return State(stack);
}

bool SyntaxLexer::Stateless() const
{
    for (const Context &context : m_contexts)
    {
        for (const Rule &rule : context.rules)
        {
            if (rule.action == SyntaxAction::Enter && !m_contexts[rule.enter].endOfLine)
                return false;
        }
    }

    return true;
}

//
//	How many units a rule matches at, or 0 if it doesn't
//
int SyntaxLexer::Match(const Rule &rule, const tchar_t *text, int at, int length, bool first)
{
    uint32_t ch   = Unit(text[at]);
    int      left = length - at;
    int      end  = at;

    if (rule.lineStart && at != 0)
        return 0;

    if (rule.fileStart && !first)
        return 0;

    switch (rule.pattern)
    {
    case SyntaxPattern::Text:
        if ((int)rule.text.size() <= left && rule.text.compare(0, rule.text.size(), text + at, rule.text.size()) == 0)
            return (int)rule.text.size();

        return 0;

    case SyntaxPattern::Number:
        if (!IsDigit(ch) && !(ch == '.' && left > 1 && IsDigit(Unit(text[at + 1]))))
            return 0;

        while (end < length && (IsWord(Unit(text[end])) || text[end] == '.'))
            end++;

        return end - at;

    case SyntaxPattern::Timestamp:
        return TimestampLength(text, at, length);

    case SyntaxPattern::Word:
        return IsWordStart(ch) ? WordLength(text, at, length, m_hyphens) : 0;

    case SyntaxPattern::WordIn:
        if (!IsWordStart(ch))
            return 0;

        end = at + WordLength(text, at, length, m_hyphens);
        m_word.assign(text + at, end - at);

        return m_lists[rule.list].count(m_word) ? end - at : 0;

    case SyntaxPattern::WordBeforeWord:
        if (!IsWordStart(ch))
            return 0;

        end = at + WordLength(text, at, length, m_hyphens);

        return WordFollows(text, end, length) ? end - at : 0;

    case SyntaxPattern::WordBeforeText:
        if (!IsWordStart(ch))
            return 0;

        end  = at + WordLength(text, at, length, m_hyphens);
        left = end;
        Spaces(text, &left, length);

        if ((int)rule.text.size() <= length - left &&
            rule.text.compare(0, rule.text.size(), text + left, rule.text.size()) == 0)
            return end - at;

        return 0;

    case SyntaxPattern::Space:
        return Spaces(text, &end, length);

    case SyntaxPattern::Escape:
        if (ch != '\\' || left < 2)
            return 0;

        // the backslash, and the whole character after it
        end = at + 2;

        while (end < length && IsContinuation(Unit(text[end])))
            end++;

        return end - at;

    case SyntaxPattern::Punctuation:
        return IsPunctuation(ch) ? 1 : 0;

    case SyntaxPattern::Character:
        return CharacterLength(text, at, length);

    case SyntaxPattern::Capitalised:
        end = WordLength(text, at, length, m_hyphens);

        return IsCapitalised(text, at, end) ? end : 0;
    }

    return 0;
}

//
//	The state a stack of contexts is: a number for each stack met so far
//
int SyntaxLexer::State(const std::vector<int> &stack)
{
    auto found = m_states.find(stack);

    if (found != m_states.end())
        return found->second;

    m_stacks.push_back(stack);
    m_states[stack] = (int)m_stacks.size() - 1;

    return (int)m_stacks.size() - 1;
}
