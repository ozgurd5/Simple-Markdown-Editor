#pragma once
#include <windows.h>
#include <Scintilla.h>

#include <functional>
#include <string>
#include <string_view>
#include <vector>

#include "format.h"
#include "search.h"
#include "theme.h"

// The window the text is written in: Scintilla, set up for Markdown. While it exists it owns the text.
class Editor {
public:
    std::function<void()> onChange, onSavePoint, onScroll, onFocus;
    std::function<void()> onCaret;                       // it may be in another line
    std::function<void(int, int)> onLines;               // from this line on they are so many further down
    std::function<void(int)> onZoom;                     // the zoom Scintilla gave itself

    bool exists() const { return window_ != nullptr; }
    HWND window() const { return window_; }
    void create(HWND parent, HINSTANCE instance);
    void notify(const SCNotification& n);                // what the parent gets as WM_NOTIFY

    void setLooks(const Theme& theme, const std::wstring& font);
    void setZoom(int steps);
    void setText(const std::string& text);               // another document
    void replaceText(const std::string& text);           // another version of this one: one step for Undo, the place stays
    std::string_view text() const;
    bool dirty() const { return call(SCI_GETMODIFY) != 0; }
    void saved() { call(SCI_SETSAVEPOINT); }

    double topLine() const;                              // with the part of a wrapped line that is scrolled away
    bool atEnd() const;
    void scrollToLine(double line);                      // does not count as the user's scrolling
    void scrollToEnd();
    int caretLine() const;

    size_t find(const std::wstring& wanted);
    int nextMatch(int current, int step) const;
    void showMatch(int match);
    bool isSelected(int match) const { return match >= 0 && selectionStart() == found_[size_t(match)].start && selectionEnd() == selectionStart() + found_[size_t(match)].size; }

    void apply(const TextEdit& edit);
    void put(size_t at, char c);                         // instead of the one that is there; the caret stays
    size_t caret() const { return size_t(call(SCI_GETCURRENTPOS)); }
    size_t selectionStart() const { return size_t(call(SCI_GETSELECTIONSTART)); }
    size_t selectionEnd() const { return size_t(call(SCI_GETSELECTIONEND)); }
    bool continueList();                                 // what Enter does in a list; false when it is just an Enter

    sptr_t call(unsigned m, uptr_t w = 0, sptr_t l = 0) const { return direct_(pointer_, m, w, l); }

private:
    void style(size_t end);
    void endLinesLike(const std::string& text);
    void expectScroll();

    HWND window_ = nullptr;
    SciFnDirect direct_ = nullptr;
    sptr_t pointer_ = 0;
    std::vector<Match> found_;
    sptr_t expected_ = -1;                               // the top line after a scroll of our own
};
