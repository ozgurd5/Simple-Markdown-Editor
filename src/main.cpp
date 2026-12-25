#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <psapi.h>
#include <shellapi.h>
#include <uxtheme.h>
#include <windowsx.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <future>
#include <new>
#include <string>
#include <utility>
#include <vector>

#include "commands.h"
#include "document.h"
#include "editor.h"
#include "features_window.h"
#include "fonts.h"
#include "headings_panel.h"
#include "keys.h"
#include "markdown.h"
#include "preview.h"
#include "settings.h"
#include "show.h"
#include "theme.h"
#include "tip.h"

namespace {

constexpr const wchar_t* kName = L"Simple Markdown Editor";

constexpr int kFindBox = 1;
constexpr UINT_PTR kRender = 1, kNotice = 2, kWatch = 3, kSave = 4, kTip = 5;
constexpr float kBar = 40, kStrip = 24;  // the height of the bar, and of the line that it gets when something finds no room in it
constexpr UINT kNewDpi = WM_APP, kTestScale = WM_APP + 1, kHeadingsRead = WM_APP + 2;
constexpr UINT kPause = 300;  // ms without a change, after which the headings of a text that is only written are read again
constexpr size_t kShownName = 60;  // of a file, where a message names it

std::wstring fullPath(const std::wstring& path) {
    std::wstring full(32768, 0);
    full.resize(GetFullPathNameW(path.c_str(), DWORD(full.size()), full.data(), nullptr));
    return full;
}
std::wstring folderOf(const std::wstring& path) { return path.substr(0, path.find_last_of(L'\\') + (path.find_last_of(L'\\') == 2 ? 1 : 0)); }
std::wstring nameOf(const std::wstring& path) { return path.substr(path.find_last_of(L'\\') + 1); }

std::wstring filled(const wchar_t* message, const std::wstring& name) {
    std::wstring s = message;
    if (const size_t at = s.find(L"%s"); at != s.npos) s.replace(at, 2, shortened(name, kShownName, 15));  // its kind stays to be seen
    return s;
}

// For a menu a single & would underline the letter behind it.
std::wstring forMenu(std::wstring line) {
    for (size_t at = 0; (at = line.find(L'&', at)) != line.npos; at += 2) line.insert(at, 1, L'&');
    return line;
}

// A web address with nothing in it that could end a program's argument early.
std::wstring harmless(const std::wstring& address) {
    std::wstring s;
    for (const wchar_t c : address) {
        wchar_t code[8];
        if (c > L' ' && !wcschr(L"\"<>^`{|}", c)) s += c;
        else if (swprintf_s(code, L"%%%02X", unsigned(c)) > 0) s += code;
    }
    return s;
}

bool windowsIsDark() {
    DWORD light = 1, size = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return light == 0;
}

struct Button {
    int command;
    const wchar_t* label;   // or a sign of Windows' own font of them
    bool sign = false;
    RECT place{};
    bool on = false, warns = false;
};

class App {
public:
    int run(HINSTANCE instance, int show, int count, wchar_t** args);

private:
    static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp);
    LRESULT handle(UINT m, WPARAM wp, LPARAM lp);
    bool key(const MSG& m);
    void command(int c);

    int dip(float v) const { return int(std::lround(v * float(dpi_) / 96)); }
    int barHeight() const { return dip(kBar) + (finding_ ? dip(36) : 0) + (strip_ ? dip(kStrip) : 0); }
    const Theme& theme() const { return dark_ ? kDark : kLight; }

    void applyTheme();
    void applyZoom(int steps);
    void zoomTo(int steps);            // by the user, who is told what it is now
    void makeBarFonts();
    void showFeatures();
    void makeEditor();
    void setMode(Mode mode);
    void goToLine(double line);        // in the editor
    void layOut();
    int roomForText() const;            // beside the headings
    void layOutBar();
    void drawBar(HDC dc);
    void title();
    void notice(std::wstring text, UINT time = 4000);
    void showNotice();
    bool fits(const std::wstring& words) const;  // between Refresh and the modes
    const wchar_t* diskWords() const { return canRefresh() ? L"Changed on disk" : disk_ == DiskFile::State::Missing ? L"No longer on disk" : L""; }
    void showTip(int button);
    void updateHint();
    void showMenu();
    void toggleHeadings();
    void makeHeadings();
    void openHeadings();
    void readHeadings(bool wait);
    void takeHeadings(WPARAM reading);
    void markHeading();
    void goToHeading(int index);
    void openRecent(int index);

    bool dirty() const { return editor_.exists() && editor_.dirty(); }
    // Whether Save and Refresh have anything to do. A file that is gone from the disk can be saved without a change: the text
    // is nowhere else.
    bool canSave() const { return dirty() || disk_ == DiskFile::State::Missing; }
    bool canRefresh() const { return disk_ == DiskFile::State::Changed; }
    bool nowhereElse();                // the file is gone, and with this window its text would be
    bool atStake() { return dirty() || nowhereElse(); }
    bool isOff(int command) const { return (command == CmdSave && !canSave()) || (command == CmdRefresh && !canRefresh()) || (command == CmdShowInFolder && !file_.named()); }
    std::string text() const { return editor_.exists() ? std::string(editor_.text()) : text_; }
    std::wstring shownName() const { return file_.named() ? nameOf(file_.path()) : L"Untitled"; }
    int ask(const wchar_t* question, const std::wstring& name, const wchar_t* details, std::vector<const wchar_t*> answers, PCWSTR icon);
    void tell(const wchar_t* message, const std::wstring& path, const wchar_t* details);
    void cannotOpen(DiskFile::Result why, const std::wstring& path, const wchar_t* details = nullptr);
    bool blank() const { return editor_.exists() ? editor_.text().empty() : text_.empty(); }
    bool empty() const { return !file_.named() && blank(); }
    bool mayLeave();
    void leave();
    void saveSettings();
    void saveSoon() { SetTimer(window_, kSave, 300, nullptr); }  // what may change many times in a row
    bool open(const std::wstring& path, double line = 0);
    void openDialog();
    bool save();
    bool saveAs();
    bool store(const std::wstring& path);
    void refresh();
    void takeFromDisk();
    void checkDisk(bool sure = false);
    void nowAt(const std::wstring& before);
    void setDisk(DiskFile::State state);
    bool onNetwork() const;
    void openNew(const std::wstring& path);  // chosen by the user, not by a link
    void go(int step);
    void follow(const std::wstring& target);
    void goToPlace(const std::wstring& name);
    void showInFolder();
    bool onlyTold(const std::wstring& what) const;
    void explore(const std::wstring& path, bool folder);

    void render(bool sameText);
    void renew(bool sameText);         // whatever of it is shown
    void syncPreview();
    void syncEditor();
    void openFind();
    void closeFind();
    void format(int command);
    void toggleTask(uint32_t at);
    bool forText(const MSG& m);
    bool copies(HWND from, bool cut);
    void clipboardIsBusy() { notice(L"The clipboard is busy"); }
    bool writesNothing(const MSG& m) const;
    void nowActive(bool preview);
    void giveFocus();
    void toText();
    void search(bool jump);
    void findNext(int step);
    bool usesPreview() const { return settings_.mode == Mode::Preview || (settings_.mode == Mode::Split && previewActive_); }

    HINSTANCE instance_ = nullptr;
    HWND window_ = nullptr, findBox_ = nullptr;
    UINT dpi_ = 96;
    bool dark_ = false;
    HFONT font_ = nullptr, signs_ = nullptr;
    FeaturesWindow featuresWindow_;
    HeadingsPanel headings_;
    Tip tip_, said_;                   // of the button under the mouse; what there is to say and has no room in the bar
    SettingsFile settingsFile_{SettingsFile::usualPath()};
    Settings settings_;
    bool modeIsLent_ = false;          // without a file there is nothing to preview: side by side, but not the user's choice
    bool placing_ = false;             // the window goes to its last place, which is right as it is
    bool onlyTells_ = false;           // for the tests: prints what Explorer or the browser would show, and takes another scale from them
    HWND focus_ = nullptr;             // what had the keyboard when another program came to the front

    DiskFile file_;
    std::string text_;                 // until there is an editor, which owns it from then on
    DiskFile::State disk_ = DiskFile::State::Same;
    Editor editor_;
    Preview preview_;
    bool rendered_ = false;            // the preview shows the text as it is now
    double renderMs_ = 0;
    std::future<std::vector<Heading>> reading_;
    WPARAM number_ = 0;                // of that reading
    bool outdated_ = false;            // the text has changed since that began
    bool caretMoved_ = false;          // and not the preview: the last thing that did, side by side
    enum class Leads { None, Editor, Preview } leads_ = Leads::None;  // the side that was scrolled while the preview was behind

    struct Visit { std::wstring path; double line; };
    std::vector<Visit> visits_;        // the files that links led through
    size_t visit_ = 0;

    std::vector<Button> buttons_;
    int hot_ = 0, pressed_ = 0, wheel_ = 0;
    bool over_ = false;                // the mouse is still on the button that it pressed
    std::vector<std::wstring> menuFiles_;  // the recent files that the menu shows: another window may change the list meanwhile
    bool menuOpen_ = false;
    ULONGLONG menuClosed_ = 0;
    bool tracking_ = false;
    std::wstring notice_;
    DiskFile::Result trouble_ = DiskFile::Result::Ok;  // why the window is empty although a file was asked for
    std::wstring troubleWith_;
    bool strip_ = false;
    bool splitting_ = false;
    bool previewActive_ = false;
    bool finding_ = false;
    std::wstring wanted_;
    int match_ = -1;
    bool reached_ = false;             // that match is the one shown, and not only the nearest
    size_t matches_ = 0;
    bool asking_ = false;

    // As long as it lives a question or a window for choosing a file is open. Windows disables only the window that it belongs to.
    class Asking {
    public:
        explicit Asking(App& app) : app_(app) { app_.asking_ = true, enable(FALSE); }
        ~Asking() { app_.asking_ = false, enable(TRUE); }
        Asking(const Asking&) = delete;
        Asking& operator=(const Asking&) = delete;
    private:
        void enable(BOOL on) const {
            if (app_.featuresWindow_.exists()) EnableWindow(app_.featuresWindow_.window(), on);
        }
        App& app_;
    };
};

// --- Looks

void App::applyTheme() {
    // Dark scroll bars and menus. Windows has them for its own programs under numbers only; without them they stay light.
    static bool asked = false;
    if (dark_ || asked) {
        asked = true;
        OSVERSIONINFOEXW v{sizeof v};
        v.dwBuildNumber = 18362;
        if (VerifyVersionInfoW(&v, VER_BUILDNUMBER, VerSetConditionMask(0, VER_BUILDNUMBER, VER_GREATER_EQUAL))) {
            const HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            const auto prefer = reinterpret_cast<int(WINAPI*)(int)>(reinterpret_cast<void*>(ux ? GetProcAddress(ux, MAKEINTRESOURCEA(135)) : nullptr));
            const auto flush = reinterpret_cast<void(WINAPI*)()>(reinterpret_cast<void*>(ux ? GetProcAddress(ux, MAKEINTRESOURCEA(136)) : nullptr));
            if (ux && prefer) prefer(dark_ ? 2 : 3);  // force dark, force light
            if (flush) flush();
        }
        for (const HWND w : {preview_.window(), editor_.window(), findBox_, headings_.window()})
            if (w) SetWindowTheme(w, dark_ ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    }
    const BOOL dark = dark_;
    DwmSetWindowAttribute(window_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    if (IsWindowVisible(window_)) {  // Windows 10 draws the title in its new color only when the window becomes active or not
        const BOOL active = GetActiveWindow() == window_ && GetForegroundWindow() == window_;
        SendMessageW(window_, WM_NCACTIVATE, !active, 0);
        SendMessageW(window_, WM_NCACTIVATE, active, 0);
    }
    preview_.setTheme(theme());
    if (editor_.exists()) editor_.setLooks(theme(), fonts::forWindow(true));
    featuresWindow_.update(theme());
    headings_.setLooks(theme(), dpi_, font_);
    InvalidateRect(window_, nullptr, FALSE);
}

void App::makeBarFonts() {
    for (const HFONT f : {font_, signs_}) if (f) DeleteObject(f);
    font_ = CreateFontW(-dip(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, fonts::forWindow(false).c_str());
    signs_ = CreateFontW(-dip(16), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe MDL2 Assets");
    SendMessageW(findBox_, WM_SETFONT, WPARAM(font_), TRUE);
}

void App::zoomTo(int steps) {
    applyZoom(steps);
    notice(std::to_wstring(kNormalSize + settings_.zoom) + L" pt", 1500);
    saveSoon();
}

void App::showFeatures() {
    if (featuresWindow_.exists()) return featuresWindow_.close();
    featuresWindow_.onClose = [this] { layOutBar(); };
    featuresWindow_.open(window_, instance_, theme(), dpi_);
    layOutBar();
}

void App::applyZoom(int steps) {
    settings_.zoom = std::clamp(steps, kMinZoom, kMaxZoom);
    // Scintilla zooms by points, and both sides keep in step.
    preview_.setScale(float(dpi_) / 96 * float(kNormalSize + settings_.zoom) / kNormalSize);
    if (editor_.exists()) editor_.setZoom(settings_.zoom);
}

void App::title() {
    SetWindowTextW(window_, ((dirty() ? L"\x25CF " : L"") + shownName() + L" - " + kName).c_str());
    const RECT bar{0, 0, 32767, barHeight()};
    InvalidateRect(window_, &bar, FALSE);  // Save can be pressed or not
    updateHint();
}

void App::notice(std::wstring text, UINT time) {
    notice_ = std::move(text);
    SetTimer(window_, kNotice, time, nullptr);
    InvalidateRect(window_, nullptr, FALSE);
    showNotice();
}

bool App::fits(const std::wstring& words) const {
    const HDC dc = GetDC(window_);
    const HGDIOBJ old = SelectObject(dc, font_);
    SIZE size{};
    GetTextExtentPoint32W(dc, words.c_str(), int(words.size()), &size);
    SelectObject(dc, old);
    ReleaseDC(window_, dc);
    return size.cx <= buttons_[3].place.left - buttons_[2].place.right - 2 * dip(8);
}

// What finds no room in the bar is said right below it, over the text, which stays where it is.
void App::showNotice() {
    if (notice_.empty() || buttons_.empty() || fits(notice_) || IsIconic(window_)) return said_.hide();
    POINT at{buttons_[2].place.left, barHeight() + dip(6)};
    ClientToScreen(window_, &at);
    RECT c;
    GetClientRect(window_, &c);
    said_.show(window_, font_, dark_, notice_, at, false, int(c.right) - buttons_[2].place.left - 2 * dip(10));
}

// The name of a button and its key.
void App::showTip(int button) {
    const wchar_t* label = button == CmdMenu ? L"Menu" : button == CmdFindClose ? L"Close" : button == CmdFindNext ? L"Find next" : button == CmdFindBefore ? L"Find previous" : L"";
    for (const Action& a : kActions)
        if (a.command == button) label = a.label;
    if (!*label) return tip_.hide();
    const std::wstring key = button == CmdFindClose ? L"Esc" : button == CmdFindNext ? L"Enter" : button == CmdFindBefore ? L"Shift+Enter" : shownKey(button);
    POINT at{};
    for (const Button& b : buttons_)
        if (b.command == button) at = {(b.place.left + b.place.right) / 2, b.place.bottom + dip(4)};
    ClientToScreen(window_, &at);
    tip_.show(window_, font_, dark_, label + (key.empty() ? L"" : L" (" + key + L")"), at, true);
    SetTimer(window_, kTip, GetDoubleClickTime() * 10, nullptr);  // as long as Windows leaves its own
}

const wchar_t* problem(DiskFile::Result r);

// Without a file and without a text the preview says how to get one, and what was wrong with the one that was wanted.
void App::updateHint() {
    std::wstring words;
    if (!empty()) trouble_ = DiskFile::Result::Ok;
    else {
        std::wstring key = shownKey(CmdOpen);
        for (size_t at = 0; (at = key.find(L'+', at)) != key.npos; at += 3) key.replace(at, 1, L"\x2060+\x2060");  // it stays on one line
        words = L"Drop a file here, click, or press " + key;
        if (trouble_ != DiskFile::Result::Ok) words = filled(problem(trouble_), troubleWith_) + L"\n\n" + words;
    }
    preview_.setHint(words);
}

void App::layOutBar() {
    buttons_ = {{CmdOpen, L"Open"}, {CmdSave, L"Save"}, {CmdRefresh, L"Refresh"}, {CmdWrite, L"Write"}, {CmdSplit, L"Side by side"},
                {CmdPreview, L"Preview"}, {CmdHeadings, L"\xE8FD", true}, {CmdFind, L"\xE721", true}, {CmdFeatures, L"\xE946", true}, {CmdMenu, L"\xE712", true}};
    RECT client;
    GetClientRect(window_, &client);
    const HDC dc = GetDC(window_);
    const HGDIOBJ old = SelectObject(dc, font_);
    const int pad = dip(10);
    auto widthOf = [&](const Button& b) {
        if (b.sign) return dip(32);
        SIZE s;
        GetTextExtentPoint32W(dc, b.label, int(wcslen(b.label)), &s);
        return int(s.cx) + 2 * pad;
    };
    int left = dip(6), modes = 0;
    for (const Button& b : buttons_)
        if (b.command >= CmdWrite && b.command <= CmdPreview) modes += widthOf(b);
    for (Button& b : buttons_) {
        const int w = widthOf(b);
        if (b.command == CmdWrite) left = std::max(left + dip(10), (int(client.right) - modes) / 2);
        if (b.command == CmdHeadings) {
            int rest = dip(4);
            for (const Button& r : buttons_)
                if (r.sign) rest += widthOf(r) + dip(2);
            left = std::max(left + dip(10), int(client.right) - rest);
        }
        const float high = b.sign ? 30.f : 28.f;
        b.place = {left, dip((kBar - high) / 2), left + w, dip((kBar - high) / 2) + dip(high)};
        left += w + (b.command >= CmdWrite && b.command <= CmdPreview ? 0 : dip(2));
        b.on = (b.command == CmdWrite && settings_.mode == Mode::Write) || (b.command == CmdSplit && settings_.mode == Mode::Split) ||
               (b.command == CmdPreview && settings_.mode == Mode::Preview) || (b.command == CmdFind && finding_) ||
               (b.command == CmdHeadings && headings_.exists()) || (b.command == CmdFeatures && featuresWindow_.exists()) || (b.command == CmdMenu && menuOpen_);
        b.warns = b.command == CmdRefresh && canRefresh();
    }
    SelectObject(dc, old);
    ReleaseDC(window_, dc);
    const std::wstring disk = diskWords();
    strip_ = !disk.empty() && !fits(disk);
    if (finding_) {
        const int y = dip(kBar) + dip(4), h = dip(26);
        const int box = std::min(dip(300), std::max(dip(80), int(client.right) - dip(200)));
        MoveWindow(findBox_, dip(12), y + dip(4), box - dip(12), h - dip(6), TRUE);
        int x = dip(6) + box + dip(6);
        for (const auto& [c, label] : {std::pair(CmdFindBefore, L"\x2191"), std::pair(CmdFindNext, L"\x2193"), std::pair(CmdFindClose, L"\x2715")}) {
            buttons_.push_back({c, label, false, {x, y, x + dip(28), y + h}});
            x += dip(30);
        }
    }
    InvalidateRect(window_, nullptr, FALSE);
}

void App::drawBar(HDC screen) {
    RECT client;
    GetClientRect(window_, &client);
    const Theme& t = theme();
    const RECT bar{0, 0, client.right, barHeight()};
    const HDC dc = CreateCompatibleDC(screen);
    const HBITMAP bitmap = CreateCompatibleBitmap(screen, std::max(1L, bar.right), std::max(1L, bar.bottom));
    const HGDIOBJ oldBitmap = SelectObject(dc, bitmap), oldFont = SelectObject(dc, font_);
    const HBRUSH brush = HBRUSH(GetStockObject(DC_BRUSH));
    auto fill = [&](const RECT& r, COLORREF c) { SetDCBrushColor(dc, c); FillRect(dc, &r, brush); };
    fill(bar, t.bar);
    fill({0, bar.bottom - 1, bar.right, bar.bottom}, t.line);
    SetBkMode(dc, TRANSPARENT);
    for (const Button& b : buttons_) {
        const bool mode = b.command >= CmdWrite && b.command <= CmdPreview;
        const bool down = b.command == pressed_ && over_, hot = b.command == hot_ && (!pressed_ || down) && !isOff(b.command);
        if (down || (b.on && !b.warns)) fill(b.place, t.barOn);
        else if (b.warns) fill(b.place, t.warn);
        else if (hot) fill(b.place, t.barHot);
        SetTextColor(dc, isOff(b.command) ? t.off : b.warns && !down ? t.warnText : b.sign && b.on ? t.link : mode && !b.on && !hot && !down ? t.muted : t.text);
        RECT r = b.place;
        SelectObject(dc, b.sign ? signs_ : font_);
        DrawTextW(dc, b.label, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(dc, font_);
    // What there is to say, between Refresh and the modes.
    const bool room = !notice_.empty() && fits(notice_);
    const std::wstring words = room ? notice_ : strip_ ? L"" : diskWords();
    if (!words.empty()) {
        RECT r{buttons_[2].place.right + dip(8), buttons_[2].place.top, buttons_[3].place.left - dip(8), buttons_[2].place.bottom};
        SetTextColor(dc, t.muted);
        DrawTextW(dc, words.c_str(), -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    if (strip_) {
        RECT r{dip(16), bar.bottom - dip(kStrip) - dip(2), bar.right, bar.bottom - dip(2)};
        SetTextColor(dc, t.muted);
        DrawTextW(dc, diskWords(), -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    if (finding_) {
        RECT box;
        GetWindowRect(findBox_, &box);
        MapWindowPoints(nullptr, window_, reinterpret_cast<POINT*>(&box), 2);
        InflateRect(&box, dip(6), dip(4));
        fill(box, t.line);
        InflateRect(&box, -1, -1);
        fill(box, t.back);
        const std::wstring count = wanted_.empty() ? L"" : matches_ ? std::to_wstring(match_ + 1) + L" / " + std::to_wstring(matches_) : L"none";
        RECT r{};
        for (const Button& b : buttons_)
            if (b.command == CmdFindClose) r = {b.place.right + dip(8), b.place.top, bar.right, b.place.bottom};
        SetTextColor(dc, t.muted);
        DrawTextW(dc, count.c_str(), -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    BitBlt(screen, 0, 0, bar.right, bar.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBitmap);
    SelectObject(dc, oldFont);
    DeleteObject(bitmap);
    DeleteDC(dc);
}

int App::roomForText() const {
    RECT c;
    GetClientRect(window_, &c);
    return std::max(0, int(c.right) - (headings_.exists() ? dip(HeadingsPanel::kWide) : 0));
}

void App::layOut() {
    RECT c;
    GetClientRect(window_, &c);
    if (!c.right || !c.bottom) return;
    layOutBar();
    const int top = barHeight(), height = std::max(0L, c.bottom - top), gap = dip(5);
    const bool split = settings_.mode == Mode::Split;
    const int right = roomForText(), middle = split ? right * settings_.split / 100 : settings_.mode == Mode::Write ? right : 0;
    preview_.setBeside(split ? 0 : int(c.right) - right);
    if (headings_.exists()) MoveWindow(headings_.window(), right, top, int(c.right) - right, height, TRUE);
    if (editor_.exists()) {
        if (settings_.mode != Mode::Preview) MoveWindow(editor_.window(), 0, top, middle, height, TRUE);
        ShowWindow(editor_.window(), settings_.mode != Mode::Preview ? SW_SHOWNA : SW_HIDE);
    }
    if (settings_.mode != Mode::Write) MoveWindow(preview_.window(), split ? middle + gap : 0, top, right - (split ? middle + gap : 0), height, TRUE);
    ShowWindow(preview_.window(), settings_.mode != Mode::Write ? SW_SHOWNA : SW_HIDE);
    showNotice();
}

void App::showMenu() {
    checkDisk();
    const HMENU menu = CreatePopupMenu(), recent = CreatePopupMenu();
    auto add = [&](int c, const wchar_t* label, bool enabled = true) {
        AppendMenuW(menu, enabled ? MF_STRING : MF_GRAYED, UINT_PTR(c), (std::wstring(label) + L"\t" + shownKey(c)).c_str());
    };
    add(CmdOpen, L"Open");
    menuFiles_ = settingsFile_.recent();
    for (size_t i = 0; i < menuFiles_.size(); ++i)
        AppendMenuW(recent, MF_STRING, UINT_PTR(CmdRecent) + i, forMenu(shortened(nameOf(menuFiles_[i]) + L"\t" + folderOf(menuFiles_[i]), 160)).c_str());
    if (menuFiles_.empty()) AppendMenuW(recent, MF_GRAYED, 0, L"No recent files");
    else {
        AppendMenuW(recent, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(recent, MF_STRING, CmdRecentClear, L"Clear this list");
    }
    AppendMenuW(menu, MF_POPUP, UINT_PTR(recent), L"Recent files");
    add(CmdShowInFolder, L"Show in folder", file_.named());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add(CmdSave, L"Save", canSave());
    add(CmdSaveAs, L"Save as...");
    add(CmdRefresh, L"Refresh", canRefresh());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add(CmdWrite, L"Write");
    add(CmdSplit, L"Side by side");
    add(CmdPreview, L"Preview");
    CheckMenuRadioItem(menu, CmdWrite, CmdPreview, CmdWrite + int(settings_.mode), MF_BYCOMMAND);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add(CmdFind, L"Find");
    add(CmdHeadings, L"Headings");
    add(CmdBack, L"Back", visit_ > 0);
    add(CmdForward, L"Forward", visit_ + 1 < visits_.size());
    if (settings_.mode != Mode::Preview) {
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        add(CmdBold, L"Bold");
        add(CmdItalic, L"Italic");
        add(CmdLink, L"Link");
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    add(CmdFeatures, L"Features");
    POINT at{};
    for (const Button& b : buttons_)
        if (b.command == CmdMenu) at = {b.place.right, b.place.bottom};
    ClientToScreen(window_, &at);
    tip_.hide();
    menuOpen_ = true;
    layOutBar();
    UpdateWindow(window_);
    TrackPopupMenu(menu, TPM_RIGHTALIGN | TPM_TOPALIGN, at.x, at.y, 0, window_, nullptr);
    menuOpen_ = false;
    menuClosed_ = GetTickCount64();
    layOutBar();
    DestroyMenu(menu);
}

// --- Headings

void App::toggleHeadings() {
    settings_.headings = !settings_.headings;
    saveSoon();
    if (settings_.headings) return openHeadings();
    const bool had = GetFocus() == headings_.window();
    headings_.close();
    layOut();
    if (had) toText();
}

void App::makeHeadings() {
    headings_.onChoose = [this](int index) { goToHeading(index); };
    headings_.onLeave = [this] { toText(); };
    headings_.create(window_, instance_);
    headings_.setLooks(theme(), dpi_, font_);
    if (dark_) SetWindowTheme(headings_.window(), L"DarkMode_Explorer", nullptr);
}

void App::openHeadings() {
    makeHeadings();
    layOut();
    if (rendered_) {
        headings_.set(preview_.headings());
        markHeading();
    } else renew(true);
}

// While only the text is shown nothing else is made of it, and its headings are read beside the typing.
void App::readHeadings(bool wait) {
    outdated_ = reading_.valid();
    if (outdated_) return;
    reading_ = std::async(std::launch::async, [text = std::string(editor_.text()), window = window_, number = ++number_] {
        std::vector<Heading> all;
        try { all = ::readHeadings(text); } catch (const std::bad_alloc&) {}
        PostMessageW(window, kHeadingsRead, number, 0);
        return all;
    });
    if (!wait || editor_.text().size() > 200'000) return;  // fewer are read before anybody notices
    reading_.wait();
    takeHeadings(number_);
}

void App::takeHeadings(WPARAM reading) {
    if (reading != number_ || !reading_.valid()) return;  // they were waited for
    std::vector<Heading> all = reading_.get();
    if (!headings_.exists() || settings_.mode != Mode::Write) return;
    if (std::exchange(outdated_, false)) return void(SetTimer(window_, kRender, kPause, nullptr));
    headings_.set(std::move(all));
    markHeading();
}

// Where the caret is, or the top of the preview. Side by side it is the one that was moved last.
void App::markHeading() {
    if (!headings_.exists() || (settings_.mode != Mode::Write && !rendered_)) return;
    const bool caret = settings_.mode == Mode::Write || (settings_.mode == Mode::Split && caretMoved_);
    if (!caret) headings_.mark(headings_.at(preview_.blockAtTop()) - preview_.headingsBelowIt());
    else if (const int line = editor_.caretLine(); !headings_.marks(line)) headings_.mark(headings_.at(line));
}

void App::goToHeading(int index) {
    const int line = headings_[index].line, after = headings_.at(line) - index;  // so many in the same line come after it
    if (settings_.mode != Mode::Write) {
        if (!rendered_) render(true), index = headings_.at(line) - after;
        if (index < 0) return;
        preview_.scrollToHeading(index);
    }
    if (settings_.mode != Mode::Preview) {
        editor_.call(SCI_SETEMPTYSELECTION, uptr_t(editor_.call(SCI_POSITIONFROMLINE, uptr_t(line))));
        editor_.scrollToLine(line);
    }
    headings_.mark(index);  // near the end of the text it cannot come to the top
    SetFocus(settings_.mode == Mode::Preview ? preview_.window() : editor_.window());
}

// --- The two sides

void App::makeEditor() {
    if (editor_.exists()) return;
    editor_.create(window_, instance_);
    RevokeDragDrop(editor_.window());  // so that a file dropped here opens
    editor_.onChange = [this] {
        rendered_ = false;
        outdated_ = true;
        if (settings_.mode == Mode::Write && !finding_ && headings_.exists()) SetTimer(window_, kRender, kPause, nullptr);
        if (settings_.mode != Mode::Write || finding_) SetTimer(window_, kRender, UINT(std::clamp(renderMs_ * 4, 10.0, 400.0)), nullptr);
    };
    editor_.onSavePoint = [this] { title(); };
    editor_.onScroll = [this] { caretMoved_ = false, syncPreview(), markHeading(); };
    editor_.onCaret = [this] { caretMoved_ = true, markHeading(); };
    editor_.onLines = [this](int from, int by) { headings_.moveLines(from, by); };
    editor_.onZoom = [this](int steps) { if (steps != settings_.zoom) zoomTo(steps); };
    editor_.onFocus = [this] { nowActive(false); };
    editor_.setLooks(theme(), fonts::forWindow(true));
    if (dark_) SetWindowTheme(editor_.window(), L"DarkMode_Explorer", nullptr);
    editor_.setText(text_);
    editor_.setZoom(settings_.zoom);
    text_ = {};
}

void App::setMode(Mode mode) {
    modeIsLent_ = false;
    saveSoon();
    if (mode == settings_.mode && (mode == Mode::Preview || editor_.exists())) return;
    // The other side opens where this one is.
    const double line = settings_.mode == Mode::Preview || !editor_.exists() ? preview_.topLine() : editor_.topLine();
    const bool hadEditor = settings_.mode != Mode::Preview, hadPreview = settings_.mode != Mode::Write;
    if (mode != Mode::Preview) makeEditor();
    settings_.mode = mode;
    layOut();
    if (mode != Mode::Write) {
        if (!rendered_) render(true);
        if (!hadPreview) preview_.scrollToLine(line);
    }
    if (mode != Mode::Preview && !hadEditor) goToLine(line);
    previewActive_ = mode == Mode::Preview;
    SetFocus(mode == Mode::Preview ? preview_.window() : editor_.window());
    if (finding_) search(false);
}

// The caret comes along, or typing would jump back to where it was.
void App::goToLine(double line) {
    editor_.scrollToLine(line);
    editor_.call(SCI_SETEMPTYSELECTION, uptr_t(editor_.call(SCI_POSITIONFROMLINE, uptr_t(std::ceil(line)))));
    editor_.scrollToLine(line);
}

void App::render(bool sameText) {
    KillTimer(window_, kRender);
    const auto start = std::chrono::steady_clock::now();
    const std::string_view source = editor_.exists() ? editor_.text() : std::string_view(text_);
    Doc doc;
    try { doc = parseMarkdown(source); } catch (const std::bad_alloc&) {}  // too much for this computer: the text itself is still there
    const auto parsed = std::chrono::steady_clock::now();
    preview_.setDoc(std::move(doc), file_.named() ? folderOf(file_.path()) : L"", sameText);
    rendered_ = true;
    if (headings_.exists()) headings_.set(preview_.headings()), markHeading();
    updateHint();
    // The first time the fonts are read as well, which says nothing about the times to come.
    renderMs_ = std::chrono::duration<double, std::milli>((sameText ? std::chrono::steady_clock::now() : parsed) - start).count();
    const Leads leads = std::exchange(leads_, Leads::None);
    if (leads == Leads::Editor) syncPreview();
    if (leads == Leads::Preview) syncEditor();
}

void App::renew(bool sameText) {
    if (!sameText) headings_.clear();
    if (settings_.mode != Mode::Write) render(sameText);
    else if (headings_.exists()) readHeadings(true);
}

void App::syncPreview() {
    if (settings_.mode != Mode::Split) return;
    if (!rendered_) { leads_ = Leads::Editor; return; }
    const double line = editor_.topLine();
    if (line > 0 && editor_.atEnd()) preview_.scrollToEnd();
    else preview_.scrollToLine(line);
}

void App::syncEditor() {
    if (settings_.mode != Mode::Split) return;
    if (!rendered_) { leads_ = Leads::Preview; return; }
    const double line = preview_.topLine();
    if (line > 0 && preview_.atEnd()) editor_.scrollToEnd();
    else editor_.scrollToLine(line);
}

// --- Finding

void App::openFind() {
    finding_ = true;
    // What is selected is most likely what is looked for.
    if (editor_.exists() && settings_.mode != Mode::Preview && GetFocus() == editor_.window()) {
        const size_t from = editor_.selectionStart(), to = editor_.selectionEnd();
        const std::string chosen(editor_.text().substr(from, to - from));
        if (!chosen.empty() && chosen.size() < 200 && chosen.find_first_of("\r\n") == chosen.npos) SetWindowTextW(findBox_, widen(chosen).c_str());
    }
    layOut();
    ShowWindow(findBox_, SW_SHOWNA);
    SetFocus(findBox_);
    SendMessageW(findBox_, EM_SETSEL, 0, -1);
    search(false);
}

// --- Writing

void App::format(int c) {
    if (!editor_.exists() || settings_.mode == Mode::Preview || GetFocus() == findBox_) return;
    const size_t from = editor_.selectionStart(), to = editor_.selectionEnd();
    editor_.apply(c == CmdLink ? makeLink(editor_.text(), from, to) : toggleStars(editor_.text(), from, to, c == CmdBold ? 2 : 1));
    editor_.call(SCI_SCROLLCARET);
    SetFocus(editor_.window());
}

// A click on the box of a task writes its x into the text, as typing would: nothing is saved by it.
void App::toggleTask(uint32_t at) {
    if (!rendered_) return;  // the text has moved on; what was clicked may be elsewhere by now
    makeEditor();
    const std::string_view s = editor_.text();
    if (at < 1 || at + 1 >= s.size() || s[at - 1] != '[' || s[at + 1] != ']') return;
    editor_.put(at, s[at] == ' ' ? 'x' : ' ');
    render(true);
}

// The keys that belong to the text and need some help from here.
bool App::forText(const MSG& m) {
    const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;
    if (m.message != WM_KEYDOWN) return false;
    if (ctrl && !shift && !alt && m.hwnd != preview_.window() && (m.wParam == 'C' || m.wParam == 'X')) return copies(m.hwnd, m.wParam == 'X');  // the preview copies by itself
    if (!editor_.exists()) return false;
    if (m.wParam == VK_RETURN && !ctrl && !shift && m.hwnd == editor_.window()) return editor_.continueList();
    // The preview has no text of its own to undo, but a box may have been ticked there.
    if (ctrl && !shift && m.hwnd == preview_.window() && (m.wParam == 'Z' || m.wParam == 'Y')) return editor_.call(m.wParam == 'Z' ? SCI_UNDO : SCI_REDO), true;
    return false;
}

// Copies or cuts what is selected in the text or in a field, and says so when that was not possible. What was not copied is not cut
// away either.
bool App::copies(HWND from, bool cut) {
    DWORD a = 0, b = 0;
    if (from == editor_.window()) b = !editor_.call(SCI_GETSELECTIONEMPTY);
    else SendMessageW(from, EM_GETSEL, WPARAM(&a), LPARAM(&b));
    if (a == b) return false;
    const DWORD before = GetClipboardSequenceNumber();
    SendMessageW(from, WM_COPY, 0, 0);
    if (GetClipboardSequenceNumber() == before) clipboardIsBusy();
    else if (cut) SendMessageW(from, WM_CLEAR, 0, 0);
    return true;
}

// Windows makes signs below 32 of Ctrl and a key, and of Esc. Nobody sees them, and none may get into the text: whatever they are
// good for is done when the key goes down. Only the fields take their orders from these signs.
bool App::writesNothing(const MSG& m) const {
    if (m.message != WM_CHAR || (m.wParam >= L' ' && m.wParam != 0x7F) || m.wParam == L'\t' || m.wParam == L'\r') return false;
    const bool order = m.wParam == L'\b' || m.wParam == 'A' - 64 || m.wParam == 'C' - 64 || m.wParam == 'V' - 64 || m.wParam == 'X' - 64 || m.wParam == 'Z' - 64;
    return !order || m.hwnd != findBox_;
}

void App::closeFind() {
    if (!finding_) return;
    finding_ = false;
    ShowWindow(findBox_, SW_HIDE);
    preview_.find({});
    if (editor_.exists()) editor_.find({});
    layOut();
    toText();
}

// Side by side each side has matches of its own, and the count is that of the side in use.
void App::nowActive(bool preview) {
    if (previewActive_ == preview) return;
    previewActive_ = preview;
    if (finding_ && settings_.mode == Mode::Split) search(false);
}

void App::toText() { SetFocus(usesPreview() ? preview_.window() : editor_.window()); }

void App::giveFocus() {
    if (focus_ && IsWindowVisible(focus_)) SetFocus(focus_);
    else SetFocus(settings_.mode == Mode::Preview || !editor_.exists() ? preview_.window() : editor_.window());
}

void App::search(bool jump) {
    std::wstring s(size_t(GetWindowTextLengthW(findBox_)), 0);
    GetWindowTextW(findBox_, s.data(), int(s.size()) + 1);
    wanted_ = s;
    const size_t inPreview = settings_.mode != Mode::Write ? preview_.find(wanted_) : 0;
    const size_t inEditor = settings_.mode != Mode::Preview ? editor_.find(wanted_) : 0;
    matches_ = usesPreview() ? inPreview : inEditor;
    match_ = -1;
    reached_ = false;
    if (jump) findNext(0);
    else {
        match_ = usesPreview() ? preview_.nextMatch(-1, 0) : editor_.nextMatch(-1, 0);
        reached_ = !usesPreview() && editor_.isSelected(match_);
    }
    InvalidateRect(window_, nullptr, FALSE);
}

void App::findNext(int step) {
    if (!std::exchange(reached_, true) && step > 0) step = 0;  // the nearest one comes first
    if (usesPreview()) preview_.showMatch(match_ = preview_.nextMatch(match_, step));
    else {
        matches_ = editor_.find(wanted_);  // the text may be another one by now
        if (match_ >= int(matches_)) match_ = -1;
        editor_.showMatch(match_ = editor_.nextMatch(match_, step));
    }
    InvalidateRect(window_, nullptr, FALSE);
}

// --- Files

int App::ask(const wchar_t* question, const std::wstring& name, const wchar_t* details, std::vector<const wchar_t*> answers, PCWSTR icon) {
    const std::wstring head = filled(question, name);
    std::vector<TASKDIALOG_BUTTON> buttons;
    for (size_t i = 0; i < answers.size(); ++i) buttons.push_back({i + 1 == answers.size() ? IDCANCEL : int(i) + 1000, answers[i]});
    TASKDIALOGCONFIG c{sizeof c};
    c.hwndParent = window_;
    c.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW | TDF_SIZE_TO_CONTENT;
    c.pszWindowTitle = kName;
    c.pszMainIcon = icon;
    c.pszMainInstruction = head.c_str();
    c.pszContent = details;
    c.cButtons = UINT(buttons.size());
    c.pButtons = buttons.data();
    int chosen = IDCANCEL;
    const Asking asking(*this);
    TaskDialogIndirect(&c, &chosen, nullptr, nullptr);
    return chosen >= 1000 ? chosen - 1000 : -1;
}

void App::tell(const wchar_t* message, const std::wstring& path, const wchar_t* details) {
    ask(message, nameOf(path), details, {L"Close"}, TD_WARNING_ICON);
}

// That a file cannot be opened is said in the window: while it is empty in the middle of the preview, where it stays, and else like
// everything there is to say.
void App::cannotOpen(DiskFile::Result why, const std::wstring& path, const wchar_t* details) {
    if (empty()) {
        trouble_ = why;
        troubleWith_ = nameOf(path);
        updateHint();
        if (settings_.mode != Mode::Write) return;
    }
    notice(filled(problem(why), nameOf(path)) + (details ? std::wstring(L". ") + details : L""));
}

// Looked up anew: between two looks a second can pass, and much more while another program is in front.
bool App::nowhereElse() {
    if (blank()) return false;
    checkDisk();
    return disk_ == DiskFile::State::Missing;
}

bool App::mayLeave() {
    const bool gone = nowhereElse();
    if (!gone && !dirty()) return true;
    const wchar_t* const question = gone ? L"\"%s\" is no longer on disk" : L"Save the changes to \"%s\"?";
    const wchar_t* const details = gone ? L"Unless it was moved to another drive, your text is nowhere else. Without saving it is lost." : L"Without saving they are lost.";
    switch (ask(question, shownName(), details, {L"Save", L"Don't save", L"Cancel"}, nullptr)) {
        case 0: return save() && !dirty();
        case 1: return true;
        default: return false;
    }
}

void App::leave() {
    WINDOWPLACEMENT w{sizeof w};
    GetWindowPlacement(window_, &w);
    const RECT& r = w.rcNormalPosition;
    settings_.place = {r.left, r.top, r.right - r.left, r.bottom - r.top};
    settings_.maximized = w.showCmd == SW_SHOWMAXIMIZED || (w.showCmd == SW_SHOWMINIMIZED && (w.flags & WPF_RESTORETOMAXIMIZED));
    ShowWindow(window_, SW_HIDE);  // gone at once
    saveSettings();
    PostQuitMessage(0);
}

void App::saveSettings() {
    KillTimer(window_, kSave);
    Settings s = settings_;
    if (modeIsLent_) s.mode = Mode::Preview;
    settingsFile_.save(s);
}

const wchar_t* problem(DiskFile::Result r) {
    switch (r) {
        case DiskFile::Result::Missing: return L"\"%s\" is not there";
        case DiskFile::Result::NotText: return L"\"%s\" is not a text file";
        case DiskFile::Result::TooLarge: return L"\"%s\" is too large";
        default: return L"\"%s\" cannot be read";
    }
}

bool App::open(const std::wstring& path, double line) {
    if (!mayLeave()) return false;
    std::string text;
    if (const auto r = file_.read(path, text); r != DiskFile::Result::Ok) {
        cannotOpen(r, path);
        if (r == DiskFile::Result::Missing) settingsFile_.dropRecent(path);  // only now that it was said
        return false;
    }
    disk_ = DiskFile::State::Same;
    if (modeIsLent_) setMode(Mode::Preview);  // now there is something to look at
    if (editor_.exists()) editor_.setText(text);
    else text_ = std::move(text);
    rendered_ = false;
    renew(false);
    if (line > 0) {
        preview_.scrollToLine(line);
        if (editor_.exists()) goToLine(line);
    }
    title();
    layOut();
    if (finding_) search(false);
    settingsFile_.addRecent(path);
    return true;
}

void App::openDialog() {
    wchar_t path[32768] = L"";
    std::wstring filter = std::wstring(L"Markdown files") + L'\0' + L"*.md;*.markdown" + L'\0' + L"All files" + L'\0' + L"*.*" + L'\0';
    const std::wstring folder = file_.named() ? folderOf(file_.path()) : L"";
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = window_;
    o.lpstrFilter = filter.c_str();
    o.lpstrFile = path;
    o.nMaxFile = DWORD(std::size(path));
    o.lpstrInitialDir = folder.empty() ? nullptr : folder.c_str();
    o.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_EXPLORER;
    const bool chosen = [&] { const Asking asking(*this); return GetOpenFileNameW(&o); }();
    if (chosen) openNew(path);
}

void App::openNew(const std::wstring& path) {
    if (!open(path)) return;
    visits_ = {{path, 0}};
    visit_ = 0;
}

void App::openRecent(int index) {
    if (index < int(menuFiles_.size())) openNew(menuFiles_[size_t(index)]);
}

bool App::store(const std::wstring& path) {
    const Encoding before = file_.encoding();
    const bool moved = !sameFile(path, file_.path());
    if (!file_.write(path, text())) {
        tell(L"\"%s\" cannot be saved", path, L"Your text is still here. Try another place with Save as.");
        return false;
    }
    if (editor_.exists()) editor_.saved();
    disk_ = DiskFile::State::Same;
    if (moved) {
        settingsFile_.addRecent(path);
        visits_ = {{path, 0}};
        visit_ = 0;
        rendered_ = false;
        if (settings_.mode != Mode::Write) render(true);
        if (finding_) search(false);
    }
    if (file_.encoding() != before) notice(L"Saved as UTF-8");
    title();
    layOut();
    return true;
}

bool App::save() {
    if (!file_.named()) return dirty() ? saveAs() : (notice(L"Nothing to save"), true);
    checkDisk(true);
    if (!canSave()) return notice(L"Nothing to save"), true;
    if (canRefresh()) {
        const int answer = ask(L"\"%s\" has changed on disk since you opened it", shownName(),
                               L"Saving writes your text over it, and what changed on disk is lost.",
                               {L"Write over it", L"Take the one on disk", L"Cancel"}, TD_WARNING_ICON);
        if (answer == 1) takeFromDisk();
        if (answer != 0) return false;
    }
    return store(file_.path());
}

bool App::saveAs() {
    wchar_t path[32768] = L"";
    wcscpy_s(path, file_.named() ? file_.path().c_str() : L"");
    std::wstring filter = std::wstring(L"Markdown files") + L'\0' + L"*.md;*.markdown" + L'\0' + L"All files" + L'\0' + L"*.*" + L'\0';
    OPENFILENAMEW o{sizeof o};
    o.hwndOwner = window_;
    o.lpstrFilter = filter.c_str();
    o.lpstrFile = path;
    o.nMaxFile = DWORD(std::size(path));
    o.lpstrDefExt = L"md";
    o.Flags = OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY | OFN_NOCHANGEDIR | OFN_EXPLORER | OFN_PATHMUSTEXIST;
    const bool chosen = [&] { const Asking asking(*this); return GetSaveFileNameW(&o); }();
    return chosen && store(path);
}

void App::refresh() {
    checkDisk(true);
    if (disk_ == DiskFile::State::Missing) return cannotOpen(DiskFile::Result::Missing, file_.path(), L"Your text is still here. Save writes it there again.");
    if (!canRefresh()) {
        if (file_.named() && settings_.mode != Mode::Write) preview_.reload();  // the pictures may be other ones all the same
        return notice(L"Nothing new on disk");
    }
    if (dirty() && ask(L"Read \"%s\" from disk again?", shownName(),
                       L"You have changes that are not saved. The text on disk takes their place; Undo brings them back.",
                       {L"Refresh", L"Cancel"}, TD_WARNING_ICON) != 0) return;
    takeFromDisk();
}

void App::takeFromDisk() {
    std::string text;
    if (const auto r = file_.read(file_.path(), text); r != DiskFile::Result::Ok) return cannotOpen(r, file_.path());
    disk_ = DiskFile::State::Same;
    if (editor_.exists()) {
        editor_.replaceText(text);
        editor_.saved();
    } else text_ = std::move(text);
    rendered_ = false;
    renew(true);
    if (settings_.mode != Mode::Write) preview_.reload();  // the pictures may be other ones too
    title();
    layOut();
    if (finding_) search(false);
}

// Looks whether another program changed the file. Runs when the window comes to the front, once a second while it is there,
// and before anything that depends on it.
void App::checkDisk(bool sure) {
    const std::wstring before = file_.path();
    setDisk(file_.state(sure));
    if (file_.path() != before) nowAt(before);
}

// The open file has another name or place than before: everything goes on under the new one.
void App::nowAt(const std::wstring& before) {
    const std::wstring& now = file_.path();
    settingsFile_.dropRecent(before);
    settingsFile_.addRecent(now);
    for (Visit& v : visits_) if (sameFile(v.path, before)) v.path = now;
    if (folderOf(now) != folderOf(before)) {  // pictures and links are looked for beside it
        rendered_ = false;
        if (settings_.mode != Mode::Write) render(true);
        if (finding_) search(false);
    }
    title();
}

void App::setDisk(DiskFile::State state) {
    if (state == disk_) return;
    disk_ = state;
    layOut();
}

// A server that does not answer would hold up the whole window: there it is not asked every second.
bool App::onNetwork() const { return file_.path().starts_with(L"\\\\") || GetDriveTypeW(file_.path().substr(0, 3).c_str()) == DRIVE_REMOTE; }

void App::go(int step) {
    const size_t to = visit_ + size_t(step);
    if (to >= visits_.size()) return;
    const double line = settings_.mode == Mode::Write ? editor_.topLine() : preview_.topLine();
    const Visit target = visits_[to];
    if (!open(target.path, target.line)) return;
    visits_[visit_].line = line;
    visit_ = to;
}

// A heading or a named place in this text. `#` and `#top` lead to its beginning, as they do in a browser.
void App::goToPlace(const std::wstring& name) {
    if (!preview_.scrollToAnchor(name)) {
        if (!name.empty() && _wcsicmp(name.c_str(), L"top") != 0) return notice(filled(L"\"%s\" is not there", name));
        preview_.scrollToLine(0);
    }
    if (settings_.mode == Mode::Split) goToLine(preview_.topLine());
    syncEditor();
}

void App::follow(const std::wstring& target) {
    if (target.empty()) return notice(L"This link leads nowhere");
    const size_t hash = target.find(L'#');
    const std::wstring part = hash == target.npos ? L"" : withoutPercents(target.substr(hash + 1));
    if (hash == 0) return goToPlace(part);
    for (const wchar_t* web : {L"https://", L"http://", L"mailto:"})
        if (_wcsnicmp(target.c_str(), web, wcslen(web)) == 0) {
            if (const std::wstring address = harmless(target); !onlyTold(address)) ShellExecuteW(window_, L"open", address.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return;
        }
    const std::wstring path = linkedFile(file_.named() ? folderOf(file_.path()) : L"", target);
    if (path.empty()) return notice(filled(L"\"%s\" cannot be opened", target));
    if (sameFile(path, file_.path())) return goToPlace(part);  // it is open already
    const DWORD attributes = GetFileAttributesW(path.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES) return cannotOpen(DiskFile::Result::Missing, path);
    const size_t dot = path.find_last_of(L'.');
    const std::wstring kind = dot == path.npos ? L"" : path.substr(dot);
    if (!(attributes & FILE_ATTRIBUTE_DIRECTORY) && (_wcsicmp(kind.c_str(), L".md") == 0 || _wcsicmp(kind.c_str(), L".markdown") == 0)) {
        const double line = preview_.topLine();
        if (!open(path)) return;
        if (visits_.empty()) visits_ = {{path, 0}};  // there is no way back to a text without a file
        else {
            visits_[visit_].line = line;
            visits_.resize(visit_ + 1);
            visits_.push_back({path, 0});
            ++visit_;
        }
        if (!part.empty()) goToPlace(part);
        return;
    }
    // A document must not be able to start a program: anything else is only shown in its folder.
    explore(path, attributes & FILE_ATTRIBUTE_DIRECTORY);
}

void App::showInFolder() {
    if (!file_.named()) return;
    checkDisk();
    if (GetFileAttributesW(file_.path().c_str()) == INVALID_FILE_ATTRIBUTES) return cannotOpen(DiskFile::Result::Missing, file_.path());
    explore(file_.path(), false);
}

// In a test nothing appears in Explorer or in the browser: what they would have been given is written out instead.
bool App::onlyTold(const std::wstring& what) const {
    const std::string line = narrow(what) + "\n";
    DWORD done;
    return onlyTells_ && (WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), line.data(), DWORD(line.size()), &done, nullptr), true);
}

void App::explore(const std::wstring& path, bool folder) {
    const std::wstring where = (folder ? L"\"" : L"/select,\"") + path + L"\"";
    if (onlyTold(where)) return;
    // With its whole path: by its name alone, one that lies beside the document would be started.
    wchar_t windows[MAX_PATH];
    if (!GetSystemWindowsDirectoryW(windows, MAX_PATH)) return;
    ShellExecuteW(window_, nullptr, (std::wstring(windows) + L"\\explorer.exe").c_str(), where.c_str(), nullptr, SW_SHOWNORMAL);
}

// --- Commands and messages

void App::command(int c) {
    switch (c) {
        case CmdOpen: openDialog(); break;
        case CmdSave: save(); break;
        case CmdSaveAs: saveAs(); break;
        case CmdRefresh: refresh(); break;
        case CmdWrite: setMode(Mode::Write); break;
        case CmdSplit: setMode(Mode::Split); break;
        case CmdPreview: setMode(Mode::Preview); break;
        case CmdFind: finding_ && GetFocus() == findBox_ ? closeFind() : openFind(); break;
        case CmdHeadings: toggleHeadings(); break;
        case CmdBold:
        case CmdItalic:
        case CmdLink: format(c); break;
        case CmdFeatures: showFeatures(); break;
        case CmdShowInFolder: showInFolder(); break;
        case CmdRecentClear: settingsFile_.clearRecent(); break;
        case CmdFindNext: findNext(1); break;
        case CmdFindBefore: findNext(-1); break;
        case CmdFindClose: closeFind(); break;
        case CmdBack: go(-1); break;
        case CmdForward: go(1); break;
        case CmdMenu: showMenu(); break;
        case CmdZoomIn: zoomTo(settings_.zoom + 1); break;
        case CmdZoomOut: zoomTo(settings_.zoom - 1); break;
        case CmdZoomReset: zoomTo(0); break;
        case CmdCheckDisk: checkDisk(); break;
        default:
            if (c >= CmdRecent && c < CmdRecent + int(kRecentFiles)) return openRecent(c - CmdRecent);
    }
}

bool App::key(const MSG& m) {
    const bool down = m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN;
    const bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0, alt = GetKeyState(VK_MENU) < 0;
    int c = down ? commandFor(unsigned(m.wParam), ctrl, shift, alt) : 0;
    const bool held = down && (m.lParam & (1 << 30));  // it was down already
    if (featuresWindow_.owns(m.hwnd)) return c == CmdFeatures ? held || (command(c), true) : featuresWindow_.key(m);
    if (!down) return writesNothing(m);
    if (!c && !ctrl && !alt) {
        if (m.wParam == VK_ESCAPE && finding_ && m.hwnd != headings_.window()) c = CmdFindClose;
        if (m.wParam == VK_RETURN && m.hwnd == findBox_) c = shift ? CmdFindBefore : CmdFindNext;
    }
    if (!c) return forText(m);
    if (!held || repeats(c)) command(c);
    if (c == CmdHeadings && headings_.exists()) SetFocus(headings_.window());
    return true;
}

LRESULT CALLBACK App::proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_NCCREATE) {
        auto* app = static_cast<App*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        app->window_ = w;
        SetWindowLongPtrW(w, GWLP_USERDATA, LONG_PTR(app));
    }
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    return app ? app->handle(m, wp, lp) : DefWindowProcW(w, m, wp, lp);
}

LRESULT App::handle(UINT m, WPARAM wp, LPARAM lp) {
    const POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    auto buttonAt = [&](POINT at) {
        for (const Button& b : buttons_)
            if (PtInRect(&b.place, at)) return b.command;
        return 0;
    };
    switch (m) {
        case WM_PAINT: {
            PAINTSTRUCT ps;
            const HDC dc = BeginPaint(window_, &ps);
            drawBar(dc);
            if (settings_.mode == Mode::Split) {
                const int x = roomForText() * settings_.split / 100;
                const RECT line{x, barHeight(), x + dip(5), 32767};
                SetDCBrushColor(dc, theme().bar);
                FillRect(dc, &line, HBRUSH(GetStockObject(DC_BRUSH)));
            }
            EndPaint(window_, &ps);
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) layOut();
            else said_.hide();
            return 0;
        case WM_MOVE: showNotice(); return 0;
        case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {dip(680), dip(260)}; return 0;
        case WM_DPICHANGED: {
            dpi_ = HIWORD(wp);
            tip_.hide();
            makeBarFonts();
            headings_.setLooks(theme(), dpi_, font_);
            applyZoom(settings_.zoom);
            const RECT* r = reinterpret_cast<RECT*>(lp);
            if (!placing_) SetWindowPos(window_, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            layOut();
            PostMessageW(window_, kNewDpi, 0, 0);
            return 0;
        }
        case kNewDpi:  // Scintilla hears of it only after this window
            if (editor_.exists()) editor_.setZoom(settings_.zoom);
            return 0;
        case kTestScale: {  // Windows lets no other program send the real message
            if (!onlyTells_ || wp < 96 || wp > 480) return 0;
            const int before = int(dpi_);
            for (const HWND w : {window_, featuresWindow_.window()}) {
                if (!w) continue;
                RECT r;
                GetWindowRect(w, &r);
                r.right = r.left + MulDiv(r.right - r.left, int(wp), before);
                r.bottom = r.top + MulDiv(r.bottom - r.top, int(wp), before);
                SendMessageW(w, WM_DPICHANGED, MAKEWPARAM(wp, wp), LPARAM(&r));
            }
            return 0;
        }
        case WM_NOTIFY:
            if (editor_.exists() && reinterpret_cast<NMHDR*>(lp)->hwndFrom == editor_.window()) editor_.notify(*reinterpret_cast<SCNotification*>(lp));
            return 0;
        case WM_COMMAND:
            if (lp && HWND(lp) == findBox_) {
                if (HIWORD(wp) == EN_CHANGE && finding_) search(true);
                return 0;
            }
            if (!lp && !asking_) command(LOWORD(wp));
            return 0;
        case WM_MOUSEWHEEL:  // over the bar; each side has a wheel of its own
            if (!(GET_KEYSTATE_WPARAM(wp) & MK_CONTROL)) break;
            wheel_ += GET_WHEEL_DELTA_WPARAM(wp);
            if (const int steps = wheel_ / WHEEL_DELTA) {
                wheel_ -= steps * WHEEL_DELTA;
                zoomTo(settings_.zoom + steps);
            }
            return 0;
        case WM_CTLCOLOREDIT:
            SetTextColor(HDC(wp), theme().text);
            SetBkColor(HDC(wp), theme().back);
            SetDCBrushColor(HDC(wp), theme().back);
            return LRESULT(GetStockObject(DC_BRUSH));
        case WM_ACTIVATE:
            if (LOWORD(wp) != WA_INACTIVE) {
                checkDisk();
                SetCoalescableTimer(window_, kWatch, 1000, nullptr, 300);
                showNotice();
                if (!GetFocus() || GetFocus() == window_) giveFocus();
            } else {
                KillTimer(window_, kWatch);
                tip_.hide();  // they would lie over the other program
                headings_.hideTip();
                if (!featuresWindow_.owns(HWND(lp))) said_.hide();
                if (const HWND had = GetFocus(); had && IsChild(window_, had)) focus_ = had;
            }
            return 0;
        case WM_SETFOCUS: giveFocus(); return 0;
        case WM_SETTINGCHANGE:
            if (lp && wcscmp(reinterpret_cast<const wchar_t*>(lp), L"ImmersiveColorSet") == 0 && windowsIsDark() != dark_) {
                dark_ = !dark_;
                applyTheme();
            }
            return 0;
        case WM_DROPFILES: {
            const HDROP drop = HDROP(wp);
            std::wstring path(size_t(DragQueryFileW(drop, 0, nullptr, 0)), 0);
            DragQueryFileW(drop, 0, path.data(), UINT(path.size()) + 1);
            DragFinish(drop);
            SetForegroundWindow(window_);
            if (!path.empty() && !asking_) openNew(path);
            return 0;
        }
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT && HWND(wp) == window_) {
                POINT at;
                GetCursorPos(&at);
                ScreenToClient(window_, &at);
                SetCursor(LoadCursorW(nullptr, at.y >= barHeight() ? IDC_SIZEWE : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE: {
            if (splitting_) {
                const int part = std::clamp(int(p.x) * 100 / std::max(1, roomForText()), 10, 90);
                if (part != settings_.split) {
                    settings_.split = part;
                    layOut();
                    UpdateWindow(window_);
                }
                return 0;
            }
            const int now = buttonAt(p);
            if (now != hot_ || (pressed_ && over_ != (now == pressed_))) {
                hot_ = now;
                over_ = now == pressed_;
                const RECT bar{0, 0, 32767, barHeight()};
                InvalidateRect(window_, &bar, FALSE);
                if (tip_.shown()) now ? showTip(now) : tip_.hide();
                tracking_ = false;  // the time until its tip begins
            }
            if (!tracking_) {
                TRACKMOUSEEVENT t{sizeof t, TME_LEAVE | TME_HOVER, window_, GetDoubleClickTime()};  // as long as Windows waits with its own
                tracking_ = TrackMouseEvent(&t);
            }
            return 0;
        }
        case WM_MOUSEHOVER:
            if (const int now = buttonAt(p); now && !pressed_ && !asking_ && !menuOpen_) showTip(now);
            return 0;
        case WM_MOUSELEAVE: {
            tracking_ = false;
            hot_ = 0;
            tip_.hide();
            const RECT bar{0, 0, 32767, barHeight()};
            InvalidateRect(window_, &bar, FALSE);
            return 0;
        }
        case WM_LBUTTONDOWN:
            tip_.hide();
            pressed_ = buttonAt(p);
            if (pressed_ == CmdSave || pressed_ == CmdRefresh) checkDisk();
            if (isOff(pressed_)) return pressed_ = 0;
            if (!pressed_ && p.y >= barHeight() && settings_.mode == Mode::Split) splitting_ = true;
            if (pressed_ == CmdMenu) {
                pressed_ = 0;
                // A click on the button of the open menu closes it and then comes here: that was all it was for.
                if (GetTickCount64() - menuClosed_ > 100) command(CmdMenu);
                return 0;
            }
            over_ = true;
            SetCapture(window_);
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_LBUTTONUP: {
            const int c = pressed_;
            if (std::exchange(splitting_, false)) saveSoon();
            pressed_ = 0;
            ReleaseCapture();
            InvalidateRect(window_, nullptr, FALSE);
            if (c && buttonAt(p) == c) command(c);
            return 0;
        }
        case WM_CAPTURECHANGED:  // something else took the mouse: nothing is pressed any more
            if (std::exchange(splitting_, false)) saveSoon();
            pressed_ = 0;
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU && !lp) return 0;  // Alt alone would go to a menu bar, and there is none
            break;
        case WM_TIMER:
            if (wp == kRender) {
                KillTimer(window_, kRender);
                if (settings_.mode != Mode::Write) render(true);
                else if (headings_.exists()) readHeadings(false);
                if (finding_) search(false);
            }
            if (wp == kWatch && !asking_ && file_.named() && !onNetwork()) checkDisk();
            if (wp == kSave) saveSettings();
            if (wp == kTip) KillTimer(window_, kTip), tip_.hide();
            if (wp == kNotice) {
                KillTimer(window_, kNotice);
                notice_.clear();
                said_.hide();
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        case kHeadingsRead: takeHeadings(wp); return 0;
        case WM_QUERYENDSESSION:
            // Setup asks this way before it replaces the program. It does not wait for people, so it gets its answer at once.
            if (lp & ENDSESSION_CLOSEAPP) return !atStake() && !asking_;
            return !atStake() || (!asking_ && mayLeave());
        case WM_ENDSESSION:
            // Setup may have been told that nothing is unsaved just before a letter was typed.
            if (wp && !((lp & ENDSESSION_CLOSEAPP) && atStake())) leave();
            return 0;
        case WM_CLOSE:
            if (!asking_ && mayLeave()) leave();
            return 0;
        default: break;
    }
    return DefWindowProcW(window_, m, wp, lp);
}

double sinceStart() {
    FILETIME made, a, b, c, now;
    GetProcessTimes(GetCurrentProcess(), &made, &a, &b, &c);
    GetSystemTimePreciseAsFileTime(&now);
    auto ticks = [](const FILETIME& f) { return double(uint64_t(f.dwHighDateTime) << 32 | f.dwLowDateTime); };
    return (ticks(now) - ticks(made)) / 1e4;
}

int App::run(HINSTANCE instance, int show, int count, wchar_t** args) {
    instance_ = instance;
    settings_ = settingsFile_.load();
    dark_ = windowsIsDark();

    // The tests' own words: --bench shows the first picture, prints how long it took and leaves.
    bool bench = false;
    std::wstring path;
    for (int i = 1; i < count; ++i) {
        const std::wstring a = args[i];
        if (a == L"--bench") bench = true;
        else if (a == L"--dark" || a == L"--light") dark_ = a == L"--dark";
        else if (a == L"--no-explorer") onlyTells_ = true;
        else if (a == L"--own-font") fonts::leaveWindowsOut();
        else if (a == L"--quiet") show = SW_SHOWNOACTIVATE;
        else if (path.empty()) path = fullPath(a);
    }
    // Not in the document's folder: that would keep it from being renamed, and nothing should be looked for there.
    wchar_t windows[MAX_PATH];
    if (GetSystemWindowsDirectoryW(windows, MAX_PATH)) SetCurrentDirectoryW(windows);

    std::string text;
    DiskFile::Result result = DiskFile::Result::Ok;
    if (!path.empty()) result = file_.read(path, text);
    if (file_.named()) visits_ = {{path, 0}};
    else if (settings_.mode == Mode::Preview) settings_.mode = Mode::Split, modeIsLent_ = true;  // there is nothing to look at yet
    std::jthread helper;
    if (settings_.mode != Mode::Preview) {
        std::wstring letters = widen(text.data(), std::min<size_t>(text.size(), 4000));  // about what the first picture shows
        letters += L"0123456789";
        std::sort(letters.begin(), letters.end());
        letters.erase(std::unique(letters.begin(), letters.end()), letters.end());
        std::erase_if(letters, [](wchar_t l) { return l <= L' ' || l > 0x24f; });
        helper = fonts::prepare(letters, int(std::lround((kNormalSize + settings_.zoom) * double(GetDpiForSystem()) / 72)));
    }
    text_ = std::move(text);

    WNDCLASSEXW c{sizeof c};
    c.lpfnWndProc = proc;
    c.hInstance = instance;
    c.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.lpszClassName = L"SimpleMarkdownEditor";
    RegisterClassExW(&c);
    CreateWindowExW(WS_EX_ACCEPTFILES, c.lpszClassName, kName, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
                    nullptr, nullptr, instance, this);
    if (!window_) return 1;
    dpi_ = GetDpiForWindow(window_);
    const BOOL yes = TRUE;
    DwmSetWindowAttribute(window_, DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);  // appear and vanish at once
    findBox_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 0, 0, window_, HMENU(INT_PTR(kFindBox)), instance, nullptr);

    preview_.onScroll = [this] { caretMoved_ = false, syncEditor(), markHeading(); };
    preview_.onPlace = [this] { markHeading(); };
    preview_.onLink = [this](const std::wstring& target) { follow(target); };
    preview_.onZoom = [this](int steps) { zoomTo(settings_.zoom + steps); };
    preview_.onTask = [this](uint32_t at) { toggleTask(at); };
    preview_.onFocus = [this] { nowActive(true); };
    preview_.onBusy = [this] { clipboardIsBusy(); };
    preview_.onHintClick = [this] { if (!asking_) command(CmdOpen); };
    preview_.create(window_, instance);
    makeBarFonts();
    if (settings_.mode != Mode::Preview) makeEditor();
    applyZoom(settings_.zoom);
    applyTheme();
    title();

    WINDOWPLACEMENT place{sizeof place};
    GetWindowPlacement(window_, &place);
    RECT& r = place.rcNormalPosition;
    const auto& last = settings_.place;
    RECT wanted{last[0], last[1], last[0] + last[2], last[1] + last[3]};
    if (last[2] && MonitorFromRect(&wanted, MONITOR_DEFAULTTONULL)) r = wanted;
    else {
        MONITORINFO m{sizeof m};
        GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTOPRIMARY), &m);
        const LONG width = std::min<LONG>(dip(1060), m.rcWork.right - m.rcWork.left), height = std::min<LONG>(dip(800), m.rcWork.bottom - m.rcWork.top);
        // Counted from the corner of the part of the screen that is free.
        r.left = std::clamp(r.left, m.rcMonitor.left, m.rcMonitor.left + (m.rcWork.right - m.rcWork.left) - width);
        r.top = std::clamp(r.top, m.rcMonitor.top, m.rcMonitor.top + (m.rcWork.bottom - m.rcWork.top) - height);
        r = {r.left, r.top, r.left + width, r.top + height};
    }
    // Explorer says how the window is to be shown, a command line mostly does not. A shortcut may ask for a minimized one: that is
    // maximized once it is brought back.
    place.showCmd = UINT(settings_.maximized && (show == SW_SHOWNORMAL || show == SW_SHOWDEFAULT) ? SW_SHOWMAXIMIZED : show);
    if (settings_.maximized && (show == SW_SHOWMINIMIZED || show == SW_MINIMIZE || show == SW_SHOWMINNOACTIVE)) place.flags |= WPF_RESTORETOMAXIMIZED;
    // Everything is in its place before the window is seen.
    if (settings_.headings) makeHeadings();
    renew(false);
    showDrawn(window_, [&] {
        placing_ = true;
        SetWindowPlacement(window_, &place);
        placing_ = false;
        layOut();
    });
    if (bench) {
        GdiFlush();
        const double ms = sinceStart();
        PROCESS_MEMORY_COUNTERS_EX m{sizeof m};
        K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof m);
        char line[100];
        const int n = std::snprintf(line, sizeof line, "%.1f ms %.1f MB private %.1f MB working set\n", ms, double(m.PrivateUsage) / 1048576, double(m.WorkingSetSize) / 1048576);
        DWORD done;
        WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), line, DWORD(n), &done, nullptr);
        PostMessageW(window_, WM_CLOSE, 0, 0);
    }
    if (result != DiskFile::Result::Ok) cannotOpen(result, path);
    else if (file_.named()) settingsFile_.addRecent(path);  // only now that the window is there

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        if (key(m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    int count = 0;
    wchar_t** args = CommandLineToArgvW(GetCommandLineW(), &count);
    static App* const app = new App;  // Windows takes everything back at the end faster than we could
    ExitProcess(UINT(app->run(instance, show, count, args)));
}
