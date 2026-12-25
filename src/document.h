#pragma once
#include <windows.h>

#include <cstdint>
#include <string>

// How a file spells its characters. Inside the program all text is UTF-8 without a byte order mark; line ends stay as they
// are in the file.
enum class Encoding { Utf8, Utf8Bom, Utf16Le, Utf16Be, Ansi };

// False when the bytes are not text: only what encode() turns back into exactly the same bytes is accepted, so that opening
// and saving a file never changes a part of it that was not edited.
bool decode(const std::string& bytes, std::string& text, Encoding& encoding);
// False when the encoding cannot hold a character of the text.
bool encode(const std::string& text, Encoding encoding, std::string& bytes);

std::wstring widen(const char* s, size_t size);
inline std::wstring widen(const std::string& s) { return widen(s.data(), s.size()); }
std::string narrow(const std::wstring& s);

// A name or a line with no more than so many letters, and a sign where some were left out: at its end, or before the last `tail`
// letters. It never cuts through a letter that takes two units, such as an emoji.
std::wstring shortened(const std::wstring& s, size_t most, size_t tail = 0);

// Whether two paths are the same one, compared as the disk compares names: without regard to capitals in any alphabet, but never as
// words, for which strasse and straße are one.
bool sameFile(const std::wstring& a, const std::wstring& b);

// An address with its %20 and the like turned back into letters.
std::wstring withoutPercents(const std::wstring& address);

// The file a link or a picture in a document means, seen from the document's folder. Empty for everything that is not a file
// on this computer: web addresses, and other computers' shares, which would be told who is asking for them.
std::wstring linkedFile(const std::wstring& folder, const std::wstring& target);

// A file on disk, and what is known about its content since it was last read or written here.
class DiskFile {
public:
    enum class Result { Ok, Missing, Failed, NotText, TooLarge };

    const std::wstring& path() const { return path_; }
    bool named() const { return !path_.empty(); }
    Encoding encoding() const { return encoding_; }

    // Changes nothing here unless it succeeds.
    Result read(const std::wstring& path, std::string& text);
    // Whether the content on disk is another one than the last known, or there is none any more. Looks only at size and time
    // as long as those are the same, unless it has to be sure. A file that cannot be read counts as changed when these are other
    // ones. One that only got another name or place on its drive is still the same file: path() is the new one then.
    enum class State { Same, Changed, Missing };
    State state(bool sure);
    // Goes over to UTF-8 when the file's own encoding cannot hold the text; encoding() tells.
    bool write(const std::wstring& path, const std::string& text);

private:
    struct Stamp {
        uint64_t size = 0, time = 0;
        bool operator==(const Stamp&) const = default;
    };
    struct Id {            // what Windows knows a file by, whatever its name is
        DWORD volume = 0;
        uint64_t file = 0;
        bool operator==(const Id&) const = default;
    };
    static Result load(const std::wstring& path, std::string& bytes, Stamp& stamp, Id& id);
    static Id idOf(const BY_HANDLE_FILE_INFORMATION& info) { return {info.dwVolumeSerialNumber, uint64_t(info.nFileIndexHigh) << 32 | info.nFileIndexLow}; }
    bool isGone();         // nothing is under its name any more, and it is nowhere else where it could be read

    std::wstring path_;
    Encoding encoding_ = Encoding::Utf8;
    Id id_;
    Stamp stamp_;
    Stamp other_;          // of the last content found there that is another one: it is not read again and again
    uint64_t hash_ = 0;
};
