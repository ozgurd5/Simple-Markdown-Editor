#include "features_window.h"

#include <dwmapi.h>
#include <uxtheme.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include "features.h"
#include "fonts.h"
#include "keys.h"
#include "show.h"

namespace {

constexpr float kWidth = 720, kHeight = 620, kEdge = 22, kBetween = 20;

}  // namespace

int FeaturesWindow::dip(float v) const { return int(std::lround(v * float(dpi_) / 96)); }

void FeaturesWindow::open(HWND owner, HINSTANCE instance, const Theme& theme, UINT dpi) {
    static bool known = false;
    if (!known) {
        WNDCLASSEXW c{sizeof c};
        c.lpfnWndProc = proc;
        c.hInstance = instance;
        c.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
        c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        c.lpszClassName = L"SimpleMarkdownFeatures";
        known = RegisterClassExW(&c) != 0;
    }
    dpi_ = dpi;
    constexpr DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_VSCROLL;
    CreateWindowExW(0, L"SimpleMarkdownFeatures", L"Features", style, 0, 0, 0, 0, owner, nullptr, instance, this);
    if (!window_) return;
    scroll_ = wheel_ = 0;

    // In the middle of its owner, and whole on the screen.
    RECT o, r{0, 0, dip(kWidth), dip(kHeight)};
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi_);
    GetWindowRect(owner, &o);
    const SIZE s{r.right - r.left, r.bottom - r.top};
    placeWhole(window_, (o.left + o.right - s.cx) / 2, (o.top + o.bottom - s.cy) / 2, s, MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST));
    update(theme);
    const BOOL yes = TRUE;
    DwmSetWindowAttribute(window_, DWMWA_TRANSITIONS_FORCEDISABLED, &yes, sizeof yes);
    showDrawn(window_, [&] { ShowWindow(window_, GetForegroundWindow() == owner ? SW_SHOW : SW_SHOWNOACTIVATE); });
    SetFocus(window_);
}

void FeaturesWindow::close() {
    if (window_) DestroyWindow(window_);
}

void FeaturesWindow::makeFonts() {
    for (const HFONT f : {font_, strong_}) if (f) DeleteObject(f);
    const std::wstring face = fonts::forWindow(true);
    font_ = CreateFontW(-dip(13), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face.c_str());
    strong_ = CreateFontW(-dip(15), 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face.c_str());
}

void FeaturesWindow::update(const Theme& theme) {
    if (!window_) return;
    theme_ = &theme;
    const BOOL dark = theme.dark;
    DwmSetWindowAttribute(window_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof dark);
    if (IsWindowVisible(window_)) {
        const BOOL active = GetActiveWindow() == window_ && GetForegroundWindow() == window_;
        SendMessageW(window_, WM_NCACTIVATE, !active, 0);
        SendMessageW(window_, WM_NCACTIVATE, active, 0);
    }
    SetWindowTheme(window_, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    makeFonts();
    layOut();
}

void FeaturesWindow::layOut() {
    RECT c;
    GetClientRect(window_, &c);
    const HDC dc = GetDC(window_);
    const HGDIOBJ old = SelectObject(dc, font_);
    auto widthOf = [&](const std::wstring& s) {
        SIZE size{};
        GetTextExtentPoint32W(dc, s.c_str(), int(s.size()), &size);
        return int(size.cx);
    };
    auto wrap = [&](const std::wstring& s, int width) {
        std::vector<std::wstring> lines(1);
        for (size_t at = 0; at < s.size();) {
            const size_t end = std::min(s.find(L' ', at), s.size());
            const std::wstring word = s.substr(at, end - at), longer = lines.back().empty() ? word : lines.back() + L' ' + word;
            if (lines.back().empty() || widthOf(longer) <= width) lines.back() = longer;
            else lines.push_back(word);
            at = end + 1;
        }
        return lines;
    };
    TEXTMETRICW t;
    GetTextMetricsW(dc, &t);
    high_ = t.tmHeight + dip(3);

    std::vector<std::wstring> names;
    column_ = 0;
    for (const Feature& f : kFeatures) {
        std::wstring name;
        for (const int command : f.commands)
            if (command) name += (name.empty() ? L"" : L" / ") + shownKey(command);
        if (f.name) name += (name.empty() ? L"" : L" / ") + std::wstring(f.name);
        if (f.text) column_ = std::max(column_, widthOf(name));
        names.push_back(name);
    }
    const int room = std::max(dip(200), int(c.right) - 2 * dip(kEdge));
    column_ = std::min(column_, room * 36 / 100);

    lines_.clear();
    int y = dip(14);
    for (size_t i = 0; i < names.size(); ++i) {
        const Feature& f = kFeatures[i];
        if (!f.text) {
            if (i) y += dip(10);
            lines_.push_back({names[i], L"", y, dip(28), true});
            y += dip(28);
            continue;
        }
        const auto left = wrap(names[i], column_), right = wrap(f.text, room - column_ - dip(kBetween));
        for (size_t k = 0; k < std::max(left.size(), right.size()); ++k, y += high_)
            lines_.push_back({k < left.size() ? left[k] : L"", k < right.size() ? right[k] : L"", y, high_, false});
        y += dip(7);
    }
    all_ = y + dip(8);
    SelectObject(dc, old);
    ReleaseDC(window_, dc);
    scrollTo(scroll_);
    InvalidateRect(window_, nullptr, FALSE);
}

void FeaturesWindow::scrollTo(int y) {
    RECT c;
    GetClientRect(window_, &c);
    const int to = std::clamp(y, 0, std::max(0, all_ - int(c.bottom)));
    SCROLLINFO i{sizeof i, SIF_ALL | SIF_DISABLENOSCROLL, 0, all_ - 1, UINT(std::max(1L, c.bottom)), to, 0};
    SetScrollInfo(window_, SB_VERT, &i, TRUE);
    if (to == scroll_) return;
    scroll_ = to;
    InvalidateRect(window_, nullptr, FALSE);
}

void FeaturesWindow::paint() {
    PAINTSTRUCT ps;
    const HDC screen = BeginPaint(window_, &ps);
    RECT c;
    GetClientRect(window_, &c);
    const HDC dc = CreateCompatibleDC(screen);
    const HBITMAP bitmap = CreateCompatibleBitmap(screen, std::max(1L, c.right), std::max(1L, c.bottom));
    const HGDIOBJ oldBitmap = SelectObject(dc, bitmap), oldFont = SelectObject(dc, font_);
    SetDCBrushColor(dc, theme_->back);
    FillRect(dc, &c, HBRUSH(GetStockObject(DC_BRUSH)));
    SetBkMode(dc, TRANSPARENT);
    for (const Line& l : lines_) {
        RECT r{dip(kEdge), l.y - scroll_, c.right - dip(kEdge) / 2, l.y - scroll_ + l.height};
        if (r.bottom < 0 || r.top > c.bottom) continue;
        SelectObject(dc, l.heading ? strong_ : font_);
        SetTextColor(dc, l.heading ? theme_->heading : theme_->text);
        DrawTextW(dc, l.left.c_str(), -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        r.left += column_ + dip(kBetween);
        SetTextColor(dc, theme_->muted);
        DrawTextW(dc, l.right.c_str(), -1, &r, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    }
    BitBlt(screen, 0, 0, c.right, c.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBitmap);
    SelectObject(dc, oldFont);
    DeleteObject(bitmap);
    DeleteDC(dc);
    EndPaint(window_, &ps);
}

bool FeaturesWindow::key(const MSG& m) {
    if (m.message != WM_KEYDOWN) return false;
    if (m.wParam == VK_ESCAPE) return close(), true;
    if (GetKeyState(VK_SHIFT) < 0 || GetKeyState(VK_CONTROL) < 0) return false;
    RECT c;
    GetClientRect(window_, &c);
    const int page = std::max(high_, int(c.bottom) - high_);
    switch (m.wParam) {
        case VK_UP: return scrollTo(scroll_ - high_), true;
        case VK_DOWN: return scrollTo(scroll_ + high_), true;
        case VK_PRIOR: return scrollTo(scroll_ - page), true;
        case VK_NEXT: return scrollTo(scroll_ + page), true;
        case VK_HOME: return scrollTo(0), true;
        case VK_END: return scrollTo(all_), true;
        default: return false;
    }
}

LRESULT CALLBACK FeaturesWindow::proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_NCCREATE) {
        auto* me = static_cast<FeaturesWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        me->window_ = w;
        SetWindowLongPtrW(w, GWLP_USERDATA, LONG_PTR(me));
    }
    auto* me = reinterpret_cast<FeaturesWindow*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    return me ? me->handle(m, wp, lp) : DefWindowProcW(w, m, wp, lp);
}

LRESULT FeaturesWindow::handle(UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
        case WM_PAINT: paint(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_SIZE:
            if (font_) layOut();
            return 0;
        case WM_GETMINMAXINFO: reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {dip(460), dip(240)}; return 0;
        case WM_VSCROLL: {
            SCROLLINFO i{sizeof i, SIF_ALL};
            GetScrollInfo(window_, SB_VERT, &i);
            switch (LOWORD(wp)) {
                case SB_LINEUP: scrollTo(scroll_ - high_); break;
                case SB_LINEDOWN: scrollTo(scroll_ + high_); break;
                case SB_PAGEUP: scrollTo(scroll_ - int(i.nPage) + high_); break;
                case SB_PAGEDOWN: scrollTo(scroll_ + int(i.nPage) - high_); break;
                case SB_THUMBTRACK: scrollTo(i.nTrackPos); break;
                default: break;
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            wheel_ += GET_WHEEL_DELTA_WPARAM(wp);
            const int lines = wheel_ * 3 / WHEEL_DELTA;
            wheel_ -= lines * WHEEL_DELTA / 3;
            scrollTo(scroll_ - lines * high_);
            return 0;
        }
        case WM_DPICHANGED:
        case WM_DISPLAYCHANGE: {  // the size stays the user's as far as the screen has room for it
            RECT r;
            GetWindowRect(window_, &r);
            if (m == WM_DPICHANGED) {
                dpi_ = HIWORD(wp);
                makeFonts();
                r = *reinterpret_cast<const RECT*>(lp);
            }
            placeWhole(window_, r.left, r.top, {r.right - r.left, r.bottom - r.top}, MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST));
            layOut();
            return 0;
        }
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU && !lp) return 0;  // Alt alone would go to a menu bar, and there is none
            break;
        case WM_CLOSE: close(); return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
            for (HFONT* const f : {&font_, &strong_}) if (*f) DeleteObject(std::exchange(*f, nullptr));
            window_ = nullptr;
            if (onClose) onClose();
            return 0;
        default: break;
    }
    return DefWindowProcW(window_, m, wp, lp);
}
