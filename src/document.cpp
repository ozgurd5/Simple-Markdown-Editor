#include "document.h"

#include <algorithm>

namespace {

constexpr uint64_t kLargest = 64ull << 20;

uint64_t hashOf(const std::string& s) {
    uint64_t h = 14695981039346656037ull;
    for (const char c : s) h = (h ^ uint8_t(c)) * 1099511628211ull;
    return h;
}

bool toWide(UINT page, DWORD flags, const char* s, size_t size, std::wstring& out) {
    out.clear();
    if (!size) return true;
    const int n = MultiByteToWideChar(page, flags, s, int(size), nullptr, 0);
    if (n <= 0) return false;
    out.resize(size_t(n));
    return MultiByteToWideChar(page, flags, s, int(size), out.data(), n) == n;
}

bool toNarrow(UINT page, const std::wstring& s, std::string& out) {
    out.clear();
    if (s.empty()) return true;
    const bool utf8 = page == CP_UTF8;
    const DWORD flags = utf8 ? WC_ERR_INVALID_CHARS : WC_NO_BEST_FIT_CHARS;
    BOOL replaced = FALSE;
    const int n = WideCharToMultiByte(page, flags, s.data(), int(s.size()), nullptr, 0, nullptr, utf8 ? nullptr : &replaced);
    if (n <= 0 || replaced) return false;
    out.resize(size_t(n));
    return WideCharToMultiByte(page, flags, s.data(), int(s.size()), out.data(), n, nullptr, nullptr) == n;
}

void swapBytes(std::string& s) {
    for (size_t i = 0; i + 1 < s.size(); i += 2) std::swap(s[i], s[i + 1]);
}

// Damaged: writing stopped half way, and neither the old content nor the new one is there.
enum class Written { Whole, Untouched, Damaged };

// Its bytes have reached the disk itself when this returns: otherwise a power cut could leave the new name on an empty file.
bool writeAll(HANDLE f, const std::string& bytes) {
    DWORD done = 0;
    return WriteFile(f, bytes.data(), DWORD(bytes.size()), &done, nullptr) && done == bytes.size() && SetEndOfFile(f) && FlushFileBuffers(f);
}

Written writeNew(const std::wstring& path, const std::string& bytes) {
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return Written::Untouched;
    const bool ok = writeAll(f, bytes);
    const DWORD error = GetLastError();
    CloseHandle(f);
    if (!ok) DeleteFileW(path.c_str());
    SetLastError(error);
    return ok ? Written::Whole : Written::Untouched;
}

Written writeOver(const std::wstring& path, const std::string& bytes) {
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return Written::Untouched;
    // The room comes first, so that a full disk says no before the old content is touched.
    LARGE_INTEGER before{}, wanted{}, start{};
    wanted.QuadPart = LONGLONG(bytes.size());
    Written result = Written::Untouched;
    if (GetFileSizeEx(f, &before)) {
        const bool room = wanted.QuadPart <= before.QuadPart || (SetFilePointerEx(f, wanted, nullptr, FILE_BEGIN) && SetEndOfFile(f));
        if (room && SetFilePointerEx(f, start, nullptr, FILE_BEGIN)) result = writeAll(f, bytes) ? Written::Whole : Written::Damaged;
        else if (SetFilePointerEx(f, before, nullptr, FILE_BEGIN)) SetEndOfFile(f);
    }
    CloseHandle(f);
    return result;
}

// Another program that only looks at the file, such as a virus scanner, is out of the way again in a moment.
bool replaceWith(const std::wstring& target, const std::wstring& fresh) {
    for (int tries = 0;; ++tries) {
        if (ReplaceFileW(target.c_str(), fresh.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr)) return true;
        const DWORD error = GetLastError();
        // It can fail with the old file already gone.
        if (GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES) return MoveFileExW(fresh.c_str(), target.c_str(), 0);
        if (tries == 5 || (error != ERROR_SHARING_VIOLATION && error != ERROR_UNABLE_TO_REMOVE_REPLACED)) return false;
        Sleep(20);
    }
}

// The file itself when the path is a link to it. Sets alone to false when the file has other names too.
std::wstring realPath(const std::wstring& path, bool& alone) {
    alone = true;
    const HANDLE f = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                 OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return path;
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileInformationByHandle(f, &info)) alone = info.nNumberOfLinks <= 1;
    std::wstring real(32768, 0);
    const DWORD n = GetFinalPathNameByHandleW(f, real.data(), DWORD(real.size()), 0);
    CloseHandle(f);
    if (!n || n >= real.size()) return path;
    real.resize(n);
    return real;
}

}  // namespace

std::wstring widen(const char* s, size_t size) {
    std::wstring w;
    toWide(CP_UTF8, 0, s, size, w);
    return w;
}

std::string narrow(const std::wstring& s) {
    std::string n;
    if (s.empty()) return n;
    n.resize(size_t(WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0, nullptr, nullptr)));
    WideCharToMultiByte(CP_UTF8, 0, s.data(), int(s.size()), n.data(), int(n.size()), nullptr, nullptr);
    return n;
}

std::wstring shortened(const std::wstring& s, size_t most, size_t tail) {
    if (s.size() <= most) return s;
    size_t head = most - 1 - tail, rest = s.size() - tail;
    if (IS_HIGH_SURROGATE(s[head - 1])) --head;
    if (tail && IS_LOW_SURROGATE(s[rest])) ++rest;
    return s.substr(0, head) + L"\x2026" + s.substr(rest);
}

bool decode(const std::string& bytes, std::string& text, Encoding& encoding) {
    std::wstring wide;
    if (bytes.starts_with("\xEF\xBB\xBF")) {
        encoding = Encoding::Utf8Bom;
        text = bytes.substr(3);
        return toWide(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), text.size(), wide);
    }
    if (bytes.starts_with("\xFF\xFE") || bytes.starts_with("\xFE\xFF")) {
        encoding = bytes[0] == '\xFF' ? Encoding::Utf16Le : Encoding::Utf16Be;
        if (bytes.size() % 2) return false;
        std::string units = bytes.substr(2);
        if (encoding == Encoding::Utf16Be) swapBytes(units);
        wide.assign(reinterpret_cast<const wchar_t*>(units.data()), units.size() / 2);
        return toNarrow(CP_UTF8, wide, text);
    }
    if (toWide(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), bytes.size(), wide)) {
        encoding = Encoding::Utf8;
        text = bytes;
        return true;
    }
    encoding = Encoding::Ansi;
    std::string again;
    return bytes.find('\0') == std::string::npos && toWide(CP_ACP, 0, bytes.data(), bytes.size(), wide) &&
           toNarrow(CP_UTF8, wide, text) && encode(text, encoding, again) && again == bytes;
}

bool encode(const std::string& text, Encoding encoding, std::string& bytes) {
    switch (encoding) {
        case Encoding::Utf8: bytes = text; return true;
        case Encoding::Utf8Bom: bytes = "\xEF\xBB\xBF" + text; return true;
        case Encoding::Ansi: return toNarrow(CP_ACP, widen(text), bytes);
        case Encoding::Utf16Le:
        case Encoding::Utf16Be: break;
    }
    const std::wstring wide = L'\xFEFF' + widen(text);
    bytes.assign(reinterpret_cast<const char*>(wide.data()), wide.size() * 2);
    if (encoding == Encoding::Utf16Be) swapBytes(bytes);
    return true;
}

bool sameFile(const std::wstring& a, const std::wstring& b) {
    return CompareStringOrdinal(a.c_str(), int(a.size()), b.c_str(), int(b.size()), TRUE) == CSTR_EQUAL;
}

std::wstring withoutPercents(const std::wstring& address) {
    const std::string coded = narrow(address);
    std::string plain;
    for (size_t i = 0; i < coded.size(); ++i) {
        auto digit = [&](size_t at) {
            const char c = at < coded.size() ? coded[at] : ' ';
            return c >= '0' && c <= '9' ? c - '0' : (c | 0x20) >= 'a' && (c | 0x20) <= 'f' ? (c | 0x20) - 'a' + 10 : -1;
        };
        if (coded[i] == '%' && digit(i + 1) >= 0 && digit(i + 2) >= 0) {
            plain += char(digit(i + 1) * 16 + digit(i + 2));
            i += 2;
        } else plain += coded[i];
    }
    return widen(plain);
}

std::wstring linkedFile(const std::wstring& folder, const std::wstring& target) {
    std::wstring path = withoutPercents(target.substr(0, target.find_first_of(L"#?")));
    std::replace(path.begin(), path.end(), L'/', L'\\');
    if (_wcsnicmp(path.c_str(), L"file:\\\\\\", 8) == 0) path.erase(0, 8);
    if (path.empty() || path.starts_with(L"\\\\")) return {};
    const bool drive = path.size() > 2 && path[1] == L':' && path[2] == L'\\' && IsCharAlphaW(path[0]);
    if (path.find_first_of(L"<>|\"*?\n\r\t", 0) != path.npos || path.find(L':', drive ? 2 : 0) != path.npos || path.find(L'\0') != path.npos) return {};
    if (!drive) {
        if (folder.empty()) return {};
        path = folder + (path[0] == L'\\' ? L"" : L"\\") + path;
    }
    std::wstring full(32768, 0);
    const DWORD n = GetFullPathNameW(path.c_str(), DWORD(full.size()), full.data(), nullptr);
    full.resize(n < full.size() ? n : 0);
    return full.starts_with(L"\\\\.\\") ? L"" : full;  // NUL, COM1 and the like are no files, whatever folder they are said to be in
}

DiskFile::Result DiskFile::load(const std::wstring& path, std::string& bytes, Stamp& stamp, Id& id) {
    const HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                 OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (f == INVALID_HANDLE_VALUE) {
        const DWORD error = GetLastError();
        return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND ? Result::Missing : Result::Failed;
    }
    Result result = Result::Failed;
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileInformationByHandle(f, &info)) {
        id = idOf(info);
        stamp.size = uint64_t(info.nFileSizeHigh) << 32 | info.nFileSizeLow;
        stamp.time = uint64_t(info.ftLastWriteTime.dwHighDateTime) << 32 | info.ftLastWriteTime.dwLowDateTime;
        if (stamp.size > kLargest) result = Result::TooLarge;
        else {
            bytes.resize(size_t(stamp.size));
            DWORD done = 0;
            if (ReadFile(f, bytes.data(), DWORD(bytes.size()), &done, nullptr)) {
                bytes.resize(done);
                result = Result::Ok;
            }
        }
    }
    CloseHandle(f);
    return result;
}

DiskFile::Result DiskFile::read(const std::wstring& path, std::string& text) {
    std::string bytes, decoded;
    Stamp stamp;
    Id id;
    Encoding encoding;
    if (const Result r = load(path, bytes, stamp, id); r != Result::Ok) return r;
    if (!decode(bytes, decoded, encoding)) return Result::NotText;
    path_ = path;
    encoding_ = encoding;
    id_ = id;
    stamp_ = stamp;
    other_ = {};
    hash_ = hashOf(bytes);
    text = std::move(decoded);
    return Result::Ok;
}

// Looks for the file by its number, which only drives that keep one for good can tell: a network does not.
bool DiskFile::isGone() {
    const std::wstring root = path_.substr(0, 3);
    DWORD can = 0;
    if (!id_.file || root.size() < 3 || root[1] != L':' || GetDriveTypeW(root.c_str()) == DRIVE_REMOTE ||
        !GetVolumeInformationW(root.c_str(), nullptr, 0, nullptr, nullptr, &can, nullptr, 0) || !(can & FILE_SUPPORTS_OPEN_BY_FILE_ID)) return true;
    constexpr DWORD everybody = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    const HANDLE drive = CreateFileW(root.c_str(), 0, everybody, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
    if (drive == INVALID_HANDLE_VALUE) return true;
    FILE_ID_DESCRIPTOR wanted{sizeof wanted, FileIdType};
    wanted.FileId.QuadPart = LONGLONG(id_.file);
    const HANDLE f = OpenFileById(drive, &wanted, FILE_READ_ATTRIBUTES, everybody, nullptr, 0);
    CloseHandle(drive);
    if (f == INVALID_HANDLE_VALUE) return true;
    std::wstring now(32768, 0);
    BY_HANDLE_FILE_INFORMATION info;
    const bool same = GetFileInformationByHandle(f, &info) && idOf(info) == id_;
    const DWORD n = GetFinalPathNameByHandleW(f, now.data(), DWORD(now.size()), 0);
    CloseHandle(f);
    now.resize(n < now.size() ? n : 0);
    // Without its \\?\ in front. What lies in the wastebasket, C:\$Recycle.Bin, is gone, and so is what Windows keeps in such places.
    if (!same || now.size() < 8 || now[5] != L':' || now[7] == L'$') return true;
    now.erase(0, 4);
    if (GetFileAttributesW(now.c_str()) == INVALID_FILE_ATTRIBUTES) return true;  // out of reach by its name, as very long ones can be
    // Many programs save by giving the old file another name and writing a new one under its own: a moment later that one is there.
    Sleep(100);
    if (GetFileAttributesW(path_.c_str()) == INVALID_FILE_ATTRIBUTES) path_ = now;
    return false;
}

DiskFile::State DiskFile::state(bool sure) {
    if (!named()) return State::Same;
    WIN32_FILE_ATTRIBUTE_DATA a;
    auto look = [&] { return GetFileAttributesExW(path_.c_str(), GetFileExInfoStandard, &a) ? ERROR_SUCCESS : GetLastError(); };
    auto missing = [](DWORD error) { return error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND; };
    DWORD error = look();
    if (missing(error) && !isGone()) error = look();  // once: what cannot be found then either is gone
    if (error != ERROR_SUCCESS) {
        if (missing(error)) return State::Missing;
        if (!sure) return State::Same;  // nobody knows
        a = {};
    }
    const Stamp now{uint64_t(a.nFileSizeHigh) << 32 | a.nFileSizeLow, uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime};
    if (!sure && now == stamp_) return State::Same;
    if (!sure && now == other_) return State::Changed;
    std::string bytes;
    Stamp stamp;
    if (const Result r = load(path_, bytes, stamp, id_); r == Result::Missing) return State::Missing;
    else if (r != Result::Ok) return now == stamp_ ? State::Same : State::Changed;  // a program that holds it has not changed it by that
    if (hashOf(bytes) != hash_) {
        other_ = stamp;
        return State::Changed;
    }
    stamp_ = stamp;  // only touched
    return State::Same;
}

bool DiskFile::write(const std::wstring& path, const std::string& text) {
    std::string bytes;
    Encoding encoding = encoding_;
    if (!encode(text, encoding, bytes)) {
        encoding = Encoding::Utf8;
        encode(text, encoding, bytes);
    }
    bool alone;
    const std::wstring target = realPath(path, alone);
    // Written beside it and put in its place: a crash or a full disk never leaves half a file. Where that is not possible
    // the file is written over.
    if (GetFileAttributesW(target.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (writeNew(target, bytes) != Written::Whole) return false;
    } else {
        const std::wstring fresh = target + L".~" + std::to_wstring(GetCurrentProcessId());
        const bool beside = alone && writeNew(fresh, bytes) == Written::Whole;
        if (alone && !beside && (GetLastError() == ERROR_DISK_FULL || GetLastError() == ERROR_HANDLE_DISK_FULL)) return false;
        if (!beside || !replaceWith(target, fresh)) {
            const Written over = writeOver(target, bytes);
            if (beside && over != Written::Damaged) DeleteFileW(fresh.c_str());  // else it is the only whole copy
            if (over != Written::Whole) return false;
        }
    }
    path_ = path;
    encoding_ = encoding;
    other_ = {};
    hash_ = hashOf(bytes);
    std::string now;
    Stamp stamp;
    stamp_ = load(path, now, stamp, id_) == Result::Ok && hashOf(now) == hash_ ? stamp : Stamp{};
    return true;
}
