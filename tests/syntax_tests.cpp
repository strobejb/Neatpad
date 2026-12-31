// Copyright (c) 2004-2026 James Brown, Catch22 Solutions
// SPDX-License-Identifier: MIT

//
//	Syntax definition tests: reading .syntax files (syntax/README.md), the
//	mistakes that stop one being used, and colouring lines by one
//
#include "tests.h"
#include "../src/TextView/Syntax.h"
#include "../src/TextView/SyntaxLexer.h"

#include <fstream>
#include <sstream>

namespace
{
// A definition's text: the version marker, then its lines
std::string definition(const char *lines)
{
    return std::string("# neatpad-syntax-v1\n") + lines;
}

// The error reading text gives, or "" if it reads
std::string parse_error(const std::string &text)
{
    SyntaxDefinition def;
    std::string      error;

    if (ParseSyntax(text, &def, &error))
        return "";

    return error;
}

// C, cut down, for colouring lines
const char *const C_RULES = "language C\n"
                            "list keywords  return\n"
                            "list types     int\n"
                            "context main\n"
                            "    \"//\"              comment   enter line-comment\n"
                            "    \"/*\"              comment   enter block-comment\n"
                            "    '\"'               string    enter string\n"
                            "    number            number\n"
                            "    word in keywords  keyword\n"
                            "    word in types     type\n"
                            "context line-comment  comment  end-of-line\n"
                            "context block-comment  comment\n"
                            "    \"*/\"              comment   leave\n"
                            "context string  string  end-of-line\n"
                            "    escape            escape\n"
                            "    '\"'               string    leave\n";

// The letter for each kind, in SyntaxKind's order
const char KIND_LETTERS[] = ".cktCsenpEWIDhSiolPF";

//
//	Lines coloured one after another, each from the state the line before
//	ended in. colour() gives a line's kinds as a letter a unit: . plain,
//	c comment, k keyword, t type, s string, e escape, n number, p preprocessor,
//	h heading, S strong, i emphasis, o code, l link, P punctuation,
//	F function.
//
struct Colourer
{
    explicit Colourer(const std::string &text)
        : lexer(read(text))
    {
    }

    static SyntaxDefinition read(const std::string &text)
    {
        SyntaxDefinition def;

        CHECK(ParseSyntax(text, &def, 0));
        return def;
    }

    std::string colour(const char32_t *line)
    {
        tstring                 text = tstr(line);
        std::vector<SyntaxKind> kinds(text.size());
        std::string             letters;

        state = lexer.Line(state, text.data(), (int)text.size(), kinds.data());

        for (SyntaxKind kind : kinds)
            letters += KIND_LETTERS[(int)kind];

        return letters;
    }

    SyntaxLexer lexer;
    int         state = SyntaxLexer::FIRST; // the first line colour() gives is the file's
};

// How many units a character is in this build
size_t units(const char32_t *character)
{
    return tstr(character).size();
}

void syntax_reads_a_definition()
{
    SyntaxDefinition def;
    std::string      error;

    bool read = ParseSyntax(definition("language C\n"
                                       "files    *.c *.h\n"
                                       "\n"
                                       "list keywords  if else\n"
                                       "list keywords  return    # a list goes on\n"
                                       "\n"
                                       "context main\n"
                                       "    \"/*\"              comment   enter block-comment\n"
                                       "    '\"'               string    enter string\n"
                                       "    number            number\n"
                                       "    word in keywords  keyword\n"
                                       "\n"
                                       "context block-comment  comment\n"
                                       "    \"*/\"              comment   leave\n"
                                       "\n"
                                       "context string  string  end-of-line\n"
                                       "    escape            escape\n"
                                       "    '\"'               string    leave\n"),
                            &def, &error);

    CHECK(read);
    CHECK(error.empty());
    CHECK(def.language == "C");
    CHECK(def.files == std::vector<std::string>({ "*.c", "*.h" }));
    CHECK(def.lists["keywords"] == std::set<std::string>({ "if", "else", "return" }));
    CHECK(def.contexts.size() == 3);

    const SyntaxContext &main = def.contexts[0];

    CHECK(main.name == "main");
    CHECK(main.kind == SyntaxKind::Plain);
    CHECK(!main.endOfLine);
    CHECK(main.rules.size() == 4);

    CHECK(main.rules[0].pattern == SyntaxPattern::Text);
    CHECK(main.rules[0].text == "/*");
    CHECK(main.rules[0].kind == SyntaxKind::Comment);
    CHECK(main.rules[0].action == SyntaxAction::Enter);
    CHECK(main.rules[0].enter == 1);
    CHECK(main.rules[0].line == 9);

    CHECK(main.rules[1].text == "\"");
    CHECK(main.rules[1].enter == 2);

    CHECK(main.rules[2].pattern == SyntaxPattern::Number);
    CHECK(main.rules[2].action == SyntaxAction::Stay);

    CHECK(main.rules[3].pattern == SyntaxPattern::WordIn);
    CHECK(main.rules[3].text == "keywords");
    CHECK(main.rules[3].kind == SyntaxKind::Keyword);

    CHECK(def.contexts[1].kind == SyntaxKind::Comment);
    CHECK(def.contexts[1].rules[0].action == SyntaxAction::Leave);

    CHECK(def.contexts[2].endOfLine);
    CHECK(def.contexts[2].rules[0].pattern == SyntaxPattern::Escape);
    CHECK(!main.rules[0].lineStart);

    // a rule can match only at a line's start
    CHECK(ParseSyntax(definition("language M\ncontext main\n    \"#\"  at line-start  heading\n"), &def, &error));
    CHECK(def.contexts[0].rules[0].lineStart);
    CHECK(!def.contexts[0].rules[0].fileStart);
    CHECK(def.contexts[0].rules[0].kind == SyntaxKind::Heading);

    // or only at the file's start
    CHECK(ParseSyntax(definition("language M\ncontext main\n    \"---\"  at file-start  keyword\n"), &def, &error));
    CHECK(def.contexts[0].rules[0].lineStart);
    CHECK(def.contexts[0].rules[0].fileStart);
}

void syntax_reads_quotes_comments_and_line_endings()
{
    SyntaxDefinition def;

    // # inside a word or a quote isn't a comment; CRLF lines read as LF ones
    CHECK(ParseSyntax("# neatpad-syntax-v1\r\n"
                      "language C#\r\n"
                      "list keywords  ab#c 'in quotes'\r\n"
                      "context main\r\n"
                      "    \"#\"  preprocessor\r\n"
                      "    'say \"hi\"'  string   # a comment\r\n",
                      &def, 0));

    CHECK(def.language == "C#");
    CHECK(def.lists["keywords"] == std::set<std::string>({ "ab#c", "in quotes" }));
    CHECK(def.contexts[0].rules[0].text == "#");
    CHECK(def.contexts[0].rules[1].text == "say \"hi\"");

    // a quoted word is text to match, never a statement
    CHECK(ParseSyntax(definition("language C\ncontext main\n    \"list\"  keyword\n"), &def, 0));
    CHECK(def.contexts[0].rules[0].text == "list");

    // what Align lines up, a space in quotes kept
    CHECK(ParseSyntax(definition("language CSS\nalign \": \" \":=\"\ncontext main\n"), &def, 0));
    CHECK(def.align == std::vector<std::string>({ ": ", ":=" }));
}

void syntax_reports_mistakes_by_line()
{
    const char *ok = "language C\ncontext main\n";

    CHECK(parse_error(definition(ok)) == "");

    CHECK(parse_error("language C\ncontext main\n") == "1: the first line must be '# neatpad-syntax-v1'");
    CHECK(parse_error("") == "1: the first line must be '# neatpad-syntax-v1'");
    CHECK(parse_error(definition("context main\n")) == "2: there's no 'language' line");
    CHECK(parse_error(definition("language C\n")) == "2: there's no context");
    CHECK(parse_error(definition("language C\nlanguage D\ncontext main\n")) == "3: the language is already named");
    CHECK(parse_error(definition("language C\n\"x\" keyword\ncontext main\n")) == "3: a rule must follow a 'context'");

    CHECK(parse_error(definition("language C\ncontext main\ncontext main\n")) ==
          "4: there's already a context 'main'");
    CHECK(parse_error(definition("language C\ncontext main coment\n")) == "3: unknown kind 'coment'");
    CHECK(parse_error(definition("language C\ncontext main\n  numbers number\n")) ==
          "4: unknown statement or pattern 'numbers'");
    CHECK(parse_error(definition("language C\ncontext main\n  number\n")) == "4: a rule needs a kind after its pattern");
    CHECK(parse_error(definition("language C\ncontext main\n  \"x  keyword\n")) == "4: a quote isn't closed");
    CHECK(parse_error(definition("language C\ncontext main\n  \"\"  keyword\n")) == "4: an empty quote matches nothing");
    CHECK(parse_error(definition("language C\ncontext main\n  \"x\"  keyword  enter\n")) ==
          "4: 'enter' takes a context's name");
    CHECK(parse_error(definition("language C\ncontext main\n  \"x\"  keyword  leave now\n")) == "4: unexpected 'now'");
    CHECK(parse_error(definition("language C\ncontext main\n  \"#\"  at start  heading\n")) ==
          "4: 'at' takes 'line-start' or 'file-start'");
    CHECK(parse_error(definition("language C\nhyphenated-words yes\ncontext main\n")) ==
          "3: 'hyphenated-words' takes nothing after it");
    CHECK(parse_error(definition("language C\nalign\ncontext main\n")) == "3: 'align' takes what lines up, as \":=\"");
    CHECK(parse_error(definition("language C\nalign \"=\"\nalign \":\"\ncontext main\n")) ==
          "4: 'align' is already given");

    // names are checked once everything is defined, at the rule's line
    CHECK(parse_error(definition("language C\ncontext main\n  \"x\"  keyword  enter later\ncontext later\n")) == "");
    CHECK(parse_error(definition("language C\ncontext main\n  \"x\"  keyword  enter nowhere\n")) ==
          "4: there's no context 'nowhere'");
    CHECK(parse_error(definition("language C\ncontext main\n  word in keywords  keyword\n")) ==
          "4: there's no list 'keywords'");
}

void syntax_reads_the_definitions_neatpad_has()
{
#ifdef NEATPAD_SYNTAX_DIR
    for (const char *name : { "c.syntax", "log.syntax", "markdown.syntax", "java.syntax", "javascript.syntax",
                              "html.syntax", "css.syntax", "ini.syntax", "toml.syntax", "yaml.syntax",
                              "json.syntax", "typescript.syntax", "wat.syntax", "rust.syntax",
                              "python.syntax", "shell.syntax", "strata.syntax", "csharp.syntax", "diff.syntax",
                              "cmake.syntax", "makefile.syntax", "gitignore.syntax", "asm.syntax", "sql.syntax",
                              "dockerfile.syntax", "go.syntax", "lua.syntax", "plantuml.syntax",
                              "mermaid.syntax", "scss.syntax" })
    {
        std::ifstream     file(std::string(NEATPAD_SYNTAX_DIR) + "/" + name, std::ios::binary);
        std::stringstream text;
        SyntaxDefinition  def;
        std::string       error;

        CHECK(file.good());
        text << file.rdbuf();

        bool read = ParseSyntax(text.str(), &def, &error);

        if (!read)
            printf("%s:%s\n", name, error.c_str());

        CHECK(read);
    }
#endif
}

void lexer_colours_words_numbers_and_strings()
{
    Colourer c(definition(C_RULES));

    CHECK(c.colour(U"int x = 42;") == "ttt.....nn.");
    CHECK(c.colour(U"return \"a\\\"b\";") == "kkkkkk.sseess.");
    CHECK(c.colour(U"0x1F 3.14 .5 10ms") == "nnnn.nnnn.nn.nnnn");

    // a word no rule matches is passed over whole: no number inside it
    CHECK(c.colour(U"utf8_2 x2") == ".........");
    CHECK(c.state == SyntaxLexer::START);
}

void lexer_carries_a_block_comment_to_the_next_line()
{
    Colourer c(definition(C_RULES));

    CHECK(c.colour(U"a /* b") == "..cccc");
    CHECK(c.state != SyntaxLexer::START);

    CHECK(c.colour(U"int */ x") == "cccccc..");
    CHECK(c.state == SyntaxLexer::START);
}

void lexer_leaves_end_of_line_contexts_at_the_end()
{
    Colourer c(definition(C_RULES));

    // a string that isn't closed, and a line comment, end with their line
    CHECK(c.colour(U"x = \"open") == "....sssss");
    CHECK(c.state == SyntaxLexer::START);

    CHECK(c.colour(U"a // b") == "..cccc");
    CHECK(c.state == SyntaxLexer::START);

    CHECK(c.colour(U"int") == "ttt");
}

void lexer_colours_whole_characters()
{
    Colourer    c(definition(C_RULES));
    std::string e(units(U"\u00e9"), '.');
    std::string u(units(U"\U0001F600"), 'e');

    // a word beyond ASCII, and an escaped emoji: each unit of a character
    // takes its kind
    CHECK(c.colour(U"\u00e9 1") == e + ".n");
    CHECK(c.colour(U"\"\\\U0001F600\"") == "se" + u + "s");
}

void lexer_matches_at_line_start()
{
    Colourer c(definition("language M\n"
                          "context main\n"
                          "    \"#\"  at line-start  heading  enter heading\n"
                          "context heading  heading  end-of-line\n"));

    CHECK(c.colour(U"# Title") == "hhhhhhh");
    CHECK(c.state == SyntaxLexer::START);
    CHECK(c.colour(U"a # b") == ".....");
}

void lexer_colours_markdown()
{
#ifdef NEATPAD_SYNTAX_DIR
    std::ifstream     file(std::string(NEATPAD_SYNTAX_DIR) + "/markdown.syntax", std::ios::binary);
    std::stringstream text;

    text << file.rdbuf();

    Colourer c(text.str());

    CHECK(c.colour(U"## Notes") == "hhhhhhhh");
    CHECK(c.colour(U"Some **bold** and *it* and `code` [link](url)") ==
          "....." "SSSSSSSS" "....." "iiii" "....." "oooooo" "." "llllll" ".....");
    CHECK(c.colour(U"* item") == "kk....");
    CHECK(c.colour(U"snake_case_name") == "...............");

    // a fenced block goes on over lines, and has no headings
    CHECK(c.colour(U"```") == "ooo");
    CHECK(c.colour(U"# not a heading") == "ooooooooooooooo");
    CHECK(c.colour(U"```") == "ooo");
    CHECK(c.state == SyntaxLexer::START);

    // Hugo's shortcodes and Liquid's tags, a shortcode over lines
    CHECK(c.colour(U"See {{< ref \"a.md\" >}} or {% link x %}") ==
          "...." "ppppkkkp" "ssssss" "pppp" "...." "pppkkkkpkppp");
    CHECK(c.colour(U"{{% note") == "ppppkkkk");
    CHECK(c.colour(U"%}} {{< figure src=\"a.png\" width=300 >}}") ==
          "ppp." "ppppkkkkkkp" "FFFP" "sssssss" "p" "FFFFFP" "nnn" "pppp");
    CHECK(c.colour(U"{{% x") == "ppppk");
    CHECK(c.colour(U"%}} *x*") == "ppp.iii");

    // YAML front matter, only at the file's start
    Colourer front(text.str());

    CHECK(front.colour(U"---") == "kkk");
    CHECK(front.state != SyntaxLexer::START);
    CHECK(front.colour(U"title: \"Hi\" # c") == "FFFFFP.sssscccc");
    CHECK(front.colour(U"# not a heading") == "ccccccccccccccc");
    CHECK(front.colour(U"draft: true") == "FFFFFP.CCCC");
    CHECK(front.colour(U"summary: Hello, world 2") == "FFFFFFFP.sssssP.sssssss");
    CHECK(front.colour(U"  - go_lang") == "..PPsssssss");
    CHECK(front.colour(U"---") == "kkk");
    CHECK(front.state == SyntaxLexer::START);
    CHECK(front.colour(U"# Heading") == "hhhhhhhhh");
    CHECK(front.colour(U"---") == "...");
    CHECK(front.state == SyntaxLexer::START);

    Colourer later(text.str());

    CHECK(later.colour(U"Text") == "....");
    CHECK(later.colour(U"---") == "...");
    CHECK(later.colour(U"# Heading") == "hhhhhhhhh");

    // a URL is a link, to a space or the ) or > round it, an _ in it no emphasis
    CHECK(later.colour(U"[x](https://a.com/p_2) https://a.com/f_b") ==
          "lll." "lllllllllllllllll" ".." "lllllllllllllllll");
    CHECK(later.colour(U"<https://a-1.com> *em*") == "." "lllllllllllllll" "..iiii");
#endif
}

void lexer_colours_dates_and_times()
{
    Colourer c(definition("language L\n"
                          "context main\n"
                          "    timestamp  debug\n"
                          "    number     number\n"));

    CHECK(c.colour(U"2026-11-20 12:34:56,789 x") == "DDDDDDDDDD.DDDDDDDDDDDD..");
    CHECK(c.colour(U"2026-11-20T12:34:56.5+01:00") == "DDDDDDDDDDDDDDDDDDDDDDDDDDD");
    CHECK(c.colour(U"20/11/2026 9:05Z") == "DDDDDDDDDD.DDDDD");

    // numbers, versions and a file's line and column aren't times
    CHECK(c.colour(U"42 1.2.3 10-20 x.c:123:4") == "nn.nnnnn.nn.nn.....nnn.n");
}

void lexer_colours_a_word_before_a_word()
{
    Colourer c(definition("language C\n"
                          "list keywords  return\n"
                          "context main\n"
                          "    word in keywords  keyword\n"
                          "    word before word  type\n"));

    CHECK(c.colour(U"BOOL fChecked;") == "tttt..........");
    CHECK(c.colour(U"static\tHWND hwnd") == "tttttt.tttt.....");
    CHECK(c.colour(U"TextView *view, Foo& foo") == "tttttttt........ttt.....");
    CHECK(c.colour(U"Foo **pp") == "ttt.....");

    // keywords first; sums, calls and a word at the end aren't types
    CHECK(c.colour(U"return x") == "kkkkkk..");
    CHECK(c.colour(U"a * b") == ".....");
    CHECK(c.colour(U"a*b") == "...");
    CHECK(c.colour(U"f(x) y") == "......");
    CHECK(c.colour(U"x") == ".");
}

void lexer_colours_a_word_before_text()
{
    Colourer c(definition("language C\n"
                          "list keywords  if\n"
                          "context main\n"
                          "    word in keywords  keyword\n"
                          "    word before \"(\"  function\n"));

    CHECK(c.colour(U"foo(x)") == "FFF...");
    CHECK(c.colour(U"a.b (x)") == "..F....");
    CHECK(c.colour(U"if (x)") == "kk....");
    CHECK(c.colour(U"(T)x") == "....");
}

void lexer_colours_characters_and_capitalised_words()
{
    Colourer c(definition("language R\n"
                          "context main\n"
                          "    character         string\n"
                          "    capitalised word  type\n"));
    std::string e(units(U"\U0001F600"), 's');

    CHECK(c.colour(U"'x' '\\n' '\\'' '\\u{1F600}'") == "sss.ssss.ssss.sssssssssss");
    CHECK(c.colour(U"'\U0001F600'") == "s" + e + "s");

    // a lifetime, and an empty or unclosed quote, aren't characters
    CHECK(c.colour(U"'a, '' x 'c") == "...........");

    CHECK(c.colour(U"Foo HashMap T MAX_SIZE fooBar") == "ttt.ttttttt.t................");
}

void lexer_colours_punctuation()
{
    Colourer c(definition("language C\n"
                          "context main\n"
                          "    \"//\"         comment      enter line-comment\n"
                          "    number       number\n"
                          "    punctuation  punctuation\n"
                          "context line-comment  comment  end-of-line\n"));

    CHECK(c.colour(U"f(a_b, .5);") == ".P...P.nnPP");
    CHECK(c.colour(U"x = y // z;") == "..P..." "ccccc");
}

void lexer_reads_the_definitions_neatpad_has()
{
#ifdef NEATPAD_SYNTAX_DIR
    std::ifstream     file(std::string(NEATPAD_SYNTAX_DIR) + "/c.syntax", std::ios::binary);
    std::stringstream text;

    text << file.rdbuf();

    Colourer c(text.str());

    CHECK(c.colour(U"#include <x.h> // c") == "ppppppppp" "sssss" "p" "cccc");
    CHECK(c.colour(U"#  include \"a//b.h\"") == "ppppppppppp" "ssssssss");
    CHECK(c.colour(U"#define URL \"http://x\" // c") == "pppppppppppp" "ssssssssss" "p" "cccc");
    CHECK(c.colour(U"#if A < B /* c */") == "ppppppppppccccccc");
    CHECK(c.colour(U"#define includes_x <y>") == "pppppppppppppppppppppp");
    CHECK(c.colour(U"if (p == NULL) return 0;") == "kk.P..PP.CCCCP.kkkkkk.nP");
    CHECK(c.colour(U"BOOL fChecked = (DWORD)x;") == "tttt" "." "........" "." "P" "." "P" "ttttt" "P" "." "P");
    CHECK(c.colour(U"LRESULT CALLBACK WndProc(") == "ttttttt" "." "tttttttt" "." "FFFFFFF" "P");
    CHECK(c.colour(U"x = max (a, b);") == "..P." "FFF" "." "P.P..PP");
    CHECK(c.state == SyntaxLexer::START);
#endif
}

// A built-in definition's text, or "" where the tests don't know the folder
std::string built_in(const char *name)
{
#ifdef NEATPAD_SYNTAX_DIR
    std::ifstream     file(std::string(NEATPAD_SYNTAX_DIR) + "/" + name, std::ios::binary);
    std::stringstream text;

    text << file.rdbuf();
    return text.str();
#else
    (void)name;
    return "";
#endif
}

void lexer_colours_the_other_languages()
{
#ifdef NEATPAD_SYNTAX_DIR
    Colourer java(built_in("java.syntax"));
    Colourer javascript(built_in("javascript.syntax"));
    Colourer html(built_in("html.syntax"));
    Colourer css(built_in("css.syntax"));
    Colourer scss(built_in("scss.syntax"));
    Colourer ini(built_in("ini.syntax"));
    Colourer toml(built_in("toml.syntax"));
    Colourer yaml(built_in("yaml.syntax"));
    Colourer json(built_in("json.syntax"));
    Colourer typescript(built_in("typescript.syntax"));
    Colourer wat(built_in("wat.syntax"));
    Colourer rust(built_in("rust.syntax"));
    Colourer python(built_in("python.syntax"));
    Colourer shell(built_in("shell.syntax"));
    Colourer strata(built_in("strata.syntax"));

    CHECK(java.colour(U"@Override") == "ppppppppp");
    CHECK(java.colour(U"Widget w = new Widget(); // c") == "tttttt...P.kkk.ttttttPPP.cccc");
    CHECK(javascript.colour(U"#!/usr/bin/env node") == "ppppppppppppppppppp");
    CHECK(javascript.colour(U"#!x") == "PP.");
    CHECK(javascript.colour(U"class A extends B { f(x) { return `${x}`; } }") ==
          "kkkkk.t.kkkkkkk.t.P.FP.P.P.kkkkkk.see.esP.P.P");
    CHECK(html.colour(U"<a href=\"x\" disabled>Tom &amp; co</a>") == "Pk.ttttPsss.kkkkkkkkP....eeeee...PPkP");

    // CDATA goes on over lines, and has no tags in it
    CHECK(html.colour(U"<![CDATA[ a < b") == "ppppppppp......");
    CHECK(html.colour(U"]]>") == "ppp");
    CHECK(html.state == SyntaxLexer::START);
    CHECK(css.colour(U"a { color: #fff; }") == "k.P.tttttP.CCCCP.P");
    CHECK(css.colour(U".my-nav { font-size: 1.5em; }") == "Pkkkkkk.P.tttttttttP.nnnnnP.P");
    CHECK(ini.colour(U"Name=Neat # x") == "ttttP........");

    // SCSS: $variables, // comments, nesting, &, #{}, and url() whose // isn't a comment
    CHECK(scss.colour(U"$base-color: #123 !default; // c") == "CCCCCCCCCCCP.CCCC.kkkkkkkkP.cccc");
    CHECK(scss.colour(U".nav-bar {") == "Pkkkkkkk.P");
    CHECK(scss.colour(U"  background: url(http://x/a.png);") == "..ttttttttttP.FFFFssssssssssssssFP");
    CHECK(scss.colour(U"  &:hover { color: darken($c, 10%); }") == "..kP......P.tttttP.FFFFFFPCCP.nnPPP.P");
    CHECK(scss.colour(U"  width: calc(100% - #{$side}); // c") == "..tttttP.FFFFPnnnP.P.PPCCCCCPPP.cccc");
    CHECK(scss.colour(U"}") == "P");
    CHECK(scss.state == SyntaxLexer::START);
    CHECK(toml.colour(U"date = 2026-12-16 # d") == "tttttP.nnnnnnnnnn.ccc");
    CHECK(yaml.colour(U"- run-tests: true # c") == "PPtttPtttttP.CCCCcccc");

    // a URL is a link, and a value that starts with a letter is text, numbers in it too
    CHECK(yaml.colour(U"url: https://a-1.com # c") == "tttP." "lllllllllllllll" "cccc");
    CHECK(yaml.colour(U"name: abc-123") == "ttttP........");
    CHECK(yaml.colour(U"list: [abc-1, 2]") == "ttttP.P.....P.nP");
    CHECK(yaml.colour(U"- https://x.com/a-1") == "PP" "lllllllllllllllll");
    CHECK(ini.colour(U"url=https://a-1.com") == "tttP" "lllllllllllllll");
    CHECK(ini.colour(U"Exec=neatpad-2 %U") == "ttttP............");
    CHECK(shell.colour(U"URL=https://a-1.com; exit 1") == "...P" "lllllllllllllll" "P.kkkk.n");
    CHECK(typescript.colour(U"type Id = string | number;") == "kkkk.tt.P.tttttt.P.ttttttP");
    CHECK(typescript.colour(U"const f = (p: Props): T => 1;") == "kkkkk...P.P.P.tttttPP.t.PP.nP");
    CHECK(python.colour(U"class Widget(Base):") == "kkkkk.ttttttPttttPP");
    CHECK(python.colour(U"def run(self, s=r\"\\d\"): raise ValueError(MAX_SIZE)") ==
          "kkk.FFFPkkkkP..PsssssPP.kkkkk.ttttttttttP........P");
    CHECK(python.colour(U"    \"\"\"Doc") == "....ssssss");
    CHECK(python.colour(U"    \"quoted\" \"\"\"") == "ssssssssssssssss");
    CHECK(python.state == SyntaxLexer::START);
    CHECK(shell.colour(U"#!/bin/sh") == "ppppppppp");
    CHECK(shell.colour(U"dir=\"${HOME}/x $USER\" n=$1 # c") == "...PsCCCCCCCsssCCCCCs..PCC.ccc");
    CHECK(shell.colour(U"build() { echo 'no $x'; }") == "FFFFFPP.P.FFFF.sssssssP.P");
    CHECK(strata.colour(U"[warn(file_size() > 0, \"big\"), count(n)]") == "PppppPFFFFFFFFFPP.P.nP.sssssPP.pppppP.PP");
    CHECK(strata.colour(U"typedef struct _HDR") == "kkkkkkk.kkkkkk.tttt");
    CHECK(strata.colour(U"    dword size; HDR hdr;") == "....ttttt.....P.ttt....P");
    CHECK(wat.colour(U"(func $add (param $a i32) (; c ;)") == "Pkkkk.FFFF.Pkkkkk.FF.tttP.ccccccc");

    // a lifetime isn't a character, and a quote in one doesn't start a string; comments nest
    CHECK(rust.colour(U"struct P<'a> { s: &'a str }") == "kkkkkk.tPP.P.P..P.PP..ttt.P");
    CHECK(rust.colour(U"let q = '\"'; println!(\"x\");") == "kkk...P.sssP.pppppppPPsssPP");
    CHECK(rust.colour(U"fn f<'a>(p: &'a Point<T>) -> MAX") == "kk..PP.PP.P.PP..tttttPtPP.PP.ttt");
    CHECK(rust.colour(U"/* a /* b */") == "cccccccccccc");
    CHECK(rust.colour(U"c */ x") == "cccc..");
    CHECK(rust.state == SyntaxLexer::START);

    // a JSON object's keys and values, over lines
    CHECK(json.colour(U"{") == "P");
    CHECK(json.colour(U"  \"name\": \"neat\", \"n\":1,") == "..ttttttssssssssP.tttPnP");
    CHECK(json.colour(U"  \"list\": [\"a\", {\"k\": true}]") == "..ttttttP.PsssP.PtttP.CCCCPP");
    CHECK(json.colour(U"}") == "P");
    CHECK(json.state == SyntaxLexer::START);

    // a template string, and a TOML array, go on over lines
    CHECK(javascript.colour(U"`a") == "ss");
    CHECK(javascript.colour(U"b`;") == "ssP");
    CHECK(toml.colour(U"a = [1,") == "ttP.PnP");
    CHECK(toml.colour(U"  2]") == "..nP");
    CHECK(toml.state == SyntaxLexer::START);
#endif
}

void lexer_colours_the_build_and_data_languages()
{
#ifdef NEATPAD_SYNTAX_DIR
    Colourer csharp(built_in("csharp.syntax"));
    Colourer diff(built_in("diff.syntax"));
    Colourer cmake(built_in("cmake.syntax"));
    Colourer make(built_in("makefile.syntax"));
    Colourer git(built_in("gitignore.syntax"));
    Colourer asm_(built_in("asm.syntax"));
    Colourer sql(built_in("sql.syntax"));
    Colourer docker(built_in("dockerfile.syntax"));
    Colourer go(built_in("go.syntax"));
    Colourer lua(built_in("lua.syntax"));
    Colourer puml(built_in("plantuml.syntax"));
    Colourer mermaid(built_in("mermaid.syntax"));

    CHECK(csharp.colour(U"var s = @\"C:\\p \"\"q\"\"\" + $\"{x}\";") == "ttt...P.ssssssseesees.P.ssssssP");
    CHECK(csharp.colour(U"Widget w = new Widget();") == "tttttt...P.kkk.ttttttPPP");
    CHECK(diff.colour(U"-old") == "EEEE");
    CHECK(diff.colour(U"+new") == "ssss");
    CHECK(diff.colour(U"@@ -1 +1 @@") == "IIIIIIIIIII");
    CHECK(cmake.colour(U"add_executable(app ${SRC} PRIVATE)") == "FFFFFFFFFFFFFFP....CCCCCC.CCCCCCCP");
    CHECK(make.colour(U"CC := gcc") == "tt.PP....");
    CHECK(make.colour(U"%.o: %.c") == "PPFP.PP.");
    CHECK(git.colour(U"!keep.txt") == "k....P...");
    CHECK(asm_.colour(U"_start: mov rax, 60 ; exit") == "FFFFFFP.kkk.tttP.nn.cccccc");
    CHECK(sql.colour(U"SELECT COUNT(*) FROM t WHERE s = 'it''s';") == "kkkkkk.FFFFFPPP.kkkk...kkkkk...P.ssseessP");
    CHECK(docker.colour(U"FROM fedora AS build") == "kkkk........kk......");
    CHECK(docker.colour(U"# syntax=docker/dockerfile:1") == "pppppppppppppppppppppppppppp");
    CHECK(go.colour(U"func (s *Server) Run() error {") == "kkkk.P..P......P.FFFPP.ttttt.P");
    CHECK(lua.colour(U"local M = require \"mod\" -- c") == "kkkkk...P.FFFFFFF.sssss.cccc");
    CHECK(puml.colour(U"  ' a comment") == "..ccccccccccc");
    CHECK(puml.colour(U"A -> B : it's done") == "F.ee.F.P..........");
    CHECK(puml.colour(U"participant Alice as A") == "kkkkkkkkkkk.FFFFF.kk.F");
    CHECK(puml.colour(U"Foo \"1\" *-- \"many\" Bar") == "FFF.sss.eee.ssssss.FFF");
    CHECK(puml.colour(U"note left of A: it's") == "kkkk.kkkk.kk.FP.....");
    CHECK(puml.colour(U"actor \"Bob\" as B <<Human>> #Red") == "kkkkk.sssss.kk.F.ttttttttt.CCCC");
    CHECK(puml.colour(U"!include <C4/C4_Context>") == "pppppppppppppppppppppppp");
    CHECK(mermaid.colour(U"flowchart LR") == "hhhhhhhhh.kk");
    CHECK(mermaid.colour(U"    A[\"Go\"] -->|Yes| B %% c") == "....FPssssP.eeeP...P.F.cccc");
    CHECK(mermaid.colour(U"Alice->>+John: Hi") == "FFFFFeeeeFFFFP...");
    CHECK(mermaid.colour(U"Note over Alice,John: x") == "kkkk.kkkk.FFFFFPFFFFP..");
    CHECK(mermaid.colour(U"%%{init: {\"theme\": \"dark\"}}%%") == "ppppppppppppppppppppppppppppp");
#endif
}

const test_case tests[] =
{
    { "syntax_reads_a_definition", syntax_reads_a_definition },
    { "syntax_reads_quotes_comments_and_line_endings", syntax_reads_quotes_comments_and_line_endings },
    { "syntax_reports_mistakes_by_line", syntax_reports_mistakes_by_line },
    { "syntax_reads_the_definitions_neatpad_has", syntax_reads_the_definitions_neatpad_has },
    { "lexer_colours_words_numbers_and_strings", lexer_colours_words_numbers_and_strings },
    { "lexer_carries_a_block_comment_to_the_next_line", lexer_carries_a_block_comment_to_the_next_line },
    { "lexer_leaves_end_of_line_contexts_at_the_end", lexer_leaves_end_of_line_contexts_at_the_end },
    { "lexer_colours_whole_characters", lexer_colours_whole_characters },
    { "lexer_matches_at_line_start", lexer_matches_at_line_start },
    { "lexer_colours_markdown", lexer_colours_markdown },
    { "lexer_colours_dates_and_times", lexer_colours_dates_and_times },
    { "lexer_colours_a_word_before_a_word", lexer_colours_a_word_before_a_word },
    { "lexer_colours_a_word_before_text", lexer_colours_a_word_before_text },
    { "lexer_colours_characters_and_capitalised_words", lexer_colours_characters_and_capitalised_words },
    { "lexer_colours_punctuation", lexer_colours_punctuation },
    { "lexer_reads_the_definitions_neatpad_has", lexer_reads_the_definitions_neatpad_has },
    { "lexer_colours_the_other_languages", lexer_colours_the_other_languages },
    { "lexer_colours_the_build_and_data_languages", lexer_colours_the_build_and_data_languages },
};
}

const test_group syntax_tests = { "syntax", tests, sizeof(tests) / sizeof(tests[0]) };
