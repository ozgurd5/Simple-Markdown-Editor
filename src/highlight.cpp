#include "highlight.h"

#include <algorithm>
#include <cstring>

namespace {

constexpr size_t kColored = 10'000;  // of a line: looking for the ends of marks takes ever longer in one without end

bool isBlank(char c) { return c == ' ' || c == '\t'; }
bool isWord(char c) { return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c & 0x80); }

void inlines(std::string_view s, size_t i, char* st) {
    auto paint = [&](size_t a, size_t b, char style) { std::memset(st + a, style, b - a); };
    while (i < s.size()) {
        const char c = s[i];
        if (c == '\\') { i += 2; continue; }
        if (c == '`') {
            size_t n = i;
            while (n < s.size() && s[n] == '`') ++n;
            const size_t count = n - i;
            size_t end = n;
            for (;;) {
                end = s.find('`', end);
                if (end == s.npos) break;
                size_t after = end;
                while (after < s.size() && s[after] == '`') ++after;
                if (after - end == count) { end = after; break; }
                end = after;
            }
            if (end == s.npos) { i = n; continue; }
            paint(i, end, StyleCode);
            i = end;
            continue;
        }
        if (c == '*' || c == '_') {
            size_t n = i;
            while (n < s.size() && s[n] == c && n - i < 3) ++n;
            const std::string_view mark = s.substr(i, n - i);
            const bool opens = n < s.size() && !isBlank(s[n]) && (c == '*' || i == 0 || !isWord(s[i - 1]));
            size_t end = opens ? s.find(mark, n) : s.npos;
            while (end != s.npos && (isBlank(s[end - 1]) || (c == '_' && end + mark.size() < s.size() && isWord(s[end + mark.size()]))))
                end = s.find(mark, end + 1);
            if (end == s.npos) { i = n; continue; }
            paint(i, end + mark.size(), mark.size() > 1 ? StyleBold : StyleItalic);
            i = end + mark.size();
            continue;
        }
        if (c == '[') {
            const size_t close = s.find(']', i);
            if (close != s.npos && close + 1 < s.size() && (s[close + 1] == '(' || s[close + 1] == '[')) {
                const size_t end = s.find(s[close + 1] == '(' ? ')' : ']', close + 2);
                if (end != s.npos) {
                    paint(i > 0 && s[i - 1] == '!' ? i - 1 : i, end + 1, StyleLink);
                    i = end + 1;
                    continue;
                }
            }
        }
        if (c == 'h' && (s.substr(i, 7) == "http://" || s.substr(i, 8) == "https://") && (i == 0 || !isWord(s[i - 1]))) {
            const size_t end = std::min(s.find_first_of(" \t<>)\"", i), s.size());
            paint(i, end, StyleLink);
            i = end;
            continue;
        }
        ++i;
    }
}

}  // namespace

int highlightLine(std::string_view s, int state, char* st) {
    std::memset(st, StyleText, s.size());
    size_t i = 0;
    while (i < s.size() && isBlank(s[i])) ++i;

    // A fence opens with three or more signs and closes with at least as many of the same.
    size_t n = i;
    if (i < s.size() && (s[i] == '`' || s[i] == '~'))
        while (n < s.size() && s[n] == s[i]) ++n;
    const int count = int(std::min<size_t>(n - i, 100));
    if (state) {
        const bool closes = count >= (state & 0xff) && s[i] == char(state >> 8) && s.find_first_not_of(" \t", n) == s.npos;
        std::memset(st, closes ? StyleMark : StyleCode, s.size());
        return closes ? 0 : state;
    }
    if (count >= 3 && (s[i] == '~' || s.find('`', n) == s.npos)) {
        std::memset(st, StyleMark, s.size());
        return int(s[i]) << 8 | count;
    }

    while (i < s.size() && s[i] == '>') {
        st[i++] = StyleMark;
        while (i < s.size() && isBlank(s[i])) ++i;
    }
    if (i == s.size()) return 0;
    if (s[i] == '#') {
        n = i;
        while (n < s.size() && s[n] == '#') ++n;
        if (n - i <= 6 && (n == s.size() || isBlank(s[n]))) {
            std::memset(st + i, StyleHeading, s.size() - i);
            return 0;
        }
    }
    if (std::strchr("-*_=", s[i])) {  // a rule, or the line under a heading
        size_t signs = 0;
        for (n = i; n < s.size() && (s[n] == s[i] || isBlank(s[n])); ++n) signs += s[n] == s[i];
        if (n == s.size() && signs >= (s[i] == '=' ? 1u : 3u)) {
            std::memset(st + i, StyleMark, s.size() - i);
            return 0;
        }
    }
    // The sign or number of a list item, and its box.
    n = i;
    if (std::strchr("-*+", s[i])) ++n;
    else {
        while (n < s.size() && n - i < 9 && s[n] >= '0' && s[n] <= '9') ++n;
        n = n > i && n < s.size() && (s[n] == '.' || s[n] == ')') ? n + 1 : i;
    }
    if (n > i && n < s.size() && isBlank(s[n])) {
        std::memset(st + i, StyleMark, n - i);
        i = n + 1;
        if (s.size() - i >= 3 && s[i] == '[' && std::strchr(" xX", s[i + 1]) && s[i + 2] == ']') {
            std::memset(st + i, StyleMark, 3);
            i += 3;
        }
    }
    inlines(s.substr(0, kColored), i, st);
    return 0;
}
