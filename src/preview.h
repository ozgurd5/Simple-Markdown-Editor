#pragma once
#include <windows.h>
#include <dwrite_2.h>
#include <wrl/client.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "fonts.h"
#include "markdown.h"
#include "search.h"
#include "theme.h"

// The window that shows a Markdown text the way it is meant to look. It only shows: a click on the box of a task is passed on.
//
// Only the blocks in view, and a few around them, are laid out. The place in the text is kept as a block and a distance into
// it, so that the picture stays still while the heights of the others are found out in the background.
class Preview {
public:
    std::function<void()> onScroll;                      // the user moved it
    std::function<void()> onPlace;                       // another block is at the top, whoever moved it
    std::function<void(const std::wstring&)> onLink;
    std::function<void(int)> onZoom;                     // steps, by Ctrl and the wheel
    std::function<void()> onHintClick;                   // while there is nothing but the hint
    std::function<void()> onFocus;
    std::function<void()> onBusy;                        // another program holds the clipboard: nothing was copied
    std::function<void(uint32_t)> onTask;                // Block::task of the one whose box was clicked

    void create(HWND parent, HINSTANCE instance);
    HWND window() const { return window_; }

    void setTheme(const Theme& theme);
    void setScale(float pixels);                         // pixels for each 1/96 inch, with the zoom in it
    // Keeps the place in the text when it is another version of the same text.
    void setDoc(Doc doc, const std::wstring& folder, bool sameText);
    void setBeside(int width) { beside_ = width; }       // of what is open at its right; its own width changes right after
    void setHint(std::wstring words);                    // what is there while there is no text
    void reload();                                       // lays out everything anew, pictures too

    double topLine();                                    // of the source, with the part of it that is scrolled away
    bool atEnd();
    void scrollToLine(double line);
    void scrollToEnd();
    bool scrollToAnchor(const std::wstring& name);

    std::vector<Heading> headings() const { return headingsOf(doc_); }
    int blockAtTop() const { return count() ? doc_.blocks[size_t(anchor_)].line : 0; }  // where in the source it starts
    int headingsBelowIt() const;                         // in the same line of the source
    void scrollToHeading(int index);

    size_t find(const std::wstring& wanted);             // marks every match and returns how many there are
    int nextMatch(int current, int step);                // from the current one, or from what is in view when that is -1
    void showMatch(int match);
    void copy();

private:
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    struct Cell { Ptr<IDWriteTextLayout> layout; float x = 0, y = 0, width = 0; };
    struct Laid { std::vector<Cell> cells; Ptr<IDWriteTextLayout> marker; };
    struct Spot { int block = -1, piece = 0; uint32_t at = 0; bool inside = false; };

    static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp);
    LRESULT handle(UINT m, WPARAM wp, LPARAM lp);

    int count() const { return int(doc_.blocks.size()); }
    float em() const { return 15.5f * scale_; }
    int gap(int i) const;
    int margin() const;
    int left() const;
    int width() const;
    IDWriteTextFormat* format(int kind);
    Ptr<IDWriteTextLayout> layOut(const Piece& p, int kind, float width, Table::Align align);
    const std::vector<float>& columns(int table);
    std::unique_ptr<Laid> build(int i, int& height);
    int guess(int i) const;
    bool ensure(int i);                                  // true when its height turned out to be another one
    void forget(bool keepHeights);
    void refreshTops();
    void settle();                                       // lays out what is in view
    int moveBy(int dy);
    void clampEnd(int* moved);
    void setY(int y);
    void userScroll(int dy);
    void updateBar();
    void measureMore();
    void changed();                                      // of size, looks or text

    void paint();
    void drawBlock(HDC dc, int i, int y);
    void fill(HDC dc, float l, float t, float r, float b, COLORREF c);
    void fillRange(HDC dc, const Cell& cell, float x, float y, uint32_t start, uint32_t size, COLORREF c, float grow, std::vector<RECT>* places = nullptr);

    Spot spotAt(POINT p);
    int linkAt(POINT p);
    RECT boxOf(int i, int y) const;                      // of the task in a block that starts at y
    int taskAt(POINT p) const;                           // its block, or -1
    void scrollToBlock(int i);
    void select(uint32_t a, uint32_t b);
    void mouseMove(POINT p);

    HWND window_ = nullptr;
    const Theme* theme_ = &kLight;
    float scale_ = 1;
    Doc doc_;
    std::wstring folder_, hint_;
    SIZE size_{};
    int beside_ = 0;

    fonts::Face face_;
    Ptr<IDWriteFactory> factory_;
    Ptr<IDWriteFactory2> factory2_;
    Ptr<IDWriteGdiInterop> interop_;
    Ptr<IDWriteBitmapRenderTarget> target_;
    Ptr<IDWriteRenderingParams> params_;
    SIZE targetSize_{};
    Ptr<IDWriteTextFormat> formats_[9];

    std::vector<std::unique_ptr<Laid>> laid_;
    std::vector<int> live_;                              // the blocks that are laid out now
    std::vector<int> heights_, tops_;
    std::vector<char> exact_;
    std::vector<std::vector<float>> columns_;            // of each table, empty until needed
    bool topsOld_ = true;
    int measured_ = 0;                                   // every block before this one has its exact height
    int anchor_ = 0, offset_ = 0;                        // the block at the top, and how much of it is above
    int told_ = 0;                                       // the last one that onPlace was told of
    int wheel_ = 0, zoomWheel_ = 0;                      // parts of a notch, which touchpads send

    uint32_t selectFrom_ = 0, selectTo_ = 0;
    bool selecting_ = false, dragged_ = false, pressedHint_ = false;
    int pressedLink_ = -1, pressedTask_ = -1;
    struct Found { int block, piece; Match match; };
    std::vector<Found> found_;
    int shown_ = -1;
};
