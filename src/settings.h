#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

enum class Mode { Write, Split, Preview };

// What the program remembers of how it was left.
struct Settings {
    Mode mode = Mode::Preview;
    int split = 50;                // the editor's part of the window, in percent
    int zoom = 0;                  // steps, 0 is the normal size
    bool headings = false;         // their panel is open
    std::array<int, 4> place{};    // the window's left, top, width and height; no width: unknown
    bool maximized = false;
};
constexpr int kNormalSize = 11;    // points
constexpr int kMinZoom = -6, kMaxZoom = 20;
constexpr size_t kRecentFiles = 10;

// Keeps them in a small text file. Whatever is missing, damaged or out of range there falls back to its default.
class SettingsFile {
public:
    explicit SettingsFile(std::wstring path) : path_(std::move(path)) {}
    static std::wstring usualPath();  // empty when Windows does not say where the user's settings belong

    Settings load();
    // Writes only what changed since the last load or save, so that two open windows do not undo each other's changes, and what
    // could not be written before about the recent files.
    bool save(const Settings& settings);

    // The files that were open last, the newest first. They are no part of Settings: every window adds to the same list.
    std::vector<std::wstring> recent() const;
    void addRecent(const std::wstring& path);
    void dropRecent(const std::wstring& path);
    void clearRecent();

private:
    using Lines = std::map<std::string, std::string>;
    static Lines toLines(const Settings& s);
    static Settings fromLines(const Lines& lines);
    // `until`: how long to try again while another program has the file open.
    std::optional<Lines> read(uint64_t until) const;  // nothing: the file is there but cannot be read whole now, and must not be written over
    bool write(const Lines& lines, uint64_t until) const;
    static std::vector<std::wstring> recentIn(const Lines& lines);
    static void putRecent(Lines& lines, const std::vector<std::wstring>& files);
    std::vector<std::wstring> withWaiting(std::vector<std::wstring> files) const;
    void changeRecent(const std::function<void(std::vector<std::wstring>&)>& change);

    std::wstring path_;
    Lines known_;
    // What could not be written yet about the recent files: that they were cleared, and then those that were opened, the newest last.
    bool cleared_ = false;
    std::vector<std::wstring> waiting_;
};
