#include "code.h"

#include <algorithm>
#include <cwchar>
#include <string>
#include <unordered_set>

namespace {

constexpr size_t kMost = 1'000'000;  // letters in one block; a longer one stays plain

enum Trait : unsigned {
    NoCase = 1,         // keywords in any case
    NoEscapes = 2,      // a backslash in a string is a backslash
    Triple = 4,         // """ and ''' over several lines
    LongQuotes = 8,     // every string can go on over several lines
    Backticks = 16,     // `...` over several lines
    Variables = 32,     // $name
    Types = 64,         // a name with a capital letter is a type
    Dashes = 128,       // names can hold a -
    Settings = 256,     // name = value or name: value
    Json = 512, Tags = 1024, Css = 2048, Diff = 4096,
    Lifetimes = 8192,   // 'a without an end is no string
};

struct Language {
    const wchar_t* names;
    const wchar_t* keywords;
    const wchar_t* types;
    const wchar_t* line;        // what starts a comment to the end of the line, one or two of them
    const wchar_t* open;        // and one that has an end
    const wchar_t* close;
    const wchar_t* quotes;
    unsigned traits;
};

#define C_WORDS L"break case char const continue default do double else enum extern float for goto if int long return short signed sizeof static struct switch typedef union unsigned void volatile while "
#define JS_WORDS L"async await break case catch class const continue debugger default delete do else export extends finally for from function get if import in instanceof let new of return set static super switch this throw try typeof var void while with yield "

const Language kLanguages[] = {
    {L"c h cpp c++ cc cxx hpp hxx arduino ino objc objective-c m glsl hlsl cuda",
     C_WORDS L"alignas alignof auto bool catch class co_await co_return co_yield concept const_cast consteval constexpr constinit decltype delete dynamic_cast explicit final friend inline mutable namespace new noexcept operator override private protected public reinterpret_cast requires static_assert static_cast template this thread_local throw try typeid typename using virtual "
     L"#include #define #undef #if #ifdef #ifndef #else #elif #endif #pragma #error #import",
     L"true false nullptr NULL size_t int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t wchar_t", L"//", L"/*", L"*/", L"\"'", 0},
    {L"cs csharp c#",
     L"abstract as async await base bool break byte case catch char checked class const continue decimal default delegate do double else enum event explicit extern finally fixed float for foreach get goto if implicit in init int interface internal is lock long namespace new object operator out override params partial private protected public readonly record ref required return sbyte sealed set short sizeof stackalloc static string struct switch this throw try typeof uint ulong unchecked unsafe ushort using value var virtual void volatile when where while yield "
     L"#if #else #elif #endif #region #endregion #define #nullable #pragma",
     L"true false null", L"//", L"/*", L"*/", L"\"'", Types},
    {L"java kotlin kt kts scala groovy gradle dart",
     L"abstract actual annotation as assert async await boolean break by byte case catch char class companion const continue crossinline data def default do double else enum expect extends external final finally float for fun if implements import in infix init inline instanceof int interface internal is late lateinit lazy long match mixin native new object open operator out override package private protected public record reified required return sealed short static super suspend switch synchronized this throw throws trait transient try typealias val var vararg void volatile when where while with yield",
     L"true false null", L"//", L"/*", L"*/", L"\"'", Types | Triple},
    {L"js javascript jsx mjs cjs ts typescript tsx vue svelte",
     JS_WORDS L"abstract any as asserts bigint boolean declare enum implements infer interface is keyof module namespace never number object private protected public readonly satisfies string symbol type unique unknown",
     L"true false null undefined NaN Infinity", L"//", L"/*", L"*/", L"\"'", Types | Backticks},
    {L"json jsonc json5 geojson", L"true false null", L"", L"//", L"/*", L"*/", L"\"", Json},
    {L"py python python3 py3 ipython gdscript gd",
     L"and as assert async await break case class class_name continue def del elif else enum except extends finally for from func global if import in is lambda match nonlocal not onready or pass raise return signal static try var while with yield",
     L"True False None self cls true false null", L"#", nullptr, nullptr, L"\"'", Triple | Types},
    {L"sh bash shell zsh console shellscript dockerfile docker makefile make fish",
     L"alias break case cd continue declare do done echo elif else esac eval exec exit export fi for function if in local printf read readonly return select set shift source sudo then trap unset until while "
     L"FROM RUN CMD COPY ADD ENTRYPOINT ENV EXPOSE WORKDIR ARG LABEL VOLUME USER SHELL HEALTHCHECK AS",
     L"true false", L"#", nullptr, nullptr, L"\"'", Variables | LongQuotes | Dashes},
    {L"ps powershell ps1 pwsh",
     L"begin break catch class continue data do dynamicparam else elseif end enum exit filter finally for foreach function if in param process return switch throw trap try until using while",
     L"$true $false $null -eq -ne -gt -ge -lt -le -like -notlike -match -notmatch -contains -in -and -or -not -replace -split -join -is", L"#", L"<#", L"#>", L"\"'",
     Variables | NoCase | NoEscapes | Dashes},
    {L"bat cmd batch",
     L"call cd cls copy defined del do echo else endlocal errorlevel exist exit for goto if in mkdir move not pause popd pushd rd ren set setlocal shift start title type", L"on off nul",
     L"rem ", nullptr, nullptr, L"\"", NoCase | NoEscapes},
    {L"go golang",
     L"break case chan const continue default defer else fallthrough for func go goto if import interface map package range return select struct switch type var",
     L"true false nil iota any bool byte complex64 complex128 error float32 float64 int int8 int16 int32 int64 rune string uint uint8 uint16 uint32 uint64 uintptr", L"//", L"/*", L"*/", L"\"'", Backticks},
    {L"rs rust",
     L"as async await break const continue crate dyn else enum extern fn for if impl in let loop macro_rules match mod move mut pub ref return self static struct super trait type unsafe use where while",
     L"true false Self bool char f32 f64 i8 i16 i32 i64 i128 isize str u8 u16 u32 u64 u128 usize", L"//", L"/*", L"*/", L"\"'", Types | Lifetimes},
    {L"swift",
     L"actor as associatedtype async await break case catch class continue default defer deinit do else enum extension fallthrough fileprivate final for func get guard if import in init inout internal is lazy let mutating nonisolated open operator override private protocol public repeat required rethrows return set some static struct subscript super switch throw throws try typealias unowned var weak where while",
     L"true false nil self Self", L"//", L"/*", L"*/", L"\"", Types | Triple},
    {L"php",
     L"abstract and array as break callable case catch class clone const continue declare default do echo else elseif empty enum extends final finally fn for foreach function global goto if implements include include_once instanceof interface isset list match namespace new or print private protected public readonly require require_once return static switch throw trait try unset use var while xor yield",
     L"true false null", L"//", L"/*", L"*/", L"\"'", Variables | Types | LongQuotes},
    {L"rb ruby",
     L"alias and attr_accessor attr_reader attr_writer begin break case class def do else elsif end ensure extend for if in include loop module next not or private protected public raise redo require require_relative rescue retry return super then undef unless until when while yield",
     L"true false nil self", L"#", nullptr, nullptr, L"\"'", Types | Variables},
    {L"lua", L"and break do else elseif end for function goto if in local not or repeat return then until while", L"true false nil self", L"--", L"--[[", L"]]", L"\"'", 0},
    {L"sql mysql postgres postgresql pgsql plsql tsql sqlite",
     L"add all alter and any as asc auto_increment begin between by cascade case check column commit constraint create cross database default delete desc distinct drop else end exists explain foreign from full function group having if in index inner insert intersect into is join key left like limit not null offset on or order outer over partition primary procedure references replace returning right rollback select set table then transaction trigger truncate union unique update using values view when where with",
     L"true false bigint blob boolean char date datetime decimal double float int integer json jsonb numeric real serial smallint text time timestamp uuid varchar count sum avg min max", L"--", L"/*", L"*/", L"'\"",
     NoCase | NoEscapes},
    {L"r", L"break else for function if in library next repeat require return while", L"TRUE FALSE NULL NA NaN Inf", L"#", nullptr, nullptr, L"\"'", 0},
    {L"cmake", L"add_compile_definitions add_compile_options add_custom_command add_custom_target add_executable add_library add_subdirectory cmake_minimum_required else elseif endforeach endfunction endif endmacro file find_package foreach function if include install list macro message option project return set target_compile_options target_include_directories target_link_libraries",
     L"ON OFF TRUE FALSE PUBLIC PRIVATE INTERFACE REQUIRED", L"#", nullptr, nullptr, L"\"", NoCase | LongQuotes},
    {L"yaml yml", L"true false null yes no", L"", L"#", nullptr, nullptr, L"\"'", Settings},
    {L"toml ini cfg conf properties env dotenv editorconfig gitconfig", L"true false yes no", L"", L"#", nullptr, nullptr, L"\"'", Settings | NoEscapes},
    {L"html xml xhtml svg xaml htm plist csproj markup", L"", L"", nullptr, L"<!--", L"-->", L"\"'", Tags},
    {L"css scss less sass", L"", L"", nullptr, L"/*", L"*/", L"\"'", Css | Dashes},
    {L"diff patch", L"", L"", nullptr, nullptr, nullptr, L"", Diff},
};

bool isDigit(wchar_t c) { return c >= L'0' && c <= L'9'; }
bool isUpper(wchar_t c) { return c >= L'A' && c <= L'Z'; }
bool isLower(wchar_t c) { return c >= L'a' && c <= L'z'; }
bool isWord(wchar_t c) { return isDigit(c) || isUpper(c) || isLower(c) || c == L'_' || c > 0x7f; }
bool isBlank(wchar_t c) { return c == L' ' || c == L'\t'; }

std::wstring lower(std::wstring_view s) {
    std::wstring l(s);
    for (wchar_t& c : l) if (isUpper(c)) c = wchar_t(c | 0x20);
    return l;
}

struct Words {
    std::unordered_set<std::wstring_view> keywords, types;
};
void split(const wchar_t* all, std::unordered_set<std::wstring_view>& words) {
    for (std::wstring_view s = all; !s.empty();) {
        const size_t end = std::min(s.find(L' '), s.size());
        if (end) words.insert(s.substr(0, end));
        s.remove_prefix(std::min(end + 1, s.size()));
    }
}
const Words& wordsOf(const Language& l) {
    static Words known[std::size(kLanguages)];
    Words& w = known[&l - kLanguages];
    if (w.keywords.empty() && *l.keywords) split(l.keywords, w.keywords), split(l.types, w.types);
    return w;
}

class Painter {
public:
    Painter(std::wstring_view code, const Language& language) : s_(code), l_(language), words_(wordsOf(language)) {}

    std::vector<InkRun> paint() {
        if (is(Diff)) diff();
        else while (i_ < s_.size()) step();
        return std::move(runs_);
    }

private:
    bool is(Trait t) const { return (l_.traits & t) != 0; }
    bool at(const wchar_t* what) const { return what && s_.substr(i_).starts_with(what); }
    size_t lineEnd(size_t from) const { return std::min(s_.find(L'\n', from), s_.size()); }
    bool startsLine() const {
        size_t n = i_;
        while (n > 0 && isBlank(s_[n - 1])) --n;
        return n == 0 || s_[n - 1] == L'\n';
    }
    void put(size_t to, CodeInk ink) {
        to = std::min(to, s_.size());
        if (to > i_ && ink != CodeInk::None) {
            if (!runs_.empty() && runs_.back().ink == ink && runs_.back().start + runs_.back().size == i_) runs_.back().size += uint32_t(to - i_);
            else runs_.push_back({uint32_t(i_), uint32_t(to - i_), ink});
        }
        i_ = std::max(to, i_);
    }

    void diff() {
        while (i_ < s_.size()) {
            const size_t end = lineEnd(i_);
            const bool head = at(L"+++") || at(L"---") || at(L"diff ") || at(L"index ");
            put(end, head ? CodeInk::Comment : at(L"@@") ? CodeInk::Name : s_[i_] == L'+' ? CodeInk::Added : s_[i_] == L'-' ? CodeInk::Removed : CodeInk::None);
            i_ = end + 1;
        }
    }

    bool comment() {
        if (at(l_.open)) {
            const size_t end = s_.find(l_.close, i_ + wcslen(l_.open));
            put(end == s_.npos ? end : end + wcslen(l_.close), CodeInk::Comment);
            return true;
        }
        if (l_.line && s_[i_] == L'#' && l_.line[0] == L'#') {
            // $# and a#b are no comments.
            if (i_ > 0 && (isWord(s_[i_ - 1]) || wcschr(L"$&{\\", s_[i_ - 1]))) return false;
            put(lineEnd(i_), CodeInk::Comment);
            return true;
        }
        if (l_.line && l_.line[0] == L'r') {  // rem and :: in a batch file
            if (!(at(L"::") || lower(s_.substr(i_, 4)) == L"rem ") || !startsLine()) return false;
        } else if (!(at(l_.line) && l_.line[0] != L'#') && !(is(Settings) && is(NoEscapes) && s_[i_] == L';' && startsLine())) return false;
        put(lineEnd(i_), CodeInk::Comment);
        return true;
    }

    size_t stringEnd(size_t from, wchar_t quote, bool lines, bool escapes) const {
        for (size_t n = from; n < s_.size(); ++n) {
            if (s_[n] == L'\\' && escapes) ++n;
            else if (s_[n] == quote) return n + 1;
            else if (s_[n] == L'\n' && !lines) return n;
        }
        return s_.size();
    }

    bool string() {
        const wchar_t c = s_[i_];
        if (c == L'`' && is(Backticks)) return put(stringEnd(i_ + 1, c, true, true), CodeInk::String), true;
        if (!c || !wcschr(l_.quotes, c)) return false;
        const wchar_t three[] = {c, c, c, 0};
        if (is(Triple) && at(three)) {
            const size_t end = s_.find(three, i_ + 3);
            put(end == s_.npos ? end : end + 3, CodeInk::String);
            return true;
        }
        if (is(Lifetimes) && c == L'\'' && !(i_ + 2 < s_.size() && (s_[i_ + 1] == L'\\' || s_[i_ + 2] == L'\''))) return put(i_ + 1, CodeInk::None), true;
        size_t end = stringEnd(i_ + 1, c, is(LongQuotes), !is(NoEscapes));
        if (is(LongQuotes) && (end < i_ + 2 || s_[end - 1] != c)) end = stringEnd(i_ + 1, c, false, !is(NoEscapes));  // an apostrophe
        CodeInk ink = CodeInk::String;
        if (is(Json)) {
            size_t n = end;
            while (n < s_.size() && (isBlank(s_[n]) || s_[n] == L'\n')) ++n;
            if (n < s_.size() && s_[n] == L':') ink = CodeInk::Type;
        }
        put(end, ink);
        return true;
    }

    bool number() {
        if (!isDigit(s_[i_]) && !(s_[i_] == L'.' && i_ + 1 < s_.size() && isDigit(s_[i_ + 1]) && (i_ == 0 || !isWord(s_[i_ - 1])))) return false;
        size_t n = i_ + 1;
        while (n < s_.size() && (isDigit(s_[n]) || isUpper(s_[n]) || isLower(s_[n]) || s_[n] == L'_' || (s_[n] == L'.' && n + 1 < s_.size() && isDigit(s_[n + 1])) ||
                                 (s_[n] == L'\'' && n + 1 < s_.size() && isDigit(s_[n + 1]) && isDigit(s_[n - 1])) || ((s_[n] == L'-' || s_[n] == L'+') && (s_[n - 1] == L'e' || s_[n - 1] == L'E') && !at(L"0x")))) ++n;
        put(n, CodeInk::Number);
        return true;
    }

    // The name in front of a = or a : at the start of a line, and [parts].
    bool setting() {
        if (!is(Settings) || isBlank(s_[i_]) || s_[i_] == L'\n' || !startsLine()) return false;
        const size_t end = lineEnd(i_);
        if (s_[i_] == L'[' && is(NoEscapes)) return put(end, CodeInk::Keyword), true;
        while (at(L"- ")) put(i_ + 2, CodeInk::None);
        if (i_ >= s_.size()) return true;
        const wchar_t sign = is(NoEscapes) ? L'=' : L':';
        size_t n = i_;
        if (n < end && (s_[n] == L'"' || s_[n] == L'\'')) n = stringEnd(n + 1, s_[n], false, true);
        while (n < end && !(s_[n] == sign && (sign == L'=' || n + 1 >= end || isBlank(s_[n + 1])))) {
            if (s_[n] == L'"' || s_[n] == L'\'' || s_[n] == L'{' || s_[n] == L'#') return false;
            ++n;
        }
        if (n >= end || n == i_) return false;
        put(n, CodeInk::Type);
        return true;
    }

    void tag() {
        put(i_ + 1, CodeInk::None);
        size_t n = i_;
        while (n < s_.size() && (isWord(s_[n]) || wcschr(L"/!?:-.", s_[n]))) ++n;
        put(n, CodeInk::Keyword);
        while (i_ < s_.size() && s_[i_] != L'>') {
            if (s_[i_] == L'"' || s_[i_] == L'\'') put(stringEnd(i_ + 1, s_[i_], true, false), CodeInk::String);
            else if (isWord(s_[i_])) {
                n = i_;
                while (n < s_.size() && (isWord(s_[n]) || wcschr(L":-.", s_[n]))) ++n;
                put(n, CodeInk::Type);
            } else ++i_;
        }
    }

    void css() {
        const wchar_t c = s_[i_];
        size_t n = i_ + 1;
        while (n < s_.size() && (isWord(s_[n]) || s_[n] == L'-')) ++n;
        if (c == L'{') ++depth_;
        if (c == L'}') depth_ -= depth_ > 0;
        if (c == L'@') put(n, CodeInk::Keyword);
        else if (c == L'#' && depth_) put(n, CodeInk::Number);
        else if (c == L'$' || (c == L'-' && at(L"--"))) put(n, CodeInk::Type);
        else if (isWord(c)) {
            size_t after = n;
            while (after < s_.size() && isBlank(s_[after])) ++after;
            put(n, after < s_.size() && s_[after] == L'(' ? CodeInk::Name : !depth_ ? CodeInk::Keyword : after < s_.size() && s_[after] == L':' ? CodeInk::Type : CodeInk::None);
        } else ++i_;
    }

    void step() {
        if (comment()) return;
        const wchar_t c = s_[i_];
        if (is(Tags)) {
            if (c == L'<' && i_ + 1 < s_.size() && (isWord(s_[i_ + 1]) || wcschr(L"/!?", s_[i_ + 1])) && s_[i_ + 1]) tag();
            else ++i_;
            return;
        }
        if (setting() || string() || number()) return;
        if (is(Css)) return css();
        if (c == L'$' && is(Variables)) {
            size_t n = i_ + 1;
            if (n < s_.size() && s_[n] == L'{') n = std::min(s_.find(L'}', n), lineEnd(n)) + 1;
            else while (n < s_.size() && (isWord(s_[n]) || s_[n] == L':')) ++n;
            const std::wstring name = lower(s_.substr(i_, n - i_));
            put(n, words_.types.contains(name) ? CodeInk::Number : CodeInk::Type);
            return;
        }
        const bool sign = (c == L'#' || c == L'@' || (c == L'-' && is(Dashes) && (i_ == 0 || isBlank(s_[i_ - 1])))) && i_ + 1 < s_.size() && isWord(s_[i_ + 1]);
        if (!isWord(c) && !sign) {
            ++i_;
            return;
        }
        size_t n = i_ + 1;
        while (n < s_.size() && (isWord(s_[n]) || (s_[n] == L'-' && is(Dashes)))) ++n;
        std::wstring changed;
        std::wstring_view word = s_.substr(i_, n - i_);
        const bool capital = isUpper(c) && std::any_of(word.begin(), word.end(), isLower);
        if (is(NoCase)) word = changed = lower(word);
        const bool member = i_ > 0 && s_[i_ - 1] == L'.';
        if (!member && words_.keywords.contains(word)) put(n, CodeInk::Keyword);
        else if (!member && words_.types.contains(word)) put(n, CodeInk::Number);
        else if (c == L'@') put(n, CodeInk::Name);
        else if (c == L'-') put(n, CodeInk::Type);
        else if (n < s_.size() && (s_[n] == L'(' || (s_[n] == L'!' && is(Lifetimes)))) put(n, CodeInk::Name);
        else put(n, is(Types) && capital ? CodeInk::Type : CodeInk::None);
    }

    std::wstring_view s_;
    const Language& l_;
    const Words& words_;
    size_t i_ = 0;
    int depth_ = 0;
    std::vector<InkRun> runs_;
};

}  // namespace

std::vector<InkRun> colorCode(std::wstring_view code, std::wstring_view language) {
    // The first word names it: "js title=x", "cpp,linenos", "{.python}".
    const size_t start = language.find_first_not_of(L" \t{.");
    if (start == language.npos || code.size() > kMost) return {};
    language = language.substr(start);
    const std::wstring name = lower(language.substr(0, language.find_first_of(L" \t,{}:")));
    if (name.empty()) return {};
    for (const Language& l : kLanguages) {
        const std::wstring_view names = l.names;
        for (size_t at = names.find(name); at != names.npos; at = names.find(name, at + 1))
            if ((at == 0 || names[at - 1] == L' ') && (at + name.size() == names.size() || names[at + name.size()] == L' ')) return Painter(code, l).paint();
    }
    return {};
}
