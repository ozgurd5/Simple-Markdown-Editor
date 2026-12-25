#include "search.h"

#include <windows.h>

namespace {

// Each unit of UTF-16 in lower case.
const wchar_t* folded() {
    static std::wstring table;
    if (table.empty()) {
        std::wstring all(65536, 0);
        for (size_t i = 0; i < all.size(); ++i) all[i] = i >= 0xD800 && i < 0xE000 ? L' ' : wchar_t(i);
        table.resize(all.size());
        LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, all.data(), int(all.size()), table.data(), int(table.size()), nullptr, nullptr, 0);
        for (size_t i = 0xD800; i < 0xE000; ++i) table[i] = wchar_t(i);
        table[0x130] = table[0x131] = L'i';
    }
    return table.data();
}

std::wstring fold(std::wstring_view s) {
    std::wstring f(s);
    const wchar_t* const table = folded();
    for (wchar_t& c : f) c = table[c];
    return f;
}

}  // namespace

std::vector<Match> findAll(std::wstring_view text, std::wstring_view wanted) {
    std::vector<Match> found;
    if (wanted.empty() || text.size() < wanted.size()) return found;
    const std::wstring a = fold(text), b = fold(wanted);
    for (size_t at = a.find(b); at != std::wstring::npos; at = a.find(b, at + b.size())) found.push_back({at, b.size()});
    return found;
}

std::vector<Match> findAll(std::string_view utf8, std::wstring_view wanted) {
    if (wanted.empty() || utf8.empty()) return {};
    std::wstring wide(utf8.size(), 0);
    wide.resize(size_t(MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), wide.data(), int(wide.size()))));
    std::vector<Match> found = findAll(std::wstring_view(wide), wanted);
    // From UTF-16 positions to bytes, in one walk through the text.
    size_t unit = 0, byte = 0;
    auto advance = [&](size_t to) {
        for (; unit < to; ++unit) {
            const wchar_t c = wide[unit];
            byte += c < 0x80 ? 1 : c < 0x800 ? 2 : c >= 0xD800 && c < 0xE000 ? 2 : 3;  // a surrogate is half of four bytes
        }
        return byte;
    };
    for (Match& m : found) {
        const size_t end = m.start + m.size;
        m.start = advance(m.start);
        m.size = advance(end) - m.start;
    }
    return found;
}
