#pragma once
#include <windows.h>
#include <dwmapi.h>

#include <algorithm>

// Puts a window where it is wanted, moved and made smaller as far as it has to be to stay whole on that screen, beside the taskbar.
inline void placeWhole(HWND window, int left, int top, SIZE size, HMONITOR screen) {
    MONITORINFO m{sizeof m};
    GetMonitorInfoW(screen, &m);
    const RECT& work = m.rcWork;
    const int width = std::min(size.cx, work.right - work.left), height = std::min(size.cy, work.bottom - work.top);
    SetWindowPos(window, nullptr, std::clamp<int>(left, work.left, work.right - width), std::clamp<int>(top, work.top, work.bottom - height), width, height,
                 SWP_NOZORDER | SWP_NOACTIVATE);
}

// Shows a window that nobody sees until its first picture is drawn: before that parts of it are white, whatever its colors are.
template <class Show> void showDrawn(HWND window, Show show) {
    BOOL cloaked = TRUE;
    DwmSetWindowAttribute(window, DWMWA_CLOAK, &cloaked, sizeof cloaked);
    show();
    RedrawWindow(window, nullptr, nullptr, RDW_UPDATENOW | RDW_ALLCHILDREN);
    GdiFlush();
    cloaked = FALSE;
    DwmSetWindowAttribute(window, DWMWA_CLOAK, &cloaked, sizeof cloaked);
}
