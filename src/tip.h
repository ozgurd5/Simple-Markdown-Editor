#pragma once
#include <windows.h>

#include <string>

// One of Windows' own little notes, which are dark in the dark colors. It is made when it is first shown.
class Tip {
public:
    // Its upper left corner on the screen, or the middle of its upper edge; moved as far as it has to be to stay there whole.
    // A text wider than `wide` goes on in the next line.
    void show(HWND owner, HFONT font, bool dark, const std::wstring& text, POINT at, bool middle, int wide = -1);
    void hide();
    bool shown() const { return shown_; }

private:
    HWND window_ = nullptr, owner_ = nullptr;
    bool shown_ = false;
};
