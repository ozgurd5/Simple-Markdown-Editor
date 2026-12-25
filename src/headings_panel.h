#pragma once
#include <windows.h>

#include <functional>
#include <vector>

#include "markdown.h"
#include "theme.h"
#include "tip.h"

// The headings at the right side of the window. It exists only while it is open.
class HeadingsPanel {
public:
    static constexpr float kWide = 240;

    std::function<void(int)> onChoose;
    std::function<void()> onLeave;         // Esc

    void create(HWND parent, HINSTANCE instance);
    void close();
    bool exists() const { return window_ != nullptr; }
    HWND window() const { return window_; }
    void setLooks(const Theme& theme, UINT dpi, HFONT font);  // the font stays the caller's

    void clear();                          // another text, whose headings are not known yet
    void set(std::vector<Heading> all);
    void moveLines(int from, int by);      // the text has got more lines there, or fewer: the headings below go along
    const Heading& operator[](int index) const { return all_[size_t(index)]; }
    int at(int line) const;                // the heading that this line of the text is under, -1 before the first; the last of several in one line
    bool marks(int line) const;            // the marked one is it, or another one of the same line
    void mark(int index);                  // as the one the reader is at; it comes into sight
    void hideTip();

private:
    static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp);
    LRESULT handle(UINT m, WPARAM wp, LPARAM lp);
    int dip(float v) const;
    RECT wordsOf(int index) const;
    void paint();
    void scrollTo(int y);
    void intoSight(int index);
    void key(WPARAM code);
    void goTo(int index);
    void hover(int index);
    int under(POINT p) const;
    void showTip();
    void rename();

    HWND window_ = nullptr;
    const Theme* theme_ = &kLight;
    UINT dpi_ = 96;
    HFONT font_ = nullptr;
    std::vector<Heading> all_;
    bool known_ = false;
    int least_ = 1;                        // the highest level there is, which stands at the left
    int now_ = -1, lit_ = -1, hot_ = -1;   // where the reader is, the keyboard, the mouse
    int page_ = 0, high_ = 22;             // how high it is, and each line
    int scroll_ = 0, wheel_ = 0;           // how far down it is; what the wheel has turned but not scrolled yet
    bool tracking_ = false;
    Tip tip_;
};
