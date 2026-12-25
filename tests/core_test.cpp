// Tests of everything that needs no window. Usage: core_test <an empty folder> [Markdown files to take apart...]
#include <windows.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <thread>

#include "code.h"
#include "document.h"
#include "features.h"
#include "format.h"
#include "highlight.h"
#include "keys.h"
#include "markdown.h"
#include "search.h"
#include "settings.h"
#include "theme.h"

static int failed = 0, passed = 0;
#define CHECK(x) ((x) ? void(++passed) : (void)(++failed, std::printf("FAILED line %d: %s\n", __LINE__, #x)))

static std::string bytesOf(const std::wstring& path) {
    std::ifstream f(path.c_str(), std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
static void put(const std::wstring& path, const std::string& bytes) { std::ofstream(path.c_str(), std::ios::binary) << bytes; }
static std::string styles(const char* line, int& state) {
    std::string st(strlen(line), 0);
    state = highlightLine(line, state, st.data());
    for (char& c : st) c = "th-cbil"[int(c)];
    return st;
}

static void documents(const std::wstring& dir) {
    // Every encoding comes back byte for byte.
    const std::string utf8 = "# Ba\xC5\x9Fl\xC4\xB1k\r\nmixed\nends \xF0\x9F\x98\x80\r\n";
    for (const Encoding e : {Encoding::Utf8, Encoding::Utf8Bom, Encoding::Utf16Le, Encoding::Utf16Be}) {
        std::string bytes, text;
        Encoding found;
        CHECK(encode(utf8, e, bytes));
        CHECK(decode(bytes, text, found) && text == utf8 && found == e);
    }
    std::string text, bytes;
    Encoding found;
    CHECK(decode("caf\xE9 plain", text, found) && found == Encoding::Ansi && encode(text, found, bytes) && bytes == "caf\xE9 plain");
    CHECK(!decode(std::string("\xFF\x00\x80\x00\x01", 5), text, found));
    CHECK(!decode(std::string("\xFF\xFE\x00\xD8", 4), text, found));  // half a character
    CHECK(decode("", text, found) && text.empty() && found == Encoding::Utf8);

    const std::wstring path = dir + L"\\d\x131\x15F.md";
    DiskFile file;
    CHECK(file.read(path, text) == DiskFile::Result::Missing && !file.named());
    put(path, "one\r\n");
    CHECK(file.read(path, text) == DiskFile::Result::Ok && text == "one\r\n");
    CHECK(file.state(false) == DiskFile::State::Same && file.state(true) == DiskFile::State::Same);
    put(path, "two\r\n");
    CHECK(file.state(true) == DiskFile::State::Changed);
    Sleep(20);
    put(path, "one\r\n");  // the same again: only touched
    CHECK(file.state(false) == DiskFile::State::Same);
    put(path, "longer\r\n");
    CHECK(file.state(false) == DiskFile::State::Changed);
    CHECK(file.write(path, "mine\n") && bytesOf(path) == "mine\n" && file.state(false) == DiskFile::State::Same && file.state(true) == DiskFile::State::Same);
    put(path, "other\n");
    CHECK(file.state(false) == DiskFile::State::Changed && file.state(false) == DiskFile::State::Changed && file.state(true) == DiskFile::State::Changed);
    CHECK(file.write(path, "other\n") && file.state(false) == DiskFile::State::Same);
    put(path, "more\n");
    CHECK(file.state(false) == DiskFile::State::Changed && file.read(path, text) == DiskFile::Result::Ok && file.state(false) == DiskFile::State::Same);
    DeleteFileW(path.c_str());
    CHECK(file.state(false) == DiskFile::State::Missing && file.state(true) == DiskFile::State::Missing);
    CHECK(file.write(path, "again") && bytesOf(path) == "again");

    // A second name of the file keeps belonging to it.
    const std::wstring other = dir + L"\\second.md";
    DeleteFileW(other.c_str());
    CHECK(CreateHardLinkW(other.c_str(), path.c_str(), nullptr));
    CHECK(file.write(path, "both") && bytesOf(other) == "both");
    DeleteFileW(other.c_str());

    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_READONLY);
    CHECK(!file.write(path, "no") && bytesOf(path) == "both");
    SetFileAttributesW(path.c_str(), FILE_ATTRIBUTE_NORMAL);

    put(path, "caf\xE9");
    CHECK(file.read(path, text) == DiskFile::Result::Ok && file.encoding() == Encoding::Ansi);
    CHECK(file.write(path, text + " \xF0\x9F\x98\x80") && file.encoding() == Encoding::Utf8 && bytesOf(path) == "caf\xC3\xA9 \xF0\x9F\x98\x80");

    // Open in another program that lets nobody replace it: written over in place.
    HANDLE held = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(file.write(path, "over") && bytesOf(path) == "over" && file.write(path, "longer than before") && bytesOf(path) == "longer than before");
    CloseHandle(held);
    // And in one that lets nobody write either.
    held = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(!file.write(path, "no") && bytesOf(path) == "longer than before");
    CloseHandle(held);
    CHECK(!file.write(dir + L"\\no such folder\\a.md", "x"));

    WIN32_FIND_DATAW d;
    const HANDLE h = FindFirstFileW((dir + L"\\*.~*").c_str(), &d);  // nothing is left lying about
    CHECK(h == INVALID_HANDLE_VALUE);
}

// Its headings are the same when they are read alone.
static Doc parsed(std::string_view source) {
    Doc d = parseMarkdown(source);
    const auto all = headingsOf(d), alone = readHeadings(source);
    CHECK(std::equal(all.begin(), all.end(), alone.begin(), alone.end(), [](const Heading& a, const Heading& b) { return a.text == b.text && a.level == b.level && a.line == b.line; }));
    return d;
}

static void markdown() {
    Doc d = parsed("# One *two*\n\ntext **bold** `code` [link](a.md) &amp; more\nsame line\\\nnew line\n\n---\n\n- a\n- [x] b\n  - deep\n\n7. x\n");
    CHECK(d.blocks.size() == 7);
    CHECK(d.blocks[0].heading == 1 && d.blocks[0].pieces[0].text == L"One two" && d.blocks[0].line == 0);
    CHECK(d.blocks[1].pieces[0].text == L"text bold code link & more same line\nnew line" && d.blocks[1].line == 2);
    CHECK(d.blocks[1].pieces[0].spans.size() == 3 && d.blocks[1].pieces[0].spans[1].style == Mono && d.links[0] == L"a.md");
    CHECK(d.blocks[2].kind == Kind::Rule && d.blocks[2].line == 6);
    CHECK(d.blocks[3].marker == Marker::Bullet && d.blocks[3].line == 8);
    CHECK(d.blocks[4].marker == Marker::Done && d.blocks[4].pieces[0].text == L"b" && d.blocks[4].line == 9);
    CHECK(d.blocks[5].marker == Marker::Bullet && d.blocks[5].indent > d.blocks[4].indent && d.blocks[5].line == 10);
    CHECK(d.blocks[6].marker == Marker::Number && d.blocks[6].number == 7 && d.blocks[6].line == 12);
    CHECK(d.anchors[0].name == L"one-two" && d.lines == 14);

    d = parsed("p\r\n\r\n```cpp\r\n\r\n  int a;\r\n```\r\n\r\n    indented\r\n");
    CHECK(d.blocks.size() == 3 && d.blocks[1].kind == Kind::Code && d.blocks[1].pieces[0].text == L"\n  int a;");
    CHECK(d.blocks[1].line == 2 && d.blocks[2].line == 7 && d.blocks[2].pieces[0].text == L"indented");

    std::string code = "```\n";
    for (int i = 0; i < 250; ++i) code += std::to_string(i) + "\n";
    d = parsed(code + "```\nafter");
    CHECK(d.blocks.size() == 4 && d.blocks[0].first && !d.blocks[0].last && !d.blocks[1].first && d.blocks[2].last);
    CHECK(d.blocks[1].line == 101 && d.blocks[1].pieces[0].text.starts_with(L"100\n") && d.blocks[2].pieces[0].text.ends_with(L"\n249") && d.blocks[3].line == 252);

    d = parsed("x\n\n| a | b |\n|:-:|--:|\n| 1 | **2** |\n| 3 |\n");
    CHECK(d.blocks.size() == 4 && d.tables.size() == 1 && d.tables[0].rows == 3 && d.tables[0].firstRow == 1);
    CHECK(d.tables[0].columns[0] == Table::Center && d.tables[0].columns[1] == Table::Right);
    CHECK(d.blocks[1].title && !d.blocks[2].title && d.blocks[2].pieces.size() == 2 && d.blocks[2].pieces[1].text == L"2" && d.blocks[2].line == 4);
    CHECK(d.blocks[1].first && !d.blocks[1].last && d.blocks[3].last && d.blocks[3].pieces.size() == 1);

    d = parsed("---\ntitle: x\n---\n# H\n");
    CHECK(d.blocks.size() == 2 && d.blocks[0].kind == Kind::Code && d.blocks[0].pieces[0].text == L"title: x" && d.blocks[1].heading == 1 && d.blocks[1].line == 3);

    // A rule at the top is no beginning of settings.
    for (const char* s : {"---\n\n# H\n\n---\n", "---\nFoo\n---\n", "---\n---\n", "---\n# H\n\nto do: x\nmore\n\n---\n"}) CHECK(parsed(s).blocks[0].kind == Kind::Rule);
    CHECK(parsed("---\n# note\ntitle: x\n---\n").blocks[0].kind == Kind::Code);
    d = parsed("1. - a\n2. b\n");
    CHECK(d.blocks.size() == 3 && d.blocks[0].number == 1 && d.blocks[1].marker == Marker::Bullet && d.blocks[2].number == 2 && d.blocks[1].line == 0 && d.blocks[2].line == 1);
    CHECK(d.blocks[0].indent == d.blocks[2].indent && d.blocks[0].indent < d.blocks[1].indent);
    d = parsed("- > a\n- b\n");
    CHECK(std::abs(d.blocks[0].sign - d.blocks[1].sign) < 0.01f && d.blocks[0].indent > d.blocks[0].sign + 1 && d.blocks[1].indent == d.blocks[1].sign);

    d = parsed("> [!WARNING]\n> careful\n\n> plain\n> > deep\n");
    CHECK(d.blocks.size() == 4 && d.blocks[0].title && d.blocks[0].tone == Tone::Warning && d.blocks[1].pieces[0].text == L"careful");
    CHECK(d.blocks[0].bars[0].id == d.blocks[1].bars[0].id && d.blocks[2].bars[0].id != d.blocks[1].bars[0].id && d.blocks[3].bars.size() == 2);

    d = parsed("a ![the *alt*](p%20q.png) b\n\n<img src=\"i.png\" width=96 alt='x'>\n\n<h1 align=\"center\">Big</h1>\n<p>one<br>two</p>\n\n<!-- hidden -->\n\nuse <name> and a<br>b <b>c</b>\n");
    CHECK(d.blocks.size() == 5);
    CHECK(d.blocks[0].pieces[0].pictures.size() == 1 && d.blocks[0].pieces[0].pictures[0].alt == L"the alt" && d.blocks[0].pieces[0].pictures[0].at == 2);
    CHECK(d.blocks[1].pieces[0].pictures.size() == 1 && d.blocks[1].pieces[0].pictures[0].width == 96 && d.blocks[1].pieces[0].pictures[0].source == L"i.png");
    CHECK(d.blocks[2].heading == 1 && d.blocks[2].pieces[0].text == L"Big" && d.blocks[3].heading == 0 && d.blocks[3].pieces[0].text == L"one\ntwo");
    CHECK(d.blocks[4].pieces[0].text == L"use <name> and a\nb c" && d.blocks[4].pieces[0].spans.back().style == Bold);

    // Tags and comments that take more than one line.
    d = parsed("a <img src=\"i.png\"\n  width=\"50\"> b <b\nclass=\"x\">c</b> <!-- not\nthis --> d\n\n[<img\nsrc=\"j.png\">](x.md)\n");
    CHECK(d.blocks[0].pieces[0].text == L"a \xFFFC b c  d" && d.blocks[0].pieces[0].pictures[0].width == 50 && d.blocks[0].pieces[0].spans.size() == 1);
    CHECK(d.blocks[1].pieces[0].pictures[0].source == L"j.png" && d.blocks[1].pieces[0].spans[0].link == 0);

    // Each heading of an HTML block has its own line, and so has what comes after the block.
    const std::string top = "<div align=\"center\">\n<!-- one\ntwo -->\n<h1>\n  Name\n</h1>\n<h2>What</h2>\n<p>words\nmore</p>\n<h3>Left</h3> <h3\nid=\"x\">Right</h3>\n</div>\n\n## Next\n";
    auto quoted = [](const std::string& s) { std::string q; for (size_t i = 0; i < s.size(); ++i) { if (!i || s[i - 1] == '\n') q += "> "; q += s[i]; } return q; };
    auto crlf = [](const std::string& s) { std::string q; for (const char c : s) { if (c == '\n') q += '\r'; q += c; } return q; };
    for (const std::string& s : {top, crlf(top), quoted(top), "before\n\n" + top}) {
        std::vector<int> lines;
        for (const Heading& h : headingsOf(parsed(s))) lines.push_back(h.line - (s.starts_with("before") ? 2 : 0));
        CHECK((lines == std::vector{3, 6, 9, 9, 13}));
    }
    d = parsed("x[^1]\n\n[^1]: note\n");
    CHECK(d.blocks.size() == 3 && d.blocks[0].pieces[0].text == L"x[1]" && d.blocks[2].marker == Marker::Number && d.links[0] == L"#" + d.anchors[0].name);

    d = parsed("# A\n# A\n# A\n");
    CHECK(d.anchors[0].name == L"a" && d.anchors[1].name == L"a-1" && d.anchors[2].name == L"a-2");

    d = parsed("# A\n# A-1\n# A\n# A-1\n");
    CHECK(d.anchors[1].name == L"a-1" && d.anchors[2].name == L"a-2" && d.anchors[3].name == L"a-1-1");
    // A heading written in HTML has a name too, and so has a place with one of its own, the block after it when nothing stands there.
    auto leadsTo = [&](const std::string& text, const wchar_t* name) {
        const Doc doc = parseMarkdown(text);
        for (const Anchor& a : doc.anchors) if (a.name == name) return a.block < int(doc.blocks.size()) ? doc.blocks[size_t(a.block)].pieces[0].text : L"(the end)";
        return std::wstring(L"(none)");
    };
    CHECK(leadsTo("text\n\n<div>\n<h1>\n My Name\n</h1>\n<p>x</p>\n</div>\n", L"my-name") == L"My Name");
    CHECK(leadsTo("# A\n\n<h2>A</h2>\n\n# A\n", L"a-1") == L"A" && parseMarkdown("# A\n\n<h2>A</h2>\n\n# A\n").anchors[2].name == L"a-2");
    CHECK(leadsTo("one\n\n<a name=\"top\"></a>\n\ntwo\n", L"top") != L"(none)" && leadsTo("<div id=top></div>\n\ntwo\n", L"top") == L"two");
    CHECK(leadsTo("one\n\n<h2 id='x&amp;y'>Two</h2>\n", L"x&y") == L"Two" && leadsTo("some <a id=\"here\"></a>words\n", L"here") == L"some words");
    CHECK(leadsTo("| a |\n|---|\n| <a id=\"c\"></a>cell |\n", L"c") == L"cell" && leadsTo("<unknown id=\"x\">\n", L"x") == L"(none)" && leadsTo("<div id=\"end\">", L"end") != L"(none)");

    // A place that only has a name is no link, and what comes after it is one again.
    d = parsed("<a name=\"x\">Words</a> <a href=\"y\">more</a>\n");
    CHECK(d.blocks[0].pieces[0].spans.size() == 1 && d.blocks[0].pieces[0].spans[0].start == 6 && d.links[size_t(d.blocks[0].pieces[0].spans[0].link)] == L"y");

    d = parsed("&uuml;&Ccedil;&alpha;&NotEqualTilde;&#x1F600;&#65; &nosuch; &; &#; &#xZ;\n\n<p>&eacute;&#66;&#;&nosuch;</p>\n");
    CHECK(d.blocks[0].pieces[0].text == L"\xFC\xC7\x3B1\x2242\x338\xD83D\xDE00" L"A &nosuch; &; &#; &#xZ;" && d.blocks[1].pieces[0].text == L"\xE9" L"B&#;&nosuch;");

    // Every kind of line end counts as one.
    for (const char* end : {"\n", "\r\n", "\r"}) {
        std::string s = "---|t: x|y: z|---|# A|text||```|1|2|```|";
        for (size_t i; (i = s.find('|')) != s.npos;) s.replace(i, 1, end);
        d = parsed(s);
        CHECK(d.lines == 12 && d.blocks.size() == 4 && d.blocks[0].pieces[0].text == L"t: x\ny: z" && d.blocks[1].line == 4 && d.blocks[2].line == 5 && d.blocks[3].line == 7);
        CHECK(d.blocks[3].pieces[0].text == L"1\n2");
    }

    // Text without end goes on in more blocks, and nothing of it is lost or added.
    std::string words;
    for (int i = 0; i < 12000; ++i) words += "word" + std::to_string(i) + (i % 50 ? " " : "\n");
    for (const bool isCode : {false, true}) {
        const std::string one = isCode ? std::string(50'001, 'x') + "\xF0\x9F\x98\x80" : words + "**bold** ![p](q.png)";
        d = parsed((isCode ? "```\n" : "") + one + (isCode ? "\nnext\n```\n" : "\n\nnext\n"));
        std::wstring all;
        bool goesOn = true;
        for (size_t i = 0; i < d.blocks.size(); ++i) {
            const Piece& p = d.blocks[i].pieces[0];
            CHECK(p.text.size() <= 20'000);
            if (i && d.blocks[i].goesOn) goesOn = goesOn && d.blocks[i].gap == 0;
            else if (i) all += L'\n';
            all += p.text;
            for (const Picture& q : p.pictures) CHECK(p.text[q.at] == 0xFFFC);
        }
        CHECK(goesOn && d.blocks.size() > 2);
        std::wstring expected = widen(isCode ? one : words + "bold ") + (isCode ? L"" : L"\xFFFC");
        std::replace(expected.begin(), expected.end(), L'\n', L' ');
        expected += L"\nnext";
        CHECK(all == expected);
        if (!isCode) CHECK(d.blocks[1].line > 40 && d.blocks[d.blocks.size() - 2].pieces[0].pictures.size() == 1);
    }

    // Tables: columns without end are left out, and what a short row does not have takes no room.
    std::string wide = "|", line = "|", row = "|";
    for (int i = 0; i < 300; ++i) wide += "h|", line += "-|", row += " [l](u) ![p](q) |";
    d = parsed(wide + "\n" + line + "\n" + row + "\nx\n\nafter **b**\n");
    CHECK(d.tables[0].columns.size() == 128 && d.blocks[1].pieces.size() == 128 && d.links.size() == 128 && d.blocks[2].pieces.size() == 1);
    CHECK(d.blocks[3].pieces[0].text == L"after b" && d.blocks[3].pieces[0].spans.size() == 1);

    // Odd ends must only not crash.
    for (const char* s : {"", "\n\n", "-", "- ", "```", "~~~\n", "---\n", "|", "| a |\n|-", "> ", "![", "[](", "<", "<!--", "<img", "<b", "&#0;", "&#xFFFFFFFF;", "# ", "- - -\n- ", "1. ```\n   x"})
        parsed(s), ++passed;
    CHECK(parsed("").blocks.empty() && parsed("- ").blocks.size() == 1);
}

static void rest(const std::wstring& dir) {
    CHECK(findAll(std::wstring_view(L"\x130stanbul ISTANBUL \x131stanbul"), L"istanbul").size() == 3);
    const auto m = findAll(std::string_view("\xC5\x9F\xF0\x9F\x98\x80 \xC4\xB0ki iki"), L"\x130K\x130");
    CHECK(m.size() == 2 && m[0].start == 7 && m[0].size == 4 && m[1].start == 12 && m[1].size == 3);
    CHECK(findAll(std::string_view("abc"), L"").empty() && findAll(std::string_view(""), L"a").empty());

    int s = 0;
    CHECK(styles("# head", s) == "hhhhhh" && s == 0);
    CHECK(styles("a **b** _c_ `d` x_y_z", s) == "ttbbbbbtiiitccctttttt");
    CHECK(styles("- [ ] t [l](u)", s) == "-t---ttt" "llllll");
    CHECK(styles("```cpp", s) == "------" && s);
    CHECK(styles("# no", s) == "cccc" && s);
    CHECK(styles("```", s) == "---" && s == 0);
    CHECK(styles("> 12. x", s) == "-t---tt");
    CHECK(styles("snake_case_name * 2", s) == "ttttttttttttttttttt");
    CHECK(styles("", s) == "" && styles("\\", s) == "t" && styles("**", s) == "tt" && styles("```", s) == "---" && styles("", s) == "" && s);

    const std::wstring at = L"C:\\docs\\in";
    CHECK(linkedFile(at, L"a%20b.md#part") == L"C:\\docs\\in\\a b.md" && linkedFile(at, L"../x/%C5%9F.png?raw=1") == L"C:\\docs\\x\\\x15F.png");
    CHECK(linkedFile(at, L"/top.md") == L"C:\\docs\\in\\top.md" && linkedFile(at, L"file:///D:/z.md") == L"D:\\z.md" && linkedFile(at, L"D:\\z.md") == L"D:\\z.md");
    for (const wchar_t* no : {L"https://x.y/a.md", L"//server/share/a.png", L"\\\\server\\a.png", L"file://server/a.png", L"%5C%5Cserver%5Ca.png", L"C:a.md", L"javascript:x", L"", L"#a", L"a.md:stream", L"nul", L"COM1.png", L"x/aux"})
        CHECK(linkedFile(at, no).empty());
    CHECK(linkedFile(L"", L"a.md").empty());
    CHECK(withoutPercents(L"ba%C5%9Fl%C4%B1k%2") == L"ba\x15Fl\x131k%2");

    const std::wstring ini = dir + L"\\sub\\settings.ini";
    SettingsFile f(ini);
    Settings a = f.load();
    CHECK(a.mode == Mode::Preview && !a.headings && !a.place[2]);
    a.mode = Mode::Split; a.zoom = 3; a.headings = true; a.place = {-5, 6, 700, 800};
    CHECK(f.save(a));
    const Settings b = SettingsFile(ini).load();
    CHECK(b.mode == Mode::Split && b.zoom == 3 && b.headings && b.place == a.place);
    put(ini, "mode = nonsense\nzoom = 999\nsplit_percent=x\nlast_place = 1 2 -3 4\nunknown = kept\n");
    SettingsFile g(ini);
    Settings c = g.load();
    CHECK(c.mode == Mode::Preview && c.zoom == kMaxZoom && c.split == 50 && !c.place[2]);
    c.zoom = 1;
    CHECK(g.save(c) && bytesOf(ini).find("unknown = kept") != std::string::npos);
}

// One letter for the ink of each sign: Keyword, Type, String, number (#), Comment, Name, + and -.
static std::string inks(const wchar_t* code, const wchar_t* language) {
    std::string s(wcslen(code), '.');
    size_t end = 0;
    for (const InkRun& r : colorCode(code, language)) {
        CHECK(r.start >= end && r.size && r.start + r.size <= s.size());
        end = r.start + r.size;
        std::fill_n(s.begin() + r.start, r.size, ".KTS#CN+-"[int(r.ink)]);
    }
    return s;
}

static void colors() {
    CHECK(inks(L"int a = 0x1F; // x", L"cpp") == "KKK.....####..CCCC");
    CHECK(inks(L"s = \"a\\\"b\" + 'c'", L"c") == "....SSSSSS...SSS");
    CHECK(inks(L"/* a\nb */ f(1.5e-3)", L"js") == "CCCCCCCCC.N.######.");
    CHECK(inks(L"/* never ends", L"js") == "CCCCCCCCCCCCC" && inks(L"\"open\nx", L"js") == "SSSSS..");
    CHECK(inks(L"def f(): # it's\n  \"\"\"a\nb\"\"\"", L"python") == "KKK.N....CCCCCC...SSSSSSSSS");
    CHECK(inks(L"echo $HOME x # it's\nls -l 'a\nb'", L"bash") == "KKKK.TTTTT...CCCCCC....TT.SSSSS");
    CHECK(inks(L"= 1\n: 2", L"ini") == "..#...#" && inks(L": 2", L"yaml") == "..#");  // it has to get on
    CHECK(inks(L"{\"a\": \"b\", \"c\" : true}", L"json") == ".TTT..SSS..TTT...KKKK.");
    CHECK(inks(L"a: 1 # c\n- b: \"x\"", L"yaml") == "T..#.CCC...T..SSS");
    CHECK(inks(L"[x]\n; c\nk = 1", L"ini") == "KKK.CCC.TT..#");
    CHECK(inks(L"<a href=\"x\">t</a><!-- c -->", L"html") == ".K.TTTT.SSS.." ".KK.CCCCCCCCCC");
    CHECK(inks(L"+a\n-b\n c\n@@ 1", L"diff") == "++.--....NNNN");
    CHECK(inks(L"Select 'a\\' FROM t -- c", L"SQL") == "KKKKKK.SSSS.KKKK...CCCC");
    CHECK(inks(L"let x: &'a str = 'b';", L"rust") == "KKK........###...SSS.");
    CHECK(colorCode(L"int a;", L"").empty() && colorCode(L"int a;", L"nonsense").empty() && colorCode(L"int a;", L"cp").empty() && colorCode(L"", L"cpp").empty());
    CHECK(!colorCode(L"int a;", L"{.CPP}").empty() && !colorCode(L"int a;", L"cpp,linenos").empty() && !colorCode(L"int a;", L"cpp title=x").empty());
    // Pieces of everything, cut anywhere, in every language: nothing may be read beyond the end.
    const std::wstring all = L"- a: 'b' \"c\\ `d` <x y='1'> /* */ // -- #[ ]; $e ${f @g 0x1' .5 \"\"\"h ''' --[[ ]] <!-- @@ +i\n-j # rem k\n:: 'a ::b !{} \x15F\xD83D\xDE00\\";
    for (const wchar_t* l : {L"c", L"cs", L"kotlin", L"ts", L"json", L"py", L"sh", L"ps1", L"bat", L"go", L"rs", L"swift", L"php", L"rb", L"lua", L"sql", L"r", L"cmake", L"yaml", L"toml", L"xml", L"css", L"diff"})
        for (size_t from = 0; from < all.size(); from += 3)
            for (size_t n = 0; from + n <= all.size(); ++n) {
                const std::vector<wchar_t> exact(all.begin() + ptrdiff_t(from), all.begin() + ptrdiff_t(from + n));
                size_t end = 0;
                bool whole = true;
                for (const InkRun& r : colorCode({exact.data(), n}, l)) whole = whole && r.start >= end && r.size && r.start + r.size <= n, end = r.start + r.size;
                if (!whole) CHECK(!"runs in order");
            }
    // In the document: over the pieces a long block is cut into.
    std::string text = "```c\n/*";
    for (int i = 0; i < 250; ++i) text += " x\n";
    const Doc d = parsed(text + "*/ int\n```\n");
    CHECK(d.blocks.size() == 3);
    for (const Block& b : d.blocks) CHECK(!b.pieces[0].spans.empty() && b.pieces[0].spans[0].style >> kInkShift == int(CodeInk::Comment));
    CHECK(d.blocks[2].pieces[0].spans.back().style >> kInkShift == int(CodeInk::Keyword));
}

// "a|b|c": what is between the signs is selected; one sign is the caret.
struct Marked { std::string text; size_t from, to; };
static Marked marked(std::string s) {
    const size_t a = s.find('|');
    s.erase(a, 1);
    const size_t b = s.find('|');
    if (b == s.npos) return {s, a, a};
    return {s.erase(b, 1), a, b};
}
static std::string applied(const Marked& m, const TextEdit& e) {
    std::string s = m.text.substr(0, e.from) + e.put + m.text.substr(e.to);
    if (e.selectTo > s.size() || e.selectFrom > e.selectTo) return "bad selection";
    if (e.selectTo != e.selectFrom) s.insert(e.selectTo, 1, '|');
    return s.insert(e.selectFrom, 1, '|');
}
static std::string stars(const char* s, size_t n) { const Marked m = marked(s); return applied(m, toggleStars(m.text, m.from, m.to, n)); }
static std::string linked(const char* s) { const Marked m = marked(s); return applied(m, makeLink(m.text, m.from, m.to)); }
static std::string entered(const char* s) {
    const Marked m = marked(s);
    const auto e = continueList(m.text, m.from, "\n");
    return e ? applied(m, *e) : "-";
}

static void writing() {
    CHECK(stars("a |b c| d", 2) == "a **|b c|** d" && stars("a **|b c|** d", 2) == "a |b c| d" && stars("a |**b c**| d", 2) == "a |b c| d");
    CHECK(stars("a wo|rd", 2) == "a **wo|rd**" && stars("a **wo|rd**", 2) == "a wo|rd" && stars("a |", 2) == "a **|**" && stars("a **|**", 2) == "a |");
    CHECK(stars("**|a|**", 1) == "***|a|***" && stars("***|a|***", 1) == "**|a|**" && stars("***|a|***", 2) == "*|a|*" && stars("*|a|*", 1) == "|a|" && stars("*|a|*", 2) == "***|a|***");
    CHECK(stars("| a |b", 2) == " **|a|** b" && stars("|", 1) == "*|*" && stars("\xC5\x9F|\xC4\xB1", 2) == "**\xC5\x9F|\xC4\xB1**");
    CHECK(stars("|- a\r\n\r\n2. b c \r\n# d|", 2) == "|- **a**\r\n\r\n2. **b c** \r\n# **d**|");
    CHECK(stars("|- **a**\n> **b**|", 2) == "|- a\n> b|" && stars("|**a**\nb|", 2) == "|**a**\n**b**|" && stars("|*\n*|", 1) == "|***\n***|");
    CHECK(linked("a |b c|") == "a [b c](|)" && linked("|https://x.y/z|") == "[|](https://x.y/z)" && linked("|") == "[|]()" && linked("a w|o") == "a [wo](|)");
    CHECK(entered("- a|") == "- a\n- |" && entered("- a|b") == "- a\n- |b" && entered("  * a |  b") == "  * a\n  * |b" && entered("9. a|") == "9. a\n10. |" && entered("3)  a|") == "3)  a\n4)  |");
    CHECK(entered("- [x] a|") == "- [x] a\n- [ ] |" && entered("> a|") == "> a\n> |" && entered("> - a|") == "> - a\n> - |" && entered("x\n- a|\ny") == "x\n- a\n- |\ny");
    CHECK(entered("- a\n- |") == "- a\n|" && entered("- [ ] |\nx") == "|\nx" && entered("> |") == "|" && entered("> - |") == "> |");
    for (const char* plain : {"a|", "|", "|- a", "-| a", "-|", "---|", "* * *|", "1.5 a|", "-a|", "12|", "\n|"}) CHECK(entered(plain) == "-");
    CHECK(entered("999999999. a|") == "999999999. a\n1000000000. |");
}

static void keys() {
    // One command has one key, one key has one command, and each stands once in the list of features.
    for (const Action& a : kActions) {
        CHECK(std::ranges::count(kActions, a.command, &Action::command) == 1 && std::ranges::count(kActions, a.key, &Action::key) == 1);
        CHECK(std::ranges::count_if(kFeatures, [&](const Feature& f) { return std::ranges::count(f.commands, a.command) == 1; }) == 1);
        CHECK(commandFor(a.key.code, a.key.with & WithCtrl, a.key.with & WithShift, a.key.with & WithAlt) == a.command && !shownKey(a.command).empty());
    }
    CHECK(shownKey(CmdSaveAs) == L"Ctrl+Shift+S" && shownKey(CmdBack) == L"Alt+\x2190" && shownKey(CmdForward) == L"Alt+\x2192" && shownKey(CmdZoomIn) == L"Ctrl++" && shownKey(CmdZoomOut) == L"Ctrl+-");
    CHECK(shownKey(CmdZoomReset) == L"Ctrl+0" && shownKey(CmdRefresh) == L"F5" && shownKey(CmdMenu).empty());
    // Of all the keys there are, only these do something: the same signs on the number pad, and plus where this keyboard has it.
    const SHORT plus = VkKeyScanW(L'+');
    for (unsigned code = 0; code < 256; ++code)
        for (int with = 0; with < 8; ++with) {
            const int found = commandFor(code, with & WithCtrl, with & WithShift, with & WithAlt);
            int wanted = 0;
            for (const Action& a : kActions)
                if (a.key == Key{uint8_t(code), uint8_t(with)}) wanted = a.command;
            if (with == WithCtrl) {
                if (code == VK_ADD) wanted = CmdZoomIn;
                if (code == VK_SUBTRACT) wanted = CmdZoomOut;
                if (code >= VK_NUMPAD0 && code <= VK_NUMPAD3) wanted = std::array{CmdZoomReset, CmdWrite, CmdSplit, CmdPreview}[code - VK_NUMPAD0];
            }
            if (code == LOBYTE(plus) && with == (WithCtrl | (HIBYTE(plus) & 1 ? WithShift : 0))) wanted = CmdZoomIn;
            if (found != wanted) std::printf("key %u with %d\n", code, with);
            CHECK(found == wanted);
        }
    CHECK(repeats(CmdZoomIn) && repeats(CmdFindNext) && !repeats(CmdFeatures) && !repeats(CmdBold));
}

static void files(const std::wstring& dir) {
    const std::wstring ini = dir + L"\\sub\\more.ini";
    DeleteFileW(ini.c_str());
    SettingsFile f(ini);
    Settings a = f.load();
    f.addRecent(L"C:\\a.md");  // before anything was ever saved
    a.split = 70; a.maximized = true;
    CHECK(f.save(a) && f.recent().size() == 1);
    Settings b = SettingsFile(ini).load();
    CHECK(b.split == 70 && b.maximized);
    for (int i = 0; i < 14; ++i) f.addRecent(L"C:\\\x15F\\" + std::to_wstring(i) + L" = x.md");
    CHECK(f.recent().size() == kRecentFiles && f.recent()[0] == L"C:\\\x15F\\13 = x.md");
    f.addRecent(L"c:\\\x15E\\10 = X.md");
    CHECK(f.recent().size() == kRecentFiles && f.recent()[0] == L"c:\\\x15E\\10 = X.md");
    f.dropRecent(f.recent()[4]);
    CHECK(f.recent().size() == kRecentFiles - 1);
    f.clearRecent();
    CHECK(f.recent().empty() && SettingsFile(ini).load().split == 70);

    // Lines it does not know stay as they are, and do nothing.
    const std::string unknown[] = {"future = yes", "one more = a b = c", "Zoom = 9"};
    std::string lines = "zoom = 2\n";
    for (const std::string& u : unknown) lines += u + "\n";
    put(ini, lines);
    SettingsFile o(ini);
    a = o.load();
    CHECK(a.zoom == 2);
    a.zoom = 3;
    CHECK(o.save(a) && std::ranges::all_of(unknown, [&](const std::string& u) { return bytesOf(ini).find(u + "\r\n") != std::string::npos; }));

    // The mark that some editors put before the first line.
    put(ini, "\xEF\xBB\xBFzoom = 5\n");
    CHECK(SettingsFile(ini).load().zoom == 5);

    // What cannot be read is not written over, and is as good as before once it can be.
    const std::string kept = "mode = write\nrecent_1 = C:\\a.md\nfuture = stays\n";
    put(ini, kept);
    HANDLE locked = CreateFileW(ini.c_str(), GENERIC_READ, FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    SettingsFile l(ini);
    a = l.load();
    a.zoom = 2;
    CHECK(a.mode == Mode::Preview && !l.save(a));
    l.addRecent(L"C:\\b.md"); l.dropRecent(L"C:\\a.md"); l.clearRecent();
    CHECK(l.recent().empty());
    CloseHandle(locked);
    CHECK(bytesOf(ini) == kept && l.save(a) && SettingsFile(ini).recent().empty() && bytesOf(ini).find("future = stays") != std::string::npos && SettingsFile(ini).load().zoom == 2);
    const std::string large = kept + "x = " + std::string(1024 * 1024, 'x') + "\n";
    put(ini, large);
    SettingsFile h(ini);
    a = h.load();
    a.zoom = 1;
    CHECK(a.mode == Mode::Preview && !h.save(a));
    h.addRecent(L"C:\\b.md"); h.clearRecent();
    CHECK(bytesOf(ini) == large);
    // UTF-16, with its mark and without: what `>` writes in Windows PowerShell.
    for (const char* mark : {"\xFF\xFE", ""}) {
        std::string wide = mark;
        for (const char c : kept) wide += c, wide += '\0';
        put(ini, wide);
        SettingsFile u(ini);
        a = u.load();
        a.zoom = 1;
        CHECK(a.mode == Mode::Preview && u.recent().empty() && !u.save(a));
        u.addRecent(L"C:\\b.md"); u.dropRecent(L"C:\\a.md"); u.clearRecent();
        CHECK(bytesOf(ini) == wide);
    }

    // Another program has it open, as a virus scanner does: for a moment that does not matter, and later nothing is lost.
    // The shortest of three: a busy computer makes things longer, never shorter.
    auto shortest = [](auto&& what) {
        uint64_t least = ~0ull;
        for (int i = 0; i < 3; ++i) { const uint64_t start = GetTickCount64(); what(); least = std::min(least, GetTickCount64() - start); }
        return least;
    };
    for (const DWORD share : {DWORD(FILE_SHARE_READ | FILE_SHARE_WRITE), DWORD(0)}) {  // one can be read meanwhile, the other cannot
        put(ini, kept);
        SettingsFile s(ini);
        a = s.load();
        auto hold = [&] { return CreateFileW(ini.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr); };
        auto after = [](HANDLE file) { return std::jthread([file] { Sleep(60); CloseHandle(file); }); };
        a.zoom = 3;
        { const auto t = after(hold()); CHECK(s.save(a)); }
        { const auto t = after(hold()); s.addRecent(L"C:\\b.md"); }
        CHECK(s.recent().size() == 2 && SettingsFile(ini).recent()[0] == L"C:\\b.md");
        { const auto t = after(hold()); CHECK(SettingsFile(ini).load().zoom == 3); }
        const std::string before = bytesOf(ini);
        const HANDLE held = hold();
        a.zoom = 4;
        const uint64_t waited = shortest([&] { CHECK(!s.save(a)); });
        CHECK(waited >= 280 && waited < 500);  // once for both, reading and writing
        s.addRecent(L"C:\\c.md"); s.addRecent(L"C:\\a.md");
        CHECK(s.recent()[0] == L"C:\\a.md");
        CloseHandle(held);
        CHECK(bytesOf(ini) == before && s.save(a) && SettingsFile(ini).load().zoom == 4);
        CHECK(SettingsFile(ini).recent() == std::vector<std::wstring>({L"C:\\a.md", L"C:\\c.md", L"C:\\b.md"}) && bytesOf(ini).find("future = stays") != std::string::npos);
        // That it is read-only does not pass, so nobody waits.
        const std::string whole = bytesOf(ini);
        SetFileAttributesW(ini.c_str(), FILE_ATTRIBUTE_READONLY);
        a.zoom = 5;
        s.addRecent(L"C:\\d.md");
        CHECK(shortest([&] { CHECK(!s.save(a)); }) < 200 && bytesOf(ini) == whole);
        SetFileAttributesW(ini.c_str(), FILE_ATTRIBUTE_NORMAL);
        CHECK(s.save(a) && SettingsFile(ini).load().zoom == 5 && SettingsFile(ini).recent()[0] == L"C:\\d.md");
        s.addRecent(L"C:\\d.md");  // the first one already: nothing to write
        CHECK(s.recent().size() == 4);
        // A list that was cleared does not come back either, and what is opened afterwards is in it.
        const HANDLE again = hold();
        s.clearRecent();
        CHECK(s.recent().empty());
        s.addRecent(L"C:\\e.md");
        CHECK(s.recent().size() == 1);
        CloseHandle(again);
        CHECK(SettingsFile(ini).recent().size() == 4 && s.save(a) && SettingsFile(ini).recent() == std::vector<std::wstring>({L"C:\\e.md"}));
        WIN32_FIND_DATAW left;
        CHECK(FindFirstFileW((ini + L".*").c_str(), &left) == INVALID_HANDLE_VALUE || std::wstring(left.cFileName) == L"more.ini");
    }

    // Two names are the same file when Windows says so, not when they are the same word.
    CHECK(sameFile(L"C:\\\xC7ocuk.md", L"c:\\\xE7OCUK.MD") && sameFile(L"\x15F", L"\x15E") && !sameFile(L"stra\xDF" L"e.md", L"strasse.md") && !sameFile(L"\x131.md", L"i.md") && !sameFile(L"co-op.md", L"coop.md") && !sameFile(L"a", L"ab"));
    put(ini, "");
    for (const wchar_t* name : {L"C:\\stra\xDF" L"e.md", L"C:\\strasse.md", L"C:\\STRASSE.md"}) f.addRecent(name);
    CHECK(f.recent() == std::vector<std::wstring>({L"C:\\STRASSE.md", L"C:\\stra\xDF" L"e.md"}));

    // A name that is too long is not cut through the middle of a sign.
    const std::wstring smile = L"\xD83D\xDE00";
    CHECK(shortened(L"abcdef", 6) == L"abcdef" && shortened(L"abcdefg", 6) == L"abcde\x2026" && shortened(L"abcdefghij", 6, 2) == L"abc\x2026ij");
    CHECK(shortened(L"abcd" + smile + L"x", 6) == L"abcd\x2026" && shortened(L"abc" + smile + L"xx", 6) == L"abc" + smile + L"\x2026" && shortened(L"abcdefgh" + smile + L"j", 6, 2) == L"abc\x2026j");

    // Where the box of a task is.
    for (const char* text : {"- [ ] a", "---\nk: v\n---\n\n\xC5\x9F\r\n\r\n> 1. x\r\n>    - [ ] a", "a\r\r* [ ] b\r"}) {
        const Doc d = parsed(text);
        bool found = false;
        for (const Block& t : d.blocks) if (t.marker == Marker::Open) found = std::string(text).substr(t.task - 1, 3) == "[ ]";
        CHECK(found);
    }
}

// How far two colors are apart for the eye, from 1 to 21, as the web's rules count it. Words need 4.5.
static double contrast(COLORREF a, COLORREF b) {
    auto light = [](COLORREF c) {
        auto one = [](int v) { return v <= 10 ? v / 255.0 / 12.92 : std::pow((v / 255.0 + 0.055) / 1.055, 2.4); };
        return 0.2126 * one(GetRValue(c)) + 0.7152 * one(GetGValue(c)) + 0.0722 * one(GetBValue(c)) + 0.05;
    };
    return std::max(light(a), light(b)) / std::min(light(a), light(b));
}

// Every ink with every ground that the program really puts it on. What is selected is always drawn in `text`, and so is
// what is found in the preview.
static void looks() {
    for (const Theme& t : {kLight, kDark}) {
        auto all = [&](COLORREF ground, std::initializer_list<COLORREF> inks) { return std::ranges::all_of(inks, [&](COLORREF ink) { return contrast(ink, ground) >= 4.5; }); };
        // The preview: words, quotes and descriptions of pictures, links, note titles, the tick of a task; the head of a table; `code`; blocks of code.
        CHECK(all(t.back, {t.text, t.muted, t.link, t.titles[1], t.titles[2], t.titles[3], t.titles[4], t.titles[5]}) && contrast(t.back, t.link) >= 4.5);
        CHECK(all(t.headBack, {t.text, t.muted, t.link}) && all(t.monoBack, {t.text, t.link}));
        CHECK(all(t.codeBack, {t.text, t.code[1], t.code[2], t.code[3], t.code[4], t.code[5], t.code[6], t.code[7], t.code[8]}));
        // The editor, on the line of the caret and elsewhere; line numbers are drawn in `source`.
        for (const COLORREF ground : {t.back, t.caretLine}) CHECK(all(ground, {t.text, t.heading, t.source, t.sourceCode, t.link}));
        for (const COLORREF ground : {t.selection, t.match, t.matchNow}) CHECK(all(ground, {t.text}));
        // An exception: in the editor `heading`, `source`, `sourceCode` and `link` stay as they are on `match` and `matchNow`, and some of
        // these are below 4.5. Only the current match has to be read at once, and that one is selected; coloring all of them made
        // finding or scrolling slower in a large text, and speed comes first.
        // The bar: buttons and what is said beside them, a button under the mouse, one that is pressed or on, Refresh when it warns.
        CHECK(all(t.bar, {t.text, t.muted}) && all(t.barHot, {t.text}) && all(t.barOn, {t.text}) && all(t.warn, {t.warnText}));
        // The features have titles, keys and explanations on `back`.
        CHECK(all(t.back, {t.heading, t.text, t.muted}));
        // A sign is larger than a letter and needs 3: that of a button whose window or menu is open. `off` is meant to be weak.
        CHECK(contrast(t.link, t.barOn) >= 3);
    }
}

int wmain(int count, wchar_t** args) {
    if (count < 2) return std::puts("Usage: core_test <an empty folder> [files...]"), 2;
    CreateDirectoryW(args[1], nullptr);
    documents(args[1]);
    markdown();
    rest(args[1]);
    colors();
    writing();
    keys();
    files(args[1]);
    looks();
    for (int i = 2; i < count; ++i) {
        DiskFile f;
        std::string text;
        if (f.read(args[i], text) != DiskFile::Result::Ok) { std::printf("cannot read %ls\n", args[i]); continue; }
        const auto t = std::chrono::steady_clock::now();
        const Doc d = parseMarkdown(text);
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
        int line = 0;
        bool ordered = true;
        for (const Block& b : d.blocks) ordered = ordered && b.line >= line && b.line < d.lines, line = b.line;
        CHECK(ordered);
        parsed(text);
        std::string back;
        CHECK(encode(text, f.encoding(), back) && back == bytesOf(args[i]));
        if (ms > 5) std::printf("%6.1f ms %5zu KB %6zu blocks  %ls\n", ms, text.size() / 1024, d.blocks.size(), args[i]);
    }
    std::printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
