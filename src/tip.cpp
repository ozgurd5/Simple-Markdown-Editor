#include "tip.h"

#include <commctrl.h>
#include <uxtheme.h>

#include <algorithm>

void Tip::show(HWND owner, HFONT font, bool dark, const std::wstring& text, POINT at, bool middle, int wide) {
    TTTOOLINFOW tool{sizeof tool};
    tool.uFlags = TTF_TRACK | TTF_ABSOLUTE | TTF_TRANSPARENT;
    tool.hwnd = owner_ = owner;
    tool.lpszText = const_cast<wchar_t*>(text.c_str());
    if (!window_) {
        const INITCOMMONCONTROLSEX kinds{sizeof kinds, ICC_BAR_CLASSES};
        InitCommonControlsEx(&kinds);
        window_ = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TRANSPARENT, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP | TTS_NOANIMATE | TTS_NOFADE, 0, 0, 0, 0,
                                  owner, nullptr, nullptr, nullptr);
        if (!window_) return;
        SendMessageW(window_, TTM_ADDTOOLW, 0, LPARAM(&tool));
    }
    SetWindowTheme(window_, dark ? L"DarkMode_Explorer" : L"Explorer", nullptr);
    SendMessageW(window_, WM_SETFONT, WPARAM(font), FALSE);
    SendMessageW(window_, TTM_UPDATETIPTEXTW, 0, LPARAM(&tool));
    SendMessageW(window_, TTM_SETMAXTIPWIDTH, 0, wide);
    if (!shown_) {  // it knows its size only once it is there: out of sight first
        SendMessageW(window_, TTM_TRACKPOSITION, 0, MAKELPARAM(-32000, -32000));
        SendMessageW(window_, TTM_TRACKACTIVATE, TRUE, LPARAM(&tool));
    }
    RECT r{};
    GetWindowRect(window_, &r);
    const LONG width = r.right - r.left, height = r.bottom - r.top;
    if (middle) at.x -= width / 2;
    MONITORINFO m{sizeof m};
    GetMonitorInfoW(MonitorFromPoint(at, MONITOR_DEFAULTTONEAREST), &m);
    at.x = std::max(m.rcWork.left, std::min(at.x, m.rcWork.right - width));
    at.y = std::max(m.rcWork.top, std::min(at.y, m.rcWork.bottom - height));
    SendMessageW(window_, TTM_TRACKPOSITION, 0, MAKELPARAM(at.x, at.y));
    shown_ = true;
}

void Tip::hide() {
    if (!shown_) return;
    TTTOOLINFOW tool{sizeof tool};
    tool.hwnd = owner_;
    SendMessageW(window_, TTM_TRACKACTIVATE, FALSE, LPARAM(&tool));
    shown_ = false;
}
