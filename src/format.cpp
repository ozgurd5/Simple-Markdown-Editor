#include "format.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

namespace {

bool isBlank(char c) { return c == ' ' || c == '\t'; }
bool isEnd(char c) { return c == '\n' || c == '\r'; }
bool isWord(char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c & 0x80); }

// What stands before the text of a line.
struct Lead {
    size_t quote = 0;      // length of the > signs and the blanks around them
    size_t sign = 0;       // where the sign of a list item ends, 0 when there is none
    size_t number = 0;     // how many digits it has
    size_t all = 0;        // where the text starts
    bool task = false;
};

Lead leadOf(std::string_view line) {
    Lead l;
    size_t i = 0;
    auto blanks = [&] { while (i < line.size() && isBlank(line[i])) ++i; };
    blanks();
    while (i < line.size() && line[i] == '>') {
        ++i;
        blanks();
        l.quote = i;
    }
    l.all = l.quote;
    size_t n = i;
    if (n < line.size() && (line[n] == '-' || line[n] == '*' || line[n] == '+')) {
        if (line[n] != '+' && line.find_first_not_of(std::string{line[n], ' ', '\t'}, n) == line.npos && std::count(line.begin() + ptrdiff_t(n), line.end(), line[n]) >= 3)
            return l;  // a rule
        ++n;
    } else {
        while (n < line.size() && n - i < 9 && line[n] >= '0' && line[n] <= '9') ++n;
        l.number = n - i;
        if (!l.number || n == line.size() || (line[n] != '.' && line[n] != ')')) return l.number = 0, l;
        ++n;
    }
    if (n == line.size() || !isBlank(line[n])) return l.number = 0, l;
    l.sign = i = n;
    blanks();
    if (line.size() - i >= 3 && line[i] == '[' && (line[i + 1] == ' ' || line[i + 1] == 'x' || line[i + 1] == 'X') && line[i + 2] == ']' &&
        (line.size() - i == 3 || isBlank(line[i + 3]))) {
        l.task = true;
        i += 3;
        blanks();
    }
    l.all = i;
    return l;
}

bool holds(size_t stars, size_t wanted) { return wanted == 2 ? stars >= 2 : stars == 1 || stars >= 3; }

size_t starsBefore(std::string_view s, size_t at) {
    size_t n = 0;
    while (n < at && s[at - 1 - n] == '*') ++n;
    return n;
}
size_t starsAfter(std::string_view s, size_t at) {
    size_t n = 0;
    while (at + n < s.size() && s[at + n] == '*') ++n;
    return n;
}
size_t starsAround(std::string_view s) {
    const size_t n = std::min(starsAfter(s, 0), starsBefore(s, s.size()));
    return n * 2 < s.size() ? n : 0;
}

}  // namespace

TextEdit toggleStars(std::string_view text, size_t from, size_t to, size_t stars) {
    const std::string mark(stars, '*');
    const size_t caret = from;
    while (from < to && (isBlank(text[from]) || isEnd(text[from]))) ++from;
    while (to > from && (isBlank(text[to - 1]) || isEnd(text[to - 1]))) --to;
    const bool chosen = from < to;
    if (!chosen) {
        from = to = caret;
        while (from > 0 && isWord(text[from - 1])) --from;
        while (to < text.size() && isWord(text[to])) ++to;
    }
    const std::string_view body = text.substr(from, to - from);
    // Over several lines each has marks of its own: they do not reach over the end of a paragraph or an item.
    if (body.find_first_of("\r\n") != body.npos) {
        struct Part { size_t from, to; };
        std::vector<Part> parts;
        for (size_t at = 0; at < body.size();) {
            const size_t end = std::min(body.find_first_of("\r\n", at), body.size());
            const std::string_view line = body.substr(at, end - at);
            size_t a = at + leadOf(line).all, b = end;
            while (a < b && body[a] == '#') ++a;
            while (a < b && isBlank(body[a])) ++a;
            while (b > a && isBlank(body[b - 1])) --b;
            if (a < b) parts.push_back({a, b});
            at = end + 1;
        }
        const bool all = std::all_of(parts.begin(), parts.end(), [&](const Part& p) { return holds(starsAround(body.substr(p.from, p.to - p.from)), stars); });
        std::string put;
        size_t done = 0;
        for (const Part& p : parts) {
            const std::string_view line = body.substr(p.from, p.to - p.from);
            put += body.substr(done, p.from - done);
            if (all) put += line.substr(stars, line.size() - 2 * stars);
            else if (holds(starsAround(line), stars)) put += line;
            else put.append(mark).append(line).append(mark);
            done = p.to;
        }
        put += body.substr(done);
        const size_t size = put.size();
        return {from, to, std::move(put), from, from + size};
    }
    const size_t around = std::min(starsBefore(text, from), starsAfter(text, to));
    if (holds(around, stars)) {
        const size_t a = from - stars, inside = chosen ? 0 : caret - from;
        return {a, to + stars, std::string(body), a + inside, chosen ? a + body.size() : a + inside};
    }
    if (holds(starsAround(body), stars)) return {from, to, std::string(body.substr(stars, body.size() - 2 * stars)), from, to - 2 * stars};
    const size_t a = from + stars, inside = chosen ? 0 : caret - from;
    return {from, to, mark + std::string(body) + mark, a + inside, chosen ? a + body.size() : a + inside};
}

TextEdit makeLink(std::string_view text, size_t from, size_t to) {
    if (from == to) {
        while (from > 0 && isWord(text[from - 1])) --from;
        while (to < text.size() && isWord(text[to])) ++to;
    }
    while (from < to && (isBlank(text[from]) || isEnd(text[from]))) ++from;
    while (to > from && (isBlank(text[to - 1]) || isEnd(text[to - 1]))) --to;
    const std::string body(text.substr(from, to - from));
    const bool address = body.find_first_of(" \t\r\n") == body.npos && (body.starts_with("http://") || body.starts_with("https://") || body.starts_with("www."));
    // The caret goes to the part that is still missing.
    const size_t caret = address || body.empty() ? from + 1 : from + body.size() + 3;
    return {from, to, address ? "[](" + body + ")" : "[" + body + "]()", caret, caret};
}

std::optional<TextEdit> continueList(std::string_view text, size_t caret, std::string_view lineEnd) {
    size_t start = caret, end = caret;
    while (start > 0 && !isEnd(text[start - 1])) --start;
    while (end < text.size() && !isEnd(text[end])) ++end;
    const std::string_view line = text.substr(start, end - start);
    const Lead l = leadOf(line);
    if (!l.all || caret - start < l.all) return std::nullopt;
    if (line.find_first_not_of(" \t", l.all) == line.npos) {
        // Nothing was written into this one: the list ends, a quote around it goes on.
        const size_t keep = l.sign ? l.quote : 0;
        return TextEdit{start + keep, end, "", start + keep, start + keep};
    }
    std::string next(line.substr(0, l.sign ? l.sign : l.all));
    if (l.number) {
        const size_t digits = l.sign - 1 - l.number;
        next = std::string(line.substr(0, digits)) + std::to_string(std::atoi(std::string(line.substr(digits, l.number)).c_str()) + 1) + line[l.sign - 1];
    }
    if (l.sign) {
        size_t blanks = 0;
        while (l.sign + blanks < line.size() && isBlank(line[l.sign + blanks])) ++blanks;
        next += blanks <= 4 ? line.substr(l.sign, blanks) : " ";
        if (l.task) next += "[ ] ";
    }
    size_t from = caret;
    while (from > start + l.all && isBlank(text[from - 1])) --from;
    size_t to = caret;
    while (to < end && isBlank(text[to])) ++to;
    const std::string put = std::string(lineEnd) + next;
    return TextEdit{from, to, put, from + put.size(), from + put.size()};
}
