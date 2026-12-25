#include "markdown.h"

#include <md4c.h>
extern "C" {
#include <entity.h>
}
#include <windows.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <utility>

#include "code.h"
#include "document.h"

namespace {

constexpr int kCodeLines = 100;  // of a code block in one piece, so that a long one is laid out only where it is looked at
constexpr size_t kLongest = 20'000;  // letters in one piece: a longer paragraph or line goes on in a block of its own
constexpr size_t kColumns = 128;     // of a table; those beyond are left out

// With its & and ; signs. An unknown one stays as it is written.
std::wstring entity(std::string_view s) {
    auto sign = [](unsigned long c) {
        if (!c || c > 0x10FFFF || (c >= 0xD800 && c < 0xE000)) return std::wstring(1, L'\xFFFD');
        if (c < 0x10000) return std::wstring(1, wchar_t(c));
        return std::wstring{wchar_t(0xD800 + ((c - 0x10000) >> 10)), wchar_t(0xDC00 + ((c - 0x10000) & 0x3ff))};
    };
    if (s.size() > 3 && s[1] == '#') {
        const bool hex = s[2] == 'x' || s[2] == 'X';
        const std::string digits(s.substr(hex ? 3 : 2, s.size() - (hex ? 4 : 3)));
        if (!digits.empty() && digits.find_first_not_of(hex ? "0123456789abcdefABCDEF" : "0123456789") == digits.npos)
            return sign(std::strtoul(digits.c_str(), nullptr, hex ? 16 : 10));
    }
    if (const ENTITY* e = entity_lookup(s.data(), s.size())) return sign(e->codepoints[0]) + (e->codepoints[1] ? sign(e->codepoints[1]) : L"");
    return widen(s.data(), s.size());
}

std::wstring withEntities(std::string_view s) {
    std::wstring out;
    while (!s.empty()) {
        const size_t amp = s.find('&');
        const size_t length = amp == s.npos ? s.npos : s.substr(amp, 34).find(';'), end = amp + length;
        if (length == s.npos) {
            const size_t n = amp == s.npos ? s.size() : amp + 1;
            out += widen(s.data(), n);
            s.remove_prefix(n);
            continue;
        }
        out += widen(s.data(), amp);
        out += entity(s.substr(amp, end - amp + 1));
        s.remove_prefix(end + 1);
    }
    return out;
}

std::wstring attribute(const MD_ATTRIBUTE& a) {
    std::wstring out;
    if (!a.text) return out;
    for (int i = 0; a.substr_offsets[i] < a.size; ++i) {
        const std::string_view part(a.text + a.substr_offsets[i], a.substr_offsets[i + 1] - a.substr_offsets[i]);
        out += a.substr_types[i] == MD_TEXT_ENTITY ? entity(part) : a.substr_types[i] == MD_TEXT_NULLCHAR ? L"\xFFFD" : widen(part.data(), part.size());
    }
    return out;
}

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
bool isLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// Whatever a line ends with becomes \n.
std::wstring withPlainEnds(std::wstring s) {
    size_t to = 0;
    for (size_t i = 0; i < s.size(); ++i)
        if (s[i] != L'\r') s[to++] = s[i];
        else if (i + 1 == s.size() || s[i + 1] != L'\n') s[to++] = L'\n';
    s.resize(to);
    return s;
}

// The name GitHub and VS Code give a heading in links.
std::wstring slug(const std::wstring& heading) {
    std::wstring s;
    for (const wchar_t c : heading) {
        if (c == L' ') s += L'-';
        else if (c == L'-' || c == L'_' || IsCharAlphaNumericW(c)) s += c;
    }
    CharLowerBuffW(s.data(), DWORD(s.size()));
    return s;
}

class Builder {
public:
    explicit Builder(std::string_view source, bool onlyHeadings = false) : source_(source), onlyHeadings_(onlyHeadings) {
        lines_.push_back(0);
        for (size_t i = 0; i < source.size(); ++i)  // \r alone ends a line too, for the editor and for md4c
            if (source[i] == '\n' || (source[i] == '\r' && (i + 1 == source.size() || source[i + 1] != '\n'))) lines_.push_back(uint32_t(i + 1));
    }

    Doc build() {
        const size_t body = body_ = frontMatter();
        MD_PARSER p{};
        p.flags = MD_DIALECT_GITHUB | MD_FLAG_LATEXMATHSPANS;
        p.enter_block = [](MD_BLOCKTYPE t, void* d, void* me) { if (static_cast<Builder*>(me)->wants(t)) static_cast<Builder*>(me)->enter(t, d); return 0; };
        p.leave_block = [](MD_BLOCKTYPE t, void* d, void* me) { if (static_cast<Builder*>(me)->wants(t)) static_cast<Builder*>(me)->leave(t, d); return 0; };
        p.enter_span = [](MD_SPANTYPE t, void* d, void* me) { return static_cast<Builder*>(me)->enterSpan(t, d), 0; };
        p.leave_span = [](MD_SPANTYPE t, void*, void* me) { return static_cast<Builder*>(me)->leaveSpan(t), 0; };
        p.text = [](MD_TEXTTYPE t, const MD_CHAR* s, MD_SIZE n, void* me) { return static_cast<Builder*>(me)->text(t, {s, n}), 0; };
        md_parse(source_.data() + body, MD_SIZE(source_.size() - body), &p, this);
        endLeaf();

        doc_.lines = int(lines_.size());
        uint32_t at = 0;
        int line = 0;
        for (Block& b : doc_.blocks) {
            b.line = line = std::max(line, b.line);
            for (Piece& piece : b.pieces) {
                piece.at = at;
                at += uint32_t(piece.text.size()) + 1;
            }
        }
        doc_.size = at;
        return std::move(doc_);
    }

private:
    struct List { bool ordered, tight; int next; };

    // For the headings alone: they, HTML, which can hold some, and rules, which take a line that no heading may be given.
    bool wants(MD_BLOCKTYPE t) const { return !onlyHeadings_ || t == MD_BLOCK_H || t == MD_BLOCK_HTML || t == MD_BLOCK_HR; }
    bool passes() const { return onlyHeadings_ && leaf_ < 0; }

    // --- Where things are in the source

    int lineAt(size_t offset) const { return int(std::upper_bound(lines_.begin(), lines_.end(), uint32_t(offset)) - lines_.begin()) - 1; }

    // md4c hands out pieces of the source itself wherever it can, and these tell where in it we are.
    bool within(std::string_view s) const { return !s.empty() && s.data() >= source_.data() && s.data() + s.size() <= source_.data() + source_.size(); }

    void see(std::string_view s, int linesBefore = 0) {
        if (!within(s)) return;
        const size_t offset = size_t(s.data() - source_.data());
        if (leaf_ >= 0 && block().line < 0) block().line = std::max(0, lineAt(offset) - linesBefore);
        seen_ = std::max(seen_, offset + s.size());
    }

    // The line of a block that showed nothing of the source: the next one that is not empty.
    int nextLine() {
        size_t line = seen_ ? size_t(lineAt(seen_ - 1)) + 1 : 0;
        for (; line + 1 < lines_.size(); ++line)
            if (source_.substr(lines_[line], lines_[line + 1] - lines_[line]).find_first_not_of(" \t\r\n") != std::string_view::npos) break;
        line = std::min(line, lines_.size() - 1);
        seen_ = std::max(seen_, line + 1 < lines_.size() ? size_t(lines_[line + 1]) : source_.size());
        return int(line);
    }

    // --- Building blocks

    Block& block() { return doc_.blocks[size_t(leaf_)]; }
    Piece& piece() { return block().pieces.back(); }

    float usualGap() const {
        if (doc_.blocks.empty()) return 0;
        if (!lists_.empty()) return lists_.back().tight ? 0.25f : 0.6f;
        return 0.85f;
    }

    void newLeaf(Kind kind) {
        endLeaf();
        Block b;
        b.kind = kind;
        b.line = -1;
        b.indent = indent_;
        b.gap = usualGap();
        b.bars = bars_;
        b.marker = marker_;
        b.sign = marker_ == Marker::None ? 0 : sign_;
        b.number = number_;
        b.task = marker_ == Marker::Open || marker_ == Marker::Done ? task_ : 0;
        marker_ = Marker::None;
        if (kind != Kind::Rule && kind != Kind::Row) b.pieces.emplace_back();
        leaf_ = int(doc_.blocks.size());
        doc_.blocks.push_back(std::move(b));
        bold_ = italic_ = mono_ = strike_ = small_ = 0;
        openLinks_.clear();
    }

    void endLeaf() {
        if (leaf_ < 0) return;
        if (block().line < 0) block().line = nextLine();
        leaf_ = -1;
    }

    // An item without a text of its own still has its sign.
    void emptyItem() {
        if (marker_ == Marker::None) return;
        newLeaf(Kind::Text);
        endLeaf();
    }

    // Text in a list item without empty lines between the items comes without a paragraph around it.
    void needLeaf() {
        if (leaf_ < 0) newLeaf(Kind::Text);
    }

    void append(std::wstring_view s) {
        if (s.empty()) return;
        needLeaf();
        if (block().pieces.empty()) return;
        if (block().kind == Kind::Text && !block().heading)
            while (piece().text.size() + s.size() > kLongest) {
                const size_t room = kLongest - std::min(kLongest, piece().text.size()), blank = s.substr(0, room).rfind(L' ');
                size_t n = blank != s.npos ? blank + 1 : room;
                if (n && n < s.size() && s[n] >= 0xDC00 && s[n] < 0xE000) --n;  // both halves of a character stay together
                if (n) appendHere(s.substr(0, n));
                goOn();
                s.remove_prefix(n);
                if (s.empty()) return;
            }
        appendHere(s);
    }

    // A new block for the rest of the text at hand, which looks as if nothing had happened.
    void goOn() {
        Block next = block();
        next.pieces.assign(1, {});
        next.marker = Marker::None;
        next.gap = 0;
        next.goesOn = true;
        next.line = std::max(block().line, htmlLine_ >= 0 ? htmlLine_ : seen_ ? lineAt(seen_ - 1) : 0);
        doc_.blocks.push_back(std::move(next));
        leaf_ = int(doc_.blocks.size()) - 1;
    }

    void appendHere(std::wstring_view s) {
        Piece& p = piece();
        const uint16_t style = uint16_t((bold_ > 0 ? Bold : 0) | (italic_ > 0 ? Italic : 0) | (mono_ > 0 ? Mono : 0) | (strike_ > 0 ? Strike : 0) |
                                        (small_ > 0 ? Small : 0));
        const int link = openLinks_.empty() ? -1 : openLinks_.back();
        const uint32_t at = uint32_t(p.text.size());
        p.text += s;
        if (!style && link < 0) return;
        if (!p.spans.empty()) {
            Span& last = p.spans.back();
            if (last.start + last.size == at && last.style == style && last.link == link) {
                last.size += uint32_t(s.size());
                return;
            }
        }
        p.spans.push_back({at, uint32_t(s.size()), style, link});
    }

    void picture(Picture p) {
        needLeaf();
        if (block().pieces.empty()) return;
        append(L"\xFFFC");
        p.at = uint32_t(piece().text.size()) - 1;
        piece().pictures.push_back(std::move(p));
    }

    void openLink(std::wstring target) {
        doc_.links.push_back(std::move(target));
        openLinks_.push_back(int(doc_.links.size()) - 1);
    }

    void quote(Tone tone) {
        bars_.push_back({indent_, tone, nextBar_++});
        indent_ += 1.2f;
    }

    // --- What md4c tells

    // The tags within a text, which can go on over several lines: md4c hands them out line by line.
    void endTags() {
        if (tags_.empty()) return;
        const std::string s = std::exchange(tags_, {});
        html(s, false);
    }

    void enter(MD_BLOCKTYPE type, void* detail) {
        endTags();
        if (type != MD_BLOCK_THEAD && type != MD_BLOCK_TBODY && type != MD_BLOCK_TH && type != MD_BLOCK_TD) endLeaf();
        switch (type) {
            case MD_BLOCK_QUOTE: quote(Tone::Quote); break;
            case MD_BLOCK_ADMONITION: {
                const std::wstring name = attribute(static_cast<MD_BLOCK_ADMONITION_DETAIL*>(detail)->type);
                constexpr struct { const wchar_t* name; const wchar_t* title; Tone tone; } kinds[] = {
                    {L"note", L"Note", Tone::Note}, {L"tip", L"Tip", Tone::Tip}, {L"important", L"Important", Tone::Important},
                    {L"warning", L"Warning", Tone::Warning}, {L"caution", L"Caution", Tone::Caution}};
                const auto* kind = &kinds[0];
                for (const auto& k : kinds)
                    if (lstrcmpiW(name.c_str(), k.name) == 0) kind = &k;
                quote(kind->tone);
                newLeaf(Kind::Text);
                block().title = true;
                block().tone = kind->tone;
                bold_ = 1;
                append(kind->title);
                endLeaf();
                break;
            }
            case MD_BLOCK_UL:
                emptyItem();  // a list right at the start of an item
                lists_.push_back({false, static_cast<MD_BLOCK_UL_DETAIL*>(detail)->is_tight != 0, 0});
                indent_ += 1.9f;
                break;
            case MD_BLOCK_OL:
                emptyItem();
                lists_.push_back({true, static_cast<MD_BLOCK_OL_DETAIL*>(detail)->is_tight != 0, int(static_cast<MD_BLOCK_OL_DETAIL*>(detail)->start)});
                indent_ += 1.9f;
                break;
            case MD_BLOCK_LI: {
                const auto* d = static_cast<MD_BLOCK_LI_DETAIL*>(detail);
                List& list = lists_.back();
                number_ = list.next++;
                sign_ = indent_;
                task_ = uint32_t(body_ + d->task_mark_offset);
                marker_ = d->is_task ? (d->task_mark == ' ' ? Marker::Open : Marker::Done) : list.ordered ? Marker::Number : Marker::Bullet;
                break;
            }
            case MD_BLOCK_HR:
                newLeaf(Kind::Rule);
                block().gap = 1.3f;
                break;
            case MD_BLOCK_H: {
                const int level = int(static_cast<MD_BLOCK_H_DETAIL*>(detail)->level);
                newLeaf(Kind::Text);
                heading(level);
                break;
            }
            case MD_BLOCK_CODE:
                newLeaf(Kind::Code);
                verbatim_ = true;
                fenced_ = static_cast<MD_BLOCK_CODE_DETAIL*>(detail)->fence_char != 0;
                language_ = attribute(static_cast<MD_BLOCK_CODE_DETAIL*>(detail)->info);
                break;
            case MD_BLOCK_HTML:
                newLeaf(Kind::Text);
                verbatim_ = true;
                break;
            case MD_BLOCK_P: newLeaf(Kind::Text); break;
            case MD_BLOCK_TABLE: {
                Table t;
                t.columns.resize(std::min<size_t>(kColumns, static_cast<MD_BLOCK_TABLE_DETAIL*>(detail)->col_count));
                column_ = 0;
                t.firstRow = int(doc_.blocks.size());
                doc_.tables.push_back(std::move(t));
                break;
            }
            case MD_BLOCK_THEAD: head_ = true; break;
            case MD_BLOCK_TBODY: head_ = false; break;
            case MD_BLOCK_TR: {
                Table& t = doc_.tables.back();
                newLeaf(Kind::Row);
                Block& b = block();
                b.table = int(doc_.tables.size()) - 1;
                b.first = t.rows++ == 0;
                b.title = head_;
                if (!b.first) b.gap = 0;
                column_ = 0;
                break;
            }
            case MD_BLOCK_TH:
            case MD_BLOCK_TD: {
                Table& t = doc_.tables.back();
                const size_t column = column_++;
                if ((beyond_ = column >= t.columns.size())) break;
                const MD_ALIGN align = static_cast<MD_BLOCK_TD_DETAIL*>(detail)->align;
                if (type == MD_BLOCK_TH)
                    t.columns[column] = align == MD_ALIGN_CENTER ? Table::Center : align == MD_ALIGN_RIGHT ? Table::Right : Table::Left;
                block().pieces.emplace_back();
                bold_ = type == MD_BLOCK_TH;
                break;
            }
            case MD_BLOCK_FOOTNOTE_DEF_SECTION:
                newLeaf(Kind::Rule);
                block().gap = 1.3f;
                block().line = int(lines_.size()) - 1;
                endLeaf();
                lists_.push_back({true, true, 1});
                indent_ += 1.9f;
                break;
            case MD_BLOCK_FOOTNOTE_DEF: {
                const auto* d = static_cast<MD_BLOCK_FOOTNOTE_DEF_DETAIL*>(detail);
                sign_ = indent_;
                marker_ = Marker::Number;
                number_ = int(d->id);
                doc_.anchors.push_back({L"\x1" + std::to_wstring(d->id), int(doc_.blocks.size())});
                break;
            }
            default: break;
        }
    }

    void leave(MD_BLOCKTYPE type, void*) {
        endTags();
        switch (type) {
            case MD_BLOCK_QUOTE:
            case MD_BLOCK_ADMONITION:
                endLeaf();
                bars_.pop_back();
                indent_ -= 1.2f;
                break;
            case MD_BLOCK_UL:
            case MD_BLOCK_OL:
            case MD_BLOCK_FOOTNOTE_DEF_SECTION:
                endLeaf();
                lists_.pop_back();
                indent_ -= 1.9f;
                break;
            case MD_BLOCK_LI:
            case MD_BLOCK_FOOTNOTE_DEF:
                emptyItem();
                endLeaf();
                break;
            case MD_BLOCK_H: {
                doc_.anchors.push_back({unusedName(slug(piece().text)), leaf_});
                endLeaf();
                break;
            }
            case MD_BLOCK_CODE:
                verbatim_ = false;
                endCode();
                break;
            case MD_BLOCK_HTML: {
                verbatim_ = false;
                const std::string s = std::move(raw_);
                raw_.clear();
                html(s, true);
                trimHtml();
                htmlLine_ = -1;
                break;
            }
            case MD_BLOCK_TH:
            case MD_BLOCK_TD:
                bold_ = 0;
                beyond_ = false;
                break;
            case MD_BLOCK_TR: {
                // md4c fills short rows up. Empty cells at the end are left out again: a small file could make endless ones.
                auto& cells = block().pieces;
                while (cells.size() > 1 && cells.back().text.empty()) cells.pop_back();
                cells.shrink_to_fit();
                endLeaf();
                break;
            }
            case MD_BLOCK_TABLE:
                endLeaf();
                if (!doc_.blocks.empty() && doc_.tables.back().rows) {
                    // Rows other than the last one are not the last one.
                    const Table& t = doc_.tables.back();
                    for (int i = 0; i < t.rows; ++i) doc_.blocks[size_t(t.firstRow + i)].last = i == t.rows - 1;
                }
                break;
            case MD_BLOCK_THEAD:
            case MD_BLOCK_TBODY: break;
            default: endLeaf();
        }
    }

    void enterSpan(MD_SPANTYPE type, void* detail) {
        if (beyond_ || passes()) return;
        endTags();
        needLeaf();
        switch (type) {
            case MD_SPAN_EM: ++italic_; break;
            case MD_SPAN_STRONG: ++bold_; break;
            case MD_SPAN_DEL: ++strike_; break;
            case MD_SPAN_CODE: ++mono_; break;
            case MD_SPAN_A: openLink(attribute(static_cast<MD_SPAN_A_DETAIL*>(detail)->href)); break;
            case MD_SPAN_IMG:
                if (pictureDepth_++ == 0) {
                    picture_ = {};
                    picture_.source = attribute(static_cast<MD_SPAN_IMG_DETAIL*>(detail)->src);
                }
                break;
            case MD_SPAN_FOOTNOTE_REF: {
                const std::wstring id = std::to_wstring(static_cast<MD_SPAN_FOOTNOTE_REF_DETAIL*>(detail)->id);
                openLink(L"#\x1" + id);
                ++small_;
                append(L"[" + id + L"]");
                break;
            }
            case MD_SPAN_LATEXMATH: ++mono_; append(L"$"); break;
            case MD_SPAN_LATEXMATH_DISPLAY: ++mono_; append(L"$$"); break;
            default: break;
        }
    }

    void leaveSpan(MD_SPANTYPE type) {
        if (beyond_ || passes()) return;
        endTags();
        switch (type) {
            case MD_SPAN_EM: --italic_; break;
            case MD_SPAN_STRONG: --bold_; break;
            case MD_SPAN_DEL: --strike_; break;
            case MD_SPAN_CODE: --mono_; break;
            case MD_SPAN_A:
                if (!openLinks_.empty()) openLinks_.pop_back();
                break;
            case MD_SPAN_IMG:
                if (--pictureDepth_ == 0) picture(std::move(picture_));
                break;
            case MD_SPAN_FOOTNOTE_REF:
                --small_;
                if (!openLinks_.empty()) openLinks_.pop_back();
                break;
            case MD_SPAN_LATEXMATH: append(L"$"); --mono_; break;
            case MD_SPAN_LATEXMATH_DISPLAY: append(L"$$"); --mono_; break;
            default: break;
        }
    }

    void text(MD_TEXTTYPE type, std::string_view s) {
        if (passes()) return see(s);
        if (verbatim_) {
            see(s, rawLines_ + (block().kind == Kind::Code && fenced_ ? 1 : 0));
            rawLines_ += int(std::count(s.begin(), s.end(), '\n'));
            if (type == MD_TEXT_NULLCHAR) raw_ += "\xEF\xBF\xBD";
            else raw_ += s;
            return;
        }
        if (beyond_) return;
        needLeaf();
        see(s);
        if (type == MD_TEXT_HTML) {
            if (!pictureDepth_) tags_ += s;
            return;
        }
        endTags();
        std::wstring w;
        switch (type) {
            case MD_TEXT_NULLCHAR: w = L"\xFFFD"; break;
            case MD_TEXT_BR: w = L"\n"; break;
            case MD_TEXT_SOFTBR: w = L" "; break;
            case MD_TEXT_ENTITY: w = entity(s); break;
            default: w = widen(s.data(), s.size());
        }
        if (pictureDepth_) picture_.alt += w;
        else append(w);
    }

    // --- Parts of their own

    void heading(int level) {
        constexpr float gaps[] = {1.5f, 1.5f, 1.3f, 1.2f, 1.1f, 1.1f};
        block().heading = uint8_t(level);
        if (leaf_ > 0) block().gap = gaps[level - 1];
    }

    // The second heading of a name gets -1, the third -2 and so on, as on GitHub.
    std::wstring unusedName(const std::wstring& name) {
        const auto known = names_.find(name);
        if (known == names_.end()) return names_[name] = 0, name;
        int n = known->second;
        std::wstring next;
        do next = name + L"-" + std::to_wstring(++n);
        while (names_.contains(next));
        known->second = n;
        names_[next] = 0;
        return next;
    }

    void endCode() {
        rawLines_ = 0;
        std::wstring all = widen(raw_);
        raw_.clear();
        if (!all.empty() && all.back() == L'\n') all.pop_back();
        std::erase(all, L'\r');
        splitCode(all, fenced_ ? 1 : 0, language_);
        endLeaf();
    }

    // Puts the text into the block at hand and as many after it as it takes.
    void splitCode(const std::wstring& all, int fence, const std::wstring& language) {
        const std::vector<InkRun> inks = colorCode(all, language);
        auto ink = inks.begin();
        if (block().line < 0) block().line = nextLine();
        const int firstLine = block().line + fence;
        int line = 0;
        for (size_t at = 0;;) {
            // As many whole lines as fit, or a part of one that is too long.
            size_t end = all.find(L'\n', at), lines = 1;
            while (end != all.npos && lines < kCodeLines) {
                const size_t next = all.find(L'\n', end + 1);
                if (std::min(next, all.size()) - at > kLongest) break;
                end = next;
                ++lines;
            }
            end = std::min(end, all.size());
            const bool cut = end - at > kLongest;
            if (cut) {
                end = at + kLongest;
                if (all[end] >= 0xDC00 && all[end] < 0xE000) --end;
            }
            block().pieces[0].text = all.substr(at, end - at);
            for (; ink != inks.end() && ink->start < end; ++ink) {
                const size_t from = std::max<size_t>(ink->start, at), to = std::min<size_t>(ink->start + ink->size, end);
                if (from < to) block().pieces[0].spans.push_back({uint32_t(from - at), uint32_t(to - from), uint16_t(int(ink->ink) << kInkShift), -1});
                if (ink->start + ink->size > end) break;  // the rest of it is in the next block
            }
            block().last = end == all.size();
            if (block().last) return;
            line += cut ? 0 : int(lines);
            at = cut ? end : end + 1;
            goOn();
            block().first = false;
            block().goesOn = cut;
            block().line = firstLine + line;
        }
    }

    // Settings between two lines of --- at the very top. Returns where the Markdown begins.
    size_t frontMatter() {
        if (!source_.starts_with("---\n") && !source_.starts_with("---\r")) return 0;
        bool settings = false;
        for (size_t i = 1; i < lines_.size(); ++i) {
            const size_t end = i + 1 < lines_.size() ? lines_[i + 1] : source_.size();
            std::string_view line = source_.substr(lines_[i], end - lines_[i]);
            while (!line.empty() && isSpace(line.back())) line.remove_suffix(1);
            if (!settings) {
                // It begins with a name and a colon. Anything else is a text with a rule above it.
                const size_t colon = line.find(':');
                settings = colon != 0 && colon < line.find_first_of(" \t#") && (colon + 1 == line.size() || line[colon + 1] == ' ');
                if (!settings && !line.starts_with('#')) return 0;
            }
            if (line != "---" && line != "...") continue;
            std::wstring all = withPlainEnds(widen(source_.data() + lines_[1], lines_[i] - lines_[1]));
            if (!all.empty() && all.back() == L'\n') all.pop_back();
            newLeaf(Kind::Code);
            block().line = 0;
            if (!onlyHeadings_) splitCode(all, 1, L"yaml");
            endLeaf();
            seen_ = end;
            return end;
        }
        return 0;
    }

    // --- HTML: the tags people do use in Markdown. Others stay visible, since most of them are no HTML at all: <name>.

    static std::string htmlAttribute(std::string_view tag, std::string_view name) {
        for (size_t i = 0; i < tag.size();) {
            while (i < tag.size() && (isSpace(tag[i]) || tag[i] == '/')) ++i;
            const size_t start = i;
            while (i < tag.size() && !isSpace(tag[i]) && tag[i] != '=') ++i;
            const std::string_view key = tag.substr(start, i - start);
            while (i < tag.size() && isSpace(tag[i])) ++i;
            std::string_view value;
            if (i < tag.size() && tag[i] == '=') {
                ++i;
                while (i < tag.size() && isSpace(tag[i])) ++i;
                if (i < tag.size() && (tag[i] == '"' || tag[i] == '\'')) {
                    const size_t end = std::min(tag.find(tag[i], i + 1), tag.size());
                    value = tag.substr(i + 1, end - i - 1);
                    i = end + 1;
                } else {
                    const size_t from = i;
                    while (i < tag.size() && !isSpace(tag[i])) ++i;
                    value = tag.substr(from, i - from);
                }
            } else if (key.empty()) ++i;
            if (key.size() == name.size() && _strnicmp(key.data(), name.data(), key.size()) == 0) return std::string(value);
        }
        return {};
    }

    void htmlText(std::string_view s, bool isBlock) {
        if (!isBlock) return append(withEntities(s));
        std::wstring w;
        for (const wchar_t c : withEntities(s)) {
            const bool blank = c == L' ' || c == L'\t' || c == L'\n' || c == L'\r';
            if (!blank) w += c;
            else {
                const wchar_t before = !w.empty() ? w.back() : leaf_ >= 0 && !piece().text.empty() ? piece().text.back() : L' ';
                if (before != L' ' && before != L'\n') w += L' ';
            }
        }
        append(w);
    }

    void htmlBreak(bool isBlock, int level) {
        if (!isBlock) return;
        if (leaf_ >= 0 && !piece().text.empty()) {
            trimHtml();
            newLeaf(Kind::Text);
        }
        needLeaf();
        block().line = htmlLine_;
        if (level) heading(level);
        else if (block().heading) {
            block().heading = 0;
            block().gap = usualGap();
        }
    }

    void trimHtml() {
        if (leaf_ < 0) return;
        Piece& p = piece();
        while (!p.text.empty() && (p.text.back() == L' ' || p.text.back() == L'\n')) p.text.pop_back();
        while (!p.spans.empty() && p.spans.back().start >= p.text.size()) p.spans.pop_back();
        if (!p.spans.empty()) p.spans.back().size = std::min(p.spans.back().size, uint32_t(p.text.size()) - p.spans.back().start);
        if (block().line < 0) block().line = nextLine();
        if (block().heading && !p.text.empty()) doc_.anchors.push_back({unusedName(slug(p.text)), leaf_});
        if (p.text.empty() && block().marker == Marker::None) doc_.blocks.pop_back();
        leaf_ = -1;
    }

    // A place that has a name of its own, which is what "back to top" often leads to. A block that stays empty goes, and the next one
    // has its number then.
    void place(const std::string& name, std::string_view rest) {
        std::string own = htmlAttribute(rest, "id");
        if (own.empty() && name == "a") own = htmlAttribute(rest, "name");
        if (!own.empty()) doc_.anchors.push_back({withEntities(own), leaf_ >= 0 ? leaf_ : int(doc_.blocks.size())});
    }

    // Returns false when it does not know the tag.
    bool htmlTag(const std::string& name, bool closing, std::string_view rest, bool isBlock) {
        const int step = closing ? -1 : 1;
        auto is = [&](std::initializer_list<const char*> names) {
            return std::any_of(names.begin(), names.end(), [&](const char* n) { return name == n; });
        };
        auto count = [&](int& n) { n = std::max(0, n + step); };
        if (is({"b", "strong", "summary", "th"})) {
            if (name == "summary") htmlBreak(isBlock, 0);
            count(bold_);
            if (name == "th" && closing) htmlText("  ", false);
        }
        else if (is({"i", "em", "cite", "var"})) count(italic_);
        else if (is({"code", "kbd", "samp", "tt"})) count(mono_);
        else if (is({"s", "del", "strike"})) count(strike_);
        else if (is({"sub", "sup", "small"})) count(small_);
        else if (name == "br") append(L"\n");
        else if (name == "a") {
            if (!closing) {
                openLink(withEntities(htmlAttribute(rest, "href")));
                if (doc_.links.back().empty()) openLinks_.back() = -1;  // only the name of a place
            }
            else if (!openLinks_.empty()) openLinks_.pop_back();
        } else if (name == "img") {
            Picture p;
            p.source = withEntities(htmlAttribute(rest, "src"));
            p.alt = withEntities(htmlAttribute(rest, "alt"));
            auto length = [&](const char* side) {
                const std::string v = htmlAttribute(rest, side);
                return v.ends_with('%') ? 0 : std::clamp(std::atoi(v.c_str()), 0, 10000);
            };
            p.width = length("width");
            p.height = length("height");
            picture(std::move(p));
        } else if (name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6') htmlBreak(isBlock, closing ? 0 : name[1] - '0');
        else if (is({"p", "div", "center", "details", "table", "ul", "ol", "dl", "blockquote", "pre", "hr", "section", "figure", "figcaption"}))
            htmlBreak(isBlock, 0);
        else if (is({"tr", "li", "dt", "dd"})) {
            if (isBlock && leaf_ >= 0 && !piece().text.empty() && piece().text.back() != L'\n') append(L"\n");
            if (name == "li" && !closing) append(L"\x2022 ");
        } else if (name == "td") {
            if (closing) htmlText("  ", false);
        } else if (!is({"span", "font", "u", "ins", "mark", "q", "abbr", "thead", "tbody", "picture", "source", "wbr", "nobr", "colgroup", "col"}))
            return false;
        return true;
    }

    void html(std::string_view s, bool isBlock) {
        rawLines_ = 0;
        size_t patience = 8 * s.size() + 100'000;  // for tags that never end, each of which is looked for to the end of the text
        const char* counted = s.data();
        if (isBlock) htmlLine_ = std::max(0, block().line);
        while (!s.empty()) {
            const size_t open = s.find('<');
            htmlText(s.substr(0, open), isBlock);
            if (open == s.npos) return;
            s.remove_prefix(open);
            if (isBlock) htmlLine_ += int(std::count(counted, s.data(), '\n'));  // each line of the block comes with its end
            counted = s.data();
            if (!patience) return htmlText(s, isBlock);
            if (s.starts_with("<!--")) {
                const size_t end = s.find("-->");
                if (end == s.npos) return;
                s.remove_prefix(end + 3);
                continue;
            }
            const bool closing = s.size() > 1 && s[1] == '/';
            size_t i = closing ? 2 : 1;
            const size_t start = i;
            while (i < s.size() && (isLetter(s[i]) || (i > start && s[i] >= '0' && s[i] <= '9'))) ++i;
            std::string name(s.substr(start, i - start));
            for (char& c : name) c = char(c | 0x20);
            char quoted = 0;
            size_t end = i;
            for (; end < s.size() && (quoted || s[end] != '>'); ++end) {
                if (quoted) quoted = s[end] == quoted ? char(0) : quoted;
                else if (s[end] == '"' || s[end] == '\'') quoted = s[end];
            }
            patience -= std::min(patience, end);
            const bool isTag = !name.empty() && end < s.size() && (isSpace(s[i]) || s[i] == '/' || s[i] == '>');
            if (isTag && (name == "script" || name == "style") && !closing) {
                const size_t close = s.find("</" + name, end);
                if (close == s.npos) return;
                s.remove_prefix(close);
                const size_t after = s.find('>');
                if (after == s.npos) return;
                s.remove_prefix(after + 1);
                continue;
            }
            if (isTag && htmlTag(name, closing, s.substr(i, end - i), isBlock)) {
                if (!closing) place(name, s.substr(i, end - i));
                s.remove_prefix(end + 1);
                continue;
            }
            append(L"<");
            s.remove_prefix(1);
        }
    }

    std::string_view source_;
    bool onlyHeadings_;
    std::vector<uint32_t> lines_;
    size_t seen_ = 0;
    Doc doc_;
    int leaf_ = -1;                 // the block that takes the text now
    float indent_ = 0;
    std::vector<Bar> bars_;
    int nextBar_ = 0;
    std::vector<List> lists_;
    Marker marker_ = Marker::None;  // waits for the first block of its item
    int number_ = 0;
    uint32_t task_ = 0;
    size_t body_ = 0;               // where the Markdown begins, below the settings
    float sign_ = 0;
    bool head_ = false;
    size_t column_ = 0;
    bool beyond_ = false;           // in a cell that is left out
    std::unordered_map<std::wstring, int> names_;  // of the headings, and the last number each was given
    int bold_ = 0, italic_ = 0, mono_ = 0, strike_ = 0, small_ = 0;
    std::vector<int> openLinks_;
    int pictureDepth_ = 0;
    Picture picture_;
    bool verbatim_ = false, fenced_ = false;  // the text of code and HTML blocks is collected first
    std::string raw_, tags_;
    std::wstring language_;
    int rawLines_ = 0;
    int htmlLine_ = -1;             // of the tag at hand, while an HTML block is taken apart
};

}  // namespace

bool Block::looksLike(const Block& o) const {
    return kind == o.kind && heading == o.heading && first == o.first && last == o.last && title == o.title && marker == o.marker &&
           tone == o.tone && indent == o.indent && sign == o.sign && gap == o.gap && number == o.number && (table < 0) == (o.table < 0) && bars == o.bars && goesOn == o.goesOn &&
           pieces == o.pieces;
}

Doc parseMarkdown(std::string_view source) { return Builder(source).build(); }

std::vector<Heading> headingsOf(const Doc& doc) {
    std::vector<Heading> all;
    for (const Block& b : doc.blocks) {
        if (!b.heading || b.goesOn) continue;
        Heading h{shortened(b.pieces[0].text, 300), b.heading, b.line};
        for (wchar_t& c : h.text) if (c < L' ' || c == 0xFFFC) c = L' ';
        all.push_back(std::move(h));
    }
    return all;
}

std::vector<Heading> readHeadings(std::string_view source) { return headingsOf(Builder(source, true).build()); }
