#include "settings.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "document.h"

namespace {

std::string trimmed(const std::string& s) {
    const char* const blank = " \t\r";
    const size_t a = s.find_first_not_of(blank);
    return a == std::string::npos ? "" : s.substr(a, s.find_last_not_of(blank) - a + 1);
}

template <size_t N> int choice(const std::string& s, const char* const (&names)[N], int otherwise) {
    for (size_t i = 0; i < N; ++i)
        if (s == names[i]) return int(i);
    return otherwise;
}

constexpr const char* kMode[] = {"write", "split", "preview"};
constexpr const char* kYesNo[] = {"no", "yes"};

// Another program that has the file open, such as a virus scanner or a backup, is out of the way again in a moment. One load or save
// waits this long for it, all in all.
uint64_t patience() { return GetTickCount64() + 300; }

// Whether to try again after this error. That a file is read-only does not pass.
bool passes(DWORD why, const std::wstring& path, uint64_t until) {
    if (why != ERROR_SHARING_VIOLATION && why != ERROR_LOCK_VIOLATION && why != ERROR_ACCESS_DENIED) return false;
    const DWORD is = GetFileAttributesW(path.c_str());
    if ((is != INVALID_FILE_ATTRIBUTES && (is & FILE_ATTRIBUTE_READONLY)) || GetTickCount64() >= until) return false;
    Sleep(10);
    return true;
}

DWORD readWhole(const std::wstring& path, std::string& text) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return GetLastError();
    DWORD why = ERROR_SUCCESS, got = 0;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size)) why = GetLastError();
    else if (size.QuadPart > 1024 * 1024) why = ERROR_FILE_TOO_LARGE;
    else {
        text.resize(size_t(size.QuadPart));
        if (!ReadFile(file, text.data(), DWORD(text.size()), &got, nullptr)) why = GetLastError();
        else if (got != text.size()) why = ERROR_HANDLE_EOF;
    }
    CloseHandle(file);
    return why;
}

}  // namespace

std::wstring SettingsFile::usualPath() {
    wchar_t folder[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"APPDATA", folder, MAX_PATH);
    return n > 0 && n < MAX_PATH ? std::wstring(folder) + L"\\Simple Markdown Editor\\settings.ini" : std::wstring();
}

SettingsFile::Lines SettingsFile::toLines(const Settings& s) {
    Lines l;
    l["mode"] = kMode[int(s.mode)];
    l["split_percent"] = std::to_string(s.split);
    l["zoom"] = std::to_string(s.zoom);
    l["headings"] = kYesNo[s.headings];
    std::string place;
    for (const int v : s.place) place += (place.empty() ? "" : " ") + std::to_string(v);
    l["last_place"] = place;
    l["last_maximized"] = kYesNo[s.maximized];
    return l;
}

Settings SettingsFile::fromLines(const Lines& lines) {
    Settings s;
    auto with = [&](const char* name, auto use) {
        if (const auto i = lines.find(name); i != lines.end()) use(i->second);
    };
    auto whole = [&](const char* name, int& v, int low, int high) {
        with(name, [&](const std::string& t) {
            char* end = nullptr;
            const long n = std::strtol(t.c_str(), &end, 10);
            if (end != t.c_str() && !*end) v = int(std::clamp(n, long(low), long(high)));
        });
    };
    with("mode", [&](const std::string& t) { s.mode = Mode(choice(t, kMode, int(s.mode))); });
    whole("split_percent", s.split, 10, 90);
    whole("zoom", s.zoom, kMinZoom, kMaxZoom);
    with("headings", [&](const std::string& t) { s.headings = choice(t, kYesNo, s.headings) != 0; });
    with("last_place", [&](const std::string& t) {
        std::array<int, 4> p{};
        if (sscanf_s(t.c_str(), "%d %d %d %d", &p[0], &p[1], &p[2], &p[3]) == 4 && p[2] > 0 && p[3] > 0 && p[2] < 32768 && p[3] < 32768)
            s.place = p;
    });
    with("last_maximized", [&](const std::string& t) { s.maximized = choice(t, kYesNo, s.maximized) != 0; });
    return s;
}

std::optional<SettingsFile::Lines> SettingsFile::read(uint64_t until) const {
    Lines lines;
    if (path_.empty()) return lines;
    std::string text;
    DWORD why;
    while ((why = readWhole(path_, text)) != ERROR_SUCCESS && passes(why, path_, until)) {}
    if (why == ERROR_FILE_NOT_FOUND || why == ERROR_PATH_NOT_FOUND) return lines;
    if (why != ERROR_SUCCESS || text.find('\0') != std::string::npos) return std::nullopt;  // a zero byte: UTF-16, or no text at all
    if (text.starts_with("\xEF\xBB\xBF")) text.erase(0, 3);  // Notepad and PowerShell may put this mark before the first line
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const size_t equals = line.find('=');
        if (equals == std::string::npos) continue;
        const std::string name = trimmed(line.substr(0, equals));
        if (!name.empty()) lines[name] = trimmed(line.substr(equals + 1));
    }
    return lines;
}

Settings SettingsFile::load() {
    const Settings s = fromLines(read(patience()).value_or(Lines{}));
    known_ = toLines(s);
    return s;
}

bool SettingsFile::save(const Settings& settings) {
    const Lines mine = toLines(settings);
    if (mine == known_ && waiting_.empty() && !cleared_) return true;
    if (path_.empty()) return false;
    const uint64_t until = patience();
    std::optional<Lines> there = read(until);
    if (!there) return false;
    Lines& lines = *there;  // those of another window, or of a newer version, stay
    for (const auto& [name, value] : mine)
        if (const auto i = known_.find(name); i == known_.end() || i->second != value || !lines.count(name)) lines[name] = value;
    if (cleared_ || !waiting_.empty()) putRecent(lines, withWaiting(recentIn(lines)));
    if (!write(lines, until)) return false;
    waiting_.clear();
    cleared_ = false;
    known_ = mine;
    return true;
}

bool SettingsFile::write(const Lines& lines, uint64_t until) const {
    if (path_.empty()) return false;
    std::string text;
    for (const auto& [name, value] : lines) text += name + " = " + value + "\r\n";

    CreateDirectoryW(path_.substr(0, path_.find_last_of(L'\\')).c_str(), nullptr);
    // Written beside it and moved over it: a crash or a full disk never leaves half a file.
    const std::wstring fresh = path_ + L"." + std::to_wstring(GetCurrentProcessId());
    const HANDLE file = CreateFileW(fresh.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool whole = WriteFile(file, text.data(), DWORD(text.size()), &written, nullptr) && written == text.size();
    CloseHandle(file);
    bool moved = false;
    while (whole && !(moved = MoveFileExW(fresh.c_str(), path_.c_str(), MOVEFILE_REPLACE_EXISTING)) && passes(GetLastError(), path_, until)) {}
    if (!moved) DeleteFileW(fresh.c_str());
    return moved;
}

std::vector<std::wstring> SettingsFile::recentIn(const Lines& lines) {
    std::vector<std::wstring> files;
    for (size_t i = 1; i <= kRecentFiles; ++i)
        if (const auto l = lines.find("recent_" + std::to_string(i)); l != lines.end() && !l->second.empty()) files.push_back(widen(l->second));
    return files;
}

std::vector<std::wstring> SettingsFile::withWaiting(std::vector<std::wstring> files) const {
    if (cleared_) files.clear();
    for (const std::wstring& path : waiting_) {
        std::erase_if(files, [&](const std::wstring& f) { return sameFile(f, path); });
        files.insert(files.begin(), path);
    }
    if (files.size() > kRecentFiles) files.resize(kRecentFiles);
    return files;
}

void SettingsFile::putRecent(Lines& lines, const std::vector<std::wstring>& files) {
    for (size_t i = 1; i <= kRecentFiles; ++i) {
        const std::string name = "recent_" + std::to_string(i);
        if (i <= files.size()) lines[name] = narrow(files[i - 1]);
        else lines.erase(name);
    }
}

std::vector<std::wstring> SettingsFile::recent() const { return withWaiting(recentIn(read(patience()).value_or(Lines{}))); }

void SettingsFile::addRecent(const std::wstring& path) {
    waiting_.push_back(path);
    changeRecent([](auto&) {});
}

void SettingsFile::dropRecent(const std::wstring& path) {
    const auto same = [&](const std::wstring& f) { return sameFile(f, path); };
    std::erase_if(waiting_, same);
    changeRecent([&](auto& files) { std::erase_if(files, same); });
}

void SettingsFile::clearRecent() {
    waiting_.clear();
    cleared_ = true;
    changeRecent([](auto&) {});
}

void SettingsFile::changeRecent(const std::function<void(std::vector<std::wstring>&)>& change) {
    const uint64_t until = patience();
    std::optional<Lines> lines = read(until);
    if (!lines) return;
    const std::vector<std::wstring> before = recentIn(*lines);
    std::vector<std::wstring> files = before;
    change(files);
    files = withWaiting(std::move(files));
    if (files != before) {
        putRecent(*lines, files);
        if (!write(*lines, until)) return;  // what waits is written with the next save
    }
    waiting_.clear();
    cleared_ = false;
}
