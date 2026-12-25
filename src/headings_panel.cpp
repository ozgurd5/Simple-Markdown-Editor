#include "headings_panel.h"

#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {

constexpr UINT_PTR kTip = 1;

}  // namespace

int HeadingsPanel::dip(float v) const { return int(std::lround(v * float(dpi_) / 96)); }

void HeadingsPanel::create(HWND parent, HINSTANCE instance) {
    static bool known = false;
    if (!known) {
        WNDCLASSEXW c{sizeof c};
        c.lpfnWndProc = proc;
        c.hInstance = instance;
        c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        c.lpszClassName = L"SimpleMarkdownHeadings";
        known = RegisterClassExW(&c) != 0;
    }
    CreateWindowExW(0, L"SimpleMarkdownHeadings", L"", WS_CHILD | WS_VISIBLE | WS_VSCROLL, 0, 0, 0, 0, parent, nullptr, instance, this);
}

void HeadingsPanel::close() {
    hideTip();
    clear();
    if (window_) DestroyWindow(window_);
}

void HeadingsPanel::setLooks(const Theme& theme, UINT dpi, HFONT font) {
    theme_ = &theme;
    dpi_ = dpi;
    font_ = font;
    const int before = std::exchange(high_, dip(22));
    if (!window_) return;
    hideTip();
    scrollTo(MulDiv(scroll_, high_, before));
    InvalidateRect(window_, nullptr, FALSE);
}

// --- What it shows

void HeadingsPanel::clear() {
    all_.clear();
    known_ = false;
    now_ = lit_ = hot_ = -1;
    scroll_ = wheel_ = 0;
    if (window_) InvalidateRect(window_, nullptr, FALSE);
}

void HeadingsPanel::set(std::vector<Heading> all) {
    hideTip();
    all_ = std::move(all);
    known_ = true;
    least_ = 6;
    for (const Heading& h : all_) least_ = std::min(least_, h.level);
    const int last = int(all_.size()) - 1;
    now_ = std::min(now_, last);
    lit_ = std::min(lit_, last);
    hot_ = std::min(hot_, last);
    scrollTo(scroll_);
    rename();
    InvalidateRect(window_, nullptr, FALSE);
}

void HeadingsPanel::moveLines(int from, int by) {
    for (size_t i = all_.size(); i-- > 0 && all_[i].line >= from;) all_[i].line = std::max(from, all_[i].line + by);
}

int HeadingsPanel::at(int line) const {
    return int(std::upper_bound(all_.begin(), all_.end(), line, [](int l, const Heading& h) { return l < h.line; }) - all_.begin()) - 1;
}

bool HeadingsPanel::marks(int line) const {
    const int index = at(line);
    return index >= 0 && now_ >= 0 && all_[size_t(now_)].line == all_[size_t(index)].line;
}

void HeadingsPanel::mark(int index) {
    if (index == now_) return;
    now_ = index;
    intoSight(std::max(0, now_));
    rename();
    InvalidateRect(window_, nullptr, FALSE);
}

// The name of the window tells whoever cannot see it where the keyboard is, or else the reader.
void HeadingsPanel::rename() {
    const int index = lit_ >= 0 ? lit_ : now_;
    SetWindowTextW(window_, index < 0 ? L"" : all_[size_t(index)].text.c_str());
}

void HeadingsPanel::scrollTo(int y) {
    const int all = int(all_.size()) * high_, to = std::clamp(y, 0, std::max(0, all - page_));
    const SCROLLINFO i{sizeof i, SIF_RANGE | SIF_PAGE | SIF_POS, 0, std::max(0, all - 1), UINT(std::max(1, page_)), to, 0};
    SetScrollInfo(window_, SB_VERT, &i, TRUE);
    if (to == scroll_) return;
    scroll_ = to;
    hideTip();
    InvalidateRect(window_, nullptr, FALSE);
}

void HeadingsPanel::intoSight(int index) {
    const int top = index * high_;
    if (top < scroll_) scrollTo(top);
    else if (page_ && top + high_ > scroll_ + page_) scrollTo(top + high_ - page_);
}

RECT HeadingsPanel::wordsOf(int index) const {
    RECT c;
    GetClientRect(window_, &c);
    const int level = all_.empty() ? 0 : all_[size_t(index)].level - least_, top = index * high_ - scroll_;
    return {dip(12 + 14.f * float(level)), top, c.right - dip(8), top + high_};
}

void HeadingsPanel::paint() {
    PAINTSTRUCT ps;
    const HDC screen = BeginPaint(window_, &ps);
    RECT c;
    GetClientRect(window_, &c);
    const HDC dc = CreateCompatibleDC(screen);
    const HBITMAP bitmap = CreateCompatibleBitmap(screen, std::max(1L, c.right), std::max(1L, c.bottom));
    const HGDIOBJ oldBitmap = SelectObject(dc, bitmap), oldFont = SelectObject(dc, font_);
    const HBRUSH brush = HBRUSH(GetStockObject(DC_BRUSH));
    auto fill = [&](const RECT& r, COLORREF color) { SetDCBrushColor(dc, color); FillRect(dc, &r, brush); };
    fill(c, theme_->bar);
    SetBkMode(dc, TRANSPARENT);
    constexpr UINT how = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS;
    if (known_ && all_.empty()) {
        RECT r = wordsOf(0);
        SetTextColor(dc, theme_->off);
        DrawTextW(dc, L"No headings", -1, &r, how);
    }
    for (int i = scroll_ / high_; i < int(all_.size()) && i * high_ < scroll_ + c.bottom; ++i) {
        RECT words = wordsOf(i);
        const RECT line{0, words.top, c.right, words.bottom};
        if (i == now_ || i == hot_) fill(line, i == now_ ? theme_->barOn : theme_->barHot);
        if (i == lit_) {
            SetDCBrushColor(dc, theme_->link);
            FrameRect(dc, &line, brush);
        }
        SetTextColor(dc, i == now_ ? theme_->link : theme_->text);
        DrawTextW(dc, all_[size_t(i)].text.c_str(), -1, &words, how);
    }
    fill({0, 0, 1, c.bottom}, theme_->line);
    BitBlt(screen, 0, 0, c.right, c.bottom, dc, 0, 0, SRCCOPY);
    SelectObject(dc, oldBitmap);
    SelectObject(dc, oldFont);
    DeleteObject(bitmap);
    DeleteDC(dc);
    EndPaint(window_, &ps);
}

// A heading that is cut is shown whole while the mouse rests on it.
void HeadingsPanel::showTip() {
    if (hot_ < 0) return;
    const std::wstring& text = all_[size_t(hot_)].text;
    const RECT words = wordsOf(hot_);
    const HDC dc = GetDC(window_);
    const HGDIOBJ old = SelectObject(dc, font_);
    SIZE size{};
    GetTextExtentPoint32W(dc, text.c_str(), int(text.size()), &size);
    SelectObject(dc, old);
    ReleaseDC(window_, dc);
    if (size.cx <= words.right - words.left) return;
    POINT at{words.left, words.bottom + dip(4)};
    ClientToScreen(window_, &at);
    tip_.show(GetParent(window_), font_, theme_->dark, text, at, false, dip(480));
    SetTimer(window_, kTip, GetDoubleClickTime() * 10, nullptr);
}

void HeadingsPanel::hideTip() { tip_.hide(); }

// --- What is done with it

int HeadingsPanel::under(POINT p) const {
    RECT c;
    GetClientRect(window_, &c);
    const int index = PtInRect(&c, p) ? (p.y + scroll_) / high_ : -1;
    return index < int(all_.size()) ? index : -1;
}

void HeadingsPanel::hover(int index) {
    if (index == hot_) return;
    hot_ = index;
    hideTip();
    tracking_ = false;  // the time until its tip begins
    InvalidateRect(window_, nullptr, FALSE);
}

void HeadingsPanel::goTo(int index) {
    if (all_.empty()) return;
    lit_ = std::clamp(index, 0, int(all_.size()) - 1);
    intoSight(lit_);
    rename();
    InvalidateRect(window_, nullptr, FALSE);
}

void HeadingsPanel::key(WPARAM code) {
    if (GetKeyState(VK_SHIFT) < 0 || GetKeyState(VK_CONTROL) < 0) return;
    const int page = std::max(1, page_ / high_ - 1);
    switch (code) {
        case VK_UP: goTo(lit_ - 1); break;
        case VK_DOWN: goTo(lit_ + 1); break;
        case VK_PRIOR: goTo(lit_ - page); break;
        case VK_NEXT: goTo(lit_ + page); break;
        case VK_HOME: goTo(0); break;
        case VK_END: goTo(int(all_.size()) - 1); break;
        case VK_RETURN: if (lit_ >= 0) onChoose(lit_); break;
        case VK_ESCAPE: onLeave(); break;
        default: break;
    }
}

LRESULT CALLBACK HeadingsPanel::proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_NCCREATE) {
        auto* me = static_cast<HeadingsPanel*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        me->window_ = w;
        SetWindowLongPtrW(w, GWLP_USERDATA, LONG_PTR(me));
    }
    auto* me = reinterpret_cast<HeadingsPanel*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    return me ? me->handle(m, wp, lp) : DefWindowProcW(w, m, wp, lp);
}

LRESULT HeadingsPanel::handle(UINT m, WPARAM wp, LPARAM lp) {
    POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    switch (m) {
        case WM_PAINT: paint(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_SIZE:
            if (const int before = std::exchange(page_, int(HIWORD(lp))); before) scrollTo(scroll_);
            else scrollTo(now_ * high_ - page_ / 2);
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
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
            if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) break;  // the size of the text, which the window above sees to
            UINT lines = 3;
            SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
            const int step = lines == WHEEL_PAGESCROLL ? page_ : std::min(int(lines) * high_, page_);
            wheel_ += GET_WHEEL_DELTA_WPARAM(wp) * step;
            const int by = wheel_ / WHEEL_DELTA;
            wheel_ -= by * WHEEL_DELTA;
            scrollTo(scroll_ - by);
            ScreenToClient(window_, &p);
            hover(under(p));
            return 0;
        }
        case WM_MOUSEMOVE:
            hover(under(p));
            if (!tracking_) {
                TRACKMOUSEEVENT t{sizeof t, TME_LEAVE | TME_HOVER, window_, GetDoubleClickTime()};
                tracking_ = TrackMouseEvent(&t);
            }
            return 0;
        case WM_MOUSEHOVER:
            hover(under(p));
            showTip();
            return 0;
        case WM_MOUSELEAVE:
            hover(-1);
            tracking_ = false;
            return 0;
        case WM_LBUTTONDOWN: hideTip(); return 0;
        case WM_LBUTTONUP:
            if (const int index = under(p); index >= 0) onChoose(index);
            return 0;
        case WM_TIMER:
            KillTimer(window_, kTip);
            hideTip();
            return 0;
        case WM_KEYDOWN: key(wp); return 0;
        case WM_SETFOCUS: goTo(std::max(0, now_)); return 0;
        case WM_KILLFOCUS:
            lit_ = -1;
            rename();
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
            window_ = nullptr;
            page_ = 0;
            return 0;
        default: break;
    }
    return DefWindowProcW(window_, m, wp, lp);
}
