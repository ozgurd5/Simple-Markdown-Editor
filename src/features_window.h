#pragma once
#include <windows.h>

#include <functional>
#include <string>
#include <vector>

#include "theme.h"

// The list of what the program can do and how. Its rows stand in features.h.
class FeaturesWindow {
public:
    std::function<void()> onClose;

    void open(HWND owner, HINSTANCE instance, const Theme& theme, UINT dpi);
    void close();
    bool exists() const { return window_ != nullptr; }
    HWND window() const { return window_; }
    bool owns(HWND w) const { return window_ && w == window_; }
    bool key(const MSG& m);            // true when it needs no more doing
    void update(const Theme& theme);   // the colors changed

private:
    struct Line { std::wstring left, right; int y = 0, height = 0; bool heading = false; };

    static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp);
    LRESULT handle(UINT m, WPARAM wp, LPARAM lp);
    int dip(float v) const;
    void makeFonts();
    void layOut();                     // breaks the texts into lines as wide as the window
    void paint();
    void scrollTo(int y);

    HWND window_ = nullptr;
    const Theme* theme_ = &kLight;
    UINT dpi_ = 96;
    HFONT font_ = nullptr, strong_ = nullptr;
    std::vector<Line> lines_;
    int column_ = 0, high_ = 0, all_ = 0, scroll_ = 0, wheel_ = 0;  // of the keys, of one line, of everything
};
