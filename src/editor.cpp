#include "editor.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "document.h"
#include "highlight.h"

namespace {
constexpr int kMatchMark = INDICATOR_CONTAINER, kNowMark = INDICATOR_CONTAINER + 1;
}

void Editor::create(HWND parent, HINSTANCE instance) {
    Scintilla_RegisterClasses(instance);
    window_ = CreateWindowExW(0, L"Scintilla", L"", WS_CHILD | WS_VSCROLL | WS_CLIPSIBLINGS | WS_TABSTOP, 0, 0, 0, 0, parent, nullptr, instance, nullptr);
    direct_ = reinterpret_cast<SciFnDirect>(SendMessageW(window_, SCI_GETDIRECTFUNCTION, 0, 0));
    pointer_ = sptr_t(SendMessageW(window_, SCI_GETDIRECTPOINTER, 0, 0));
    call(SCI_SETCODEPAGE, SC_CP_UTF8);
    call(SCI_SETWRAPMODE, SC_WRAP_WORD);
    call(SCI_SETWRAPVISUALFLAGS, SC_WRAPVISUALFLAG_NONE);
    call(SCI_SETWRAPINDENTMODE, SC_WRAPINDENT_SAME);
    call(SCI_SETHSCROLLBAR, 0);
    call(SCI_SETENDATLASTLINE, 1);
    call(SCI_SETTABWIDTH, 4);
    call(SCI_SETUSETABS, 0);
    call(SCI_SETTABINDENTS, 1);
    call(SCI_SETBACKSPACEUNINDENTS, 0);
    call(SCI_SETSCROLLWIDTHTRACKING, 1);
    call(SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
    for (int i = 1; i < 5; ++i) call(SCI_SETMARGINWIDTHN, uptr_t(i), 0);
    call(SCI_SETMODEVENTMASK, SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT);
    call(SCI_SETCOMMANDEVENTS, 0);
    call(SCI_USEPOPUP, SC_POPUP_NEVER);
    call(SCI_SETCARETLINEVISIBLE, 1);
    call(SCI_SETMULTIPLESELECTION, 1);
    call(SCI_SETADDITIONALSELECTIONTYPING, 1);
    for (const int mark : {kMatchMark, kNowMark}) {
        call(SCI_INDICSETSTYLE, uptr_t(mark), INDIC_STRAIGHTBOX);
        call(SCI_INDICSETUNDER, uptr_t(mark), 1);
        call(SCI_INDICSETALPHA, uptr_t(mark), 255);
        call(SCI_INDICSETOUTLINEALPHA, uptr_t(mark), 255);
    }
    // Scintilla does things of its own with these, or writes the tab and the line ends that Windows makes of the last three. The other
    // signs that Windows makes of Ctrl and a key never get here: see App::writesNothing.
    for (const int key : {'D', 'L', 'T', 'U', '/', '[', ']', '\\', 'I', 'J', 'M'}) {
        call(SCI_CLEARCMDKEY, uptr_t(key | (SCMOD_CTRL << 16)));
        call(SCI_CLEARCMDKEY, uptr_t(key | ((SCMOD_CTRL | SCMOD_SHIFT) << 16)));
    }
    for (const int key : {SCK_ADD, SCK_SUBTRACT, SCK_DIVIDE}) call(SCI_CLEARCMDKEY, uptr_t(key | (SCMOD_CTRL << 16)));
    // Keys that would do what another one does already.
    for (const auto& [key, with] : {std::pair(SCK_INSERT, SCMOD_CTRL), std::pair(SCK_INSERT, SCMOD_SHIFT), std::pair(SCK_DELETE, SCMOD_SHIFT), std::pair(SCK_BACK, SCMOD_ALT),
                                    std::pair(SCK_RETURN, SCMOD_CTRL)})
        call(SCI_CLEARCMDKEY, uptr_t(key | (with << 16)));
}

void Editor::setLooks(const Theme& t, const std::wstring& font) {
    call(SCI_STYLESETFONT, STYLE_DEFAULT, sptr_t(narrow(font).c_str()));
    call(SCI_STYLESETSIZE, STYLE_DEFAULT, 11);
    call(SCI_STYLESETFORE, STYLE_DEFAULT, sptr_t(t.text));
    call(SCI_STYLESETBACK, STYLE_DEFAULT, sptr_t(t.back));
    call(SCI_STYLECLEARALL);
    call(SCI_STYLESETFORE, StyleHeading, sptr_t(t.heading));
    call(SCI_STYLESETBOLD, StyleHeading, 1);
    call(SCI_STYLESETFORE, StyleMark, sptr_t(t.source));
    call(SCI_STYLESETFORE, StyleCode, sptr_t(t.sourceCode));
    call(SCI_STYLESETBOLD, StyleBold, 1);
    call(SCI_STYLESETITALIC, StyleItalic, 1);
    call(SCI_STYLESETFORE, StyleLink, sptr_t(t.link));
    call(SCI_STYLESETFORE, STYLE_LINENUMBER, sptr_t(t.source));
    call(SCI_STYLESETBACK, STYLE_LINENUMBER, sptr_t(t.back));
    auto opaque = [](COLORREF c) { return sptr_t(c | 0xff000000u); };
    call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_BACK, opaque(t.selection));
    call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_INACTIVE_BACK, opaque(t.selection));
    call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_SELECTION_ADDITIONAL_BACK, opaque(t.selection));
    // What is selected has the color of the text, whatever it is: the others are too close to this ground. What is found keeps its own, as
    // another one on every match makes finding or scrolling slower in a large text; the current match is selected.
    for (const int ink : {SC_ELEMENT_SELECTION_TEXT, SC_ELEMENT_SELECTION_INACTIVE_TEXT, SC_ELEMENT_SELECTION_ADDITIONAL_TEXT, SC_ELEMENT_SELECTION_INACTIVE_ADDITIONAL_TEXT})
        call(SCI_SETELEMENTCOLOUR, uptr_t(ink), opaque(t.text));
    call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET, opaque(t.text));
    call(SCI_SETELEMENTCOLOUR, SC_ELEMENT_CARET_LINE_BACK, opaque(t.caretLine));
    call(SCI_INDICSETFORE, uptr_t(kMatchMark), sptr_t(t.match));
    call(SCI_INDICSETFORE, uptr_t(kNowMark), sptr_t(t.matchNow));
}

void Editor::setZoom(int steps) {
    if (call(SCI_GETZOOM) != steps) call(SCI_SETZOOM, uptr_t(steps));
    // Room for as many digits as the text has lines, three at least.
    const std::string digits(std::max<size_t>(3, std::to_string(call(SCI_GETLINECOUNT)).size()), '9');
    const auto one = call(SCI_TEXTWIDTH, STYLE_LINENUMBER, sptr_t("9")), width = call(SCI_TEXTWIDTH, STYLE_LINENUMBER, sptr_t(digits.c_str())) + one * 3 / 2;
    if (call(SCI_GETMARGINWIDTHN, 0) == width) return;
    call(SCI_SETMARGINWIDTHN, 0, width);
    call(SCI_SETMARGINLEFT, 0, one);
    call(SCI_SETMARGINRIGHT, 0, one);
}

// New lines end the way the file's lines do.
void Editor::endLinesLike(const std::string& text) {
    const size_t end = text.find_first_of("\r\n");
    const bool cr = end != text.npos && text[end] == '\r';
    call(SCI_SETEOLMODE, end == text.npos || (cr && end + 1 < text.size() && text[end + 1] == '\n') ? SC_EOL_CRLF : cr ? SC_EOL_CR : SC_EOL_LF);
}

void Editor::setText(const std::string& text) {
    call(SCI_CLEARALL);
    call(SCI_ADDTEXT, text.size(), sptr_t(text.data()));
    endLinesLike(text);
    call(SCI_EMPTYUNDOBUFFER);
    call(SCI_SETSAVEPOINT);
    call(SCI_GOTOPOS, 0);
    found_.clear();
    setZoom(int(call(SCI_GETZOOM)));
}

void Editor::replaceText(const std::string& text) {
    endLinesLike(text);
    const std::string_view old = this->text();
    size_t head = 0, tail = 0;
    const size_t most = std::min(old.size(), text.size());
    while (head < most && old[head] == text[head]) ++head;
    while (head > 0 && head < text.size() && (text[head] & 0xC0) == 0x80) --head;  // never inside of a character
    while (tail < most - head && old[old.size() - 1 - tail] == text[text.size() - 1 - tail]) ++tail;
    while (tail > 0 && (text[text.size() - tail] & 0xC0) == 0x80) --tail;
    if (head + tail == old.size() && old.size() == text.size()) return;
    const double top = topLine();
    call(SCI_BEGINUNDOACTION);
    call(SCI_SETTARGETRANGE, head, sptr_t(old.size() - tail));
    call(SCI_REPLACETARGET, text.size() - head - tail, sptr_t(text.data() + head));
    call(SCI_ENDUNDOACTION);
    scrollToLine(top);
}

std::string_view Editor::text() const {
    return {reinterpret_cast<const char*>(call(SCI_GETCHARACTERPOINTER)), size_t(call(SCI_GETLENGTH))};
}

void Editor::style(size_t end) {
    auto line = call(SCI_LINEFROMPOSITION, uptr_t(call(SCI_GETENDSTYLED)));
    const auto last = call(SCI_LINEFROMPOSITION, end);
    int state = line > 0 ? int(call(SCI_GETLINESTATE, uptr_t(line - 1))) : 0;
    std::string styles;
    const std::string_view all = text();
    call(SCI_STARTSTYLING, uptr_t(call(SCI_POSITIONFROMLINE, uptr_t(line))));
    for (; line <= last; ++line) {
        const size_t from = size_t(call(SCI_POSITIONFROMLINE, uptr_t(line))), to = size_t(call(SCI_GETLINEENDPOSITION, uptr_t(line)));
        const size_t next = line + 1 < call(SCI_GETLINECOUNT) ? size_t(call(SCI_POSITIONFROMLINE, uptr_t(line + 1))) : all.size();
        styles.assign(next - from, StyleText);
        state = highlightLine(all.substr(from, to - from), state, styles.data());
        call(SCI_SETSTYLINGEX, styles.size(), sptr_t(styles.data()));
        call(SCI_SETLINESTATE, uptr_t(line), state);
    }
}

void Editor::notify(const SCNotification& n) {
    switch (n.nmhdr.code) {
        case SCN_STYLENEEDED: style(size_t(n.position)); break;
        case SCN_MODIFIED:
            if (n.linesAdded) {
                setZoom(int(call(SCI_GETZOOM)));
                const auto line = call(SCI_LINEFROMPOSITION, uptr_t(n.position));
                if (onLines) onLines(int(line) + (call(SCI_POSITIONFROMLINE, uptr_t(line)) < n.position), int(n.linesAdded));
            }
            if (onChange) onChange();
            break;
        case SCN_SAVEPOINTREACHED:
        case SCN_SAVEPOINTLEFT:
            if (onSavePoint) onSavePoint();
            break;
        case SCN_UPDATEUI:
            if (n.updated & SC_UPDATE_V_SCROLL && call(SCI_GETFIRSTVISIBLELINE) != expected_) {
                expected_ = -1;
                if (onScroll) onScroll();
            }
            if (n.updated & (SC_UPDATE_SELECTION | SC_UPDATE_CONTENT) && onCaret) onCaret();
            break;
        case SCN_FOCUSIN: if (onFocus) onFocus(); break;
        case SCN_ZOOM: if (onZoom) onZoom(int(call(SCI_GETZOOM))); break;
        default: break;
    }
}

double Editor::topLine() const {
    const auto shown = call(SCI_GETFIRSTVISIBLELINE);
    const auto line = call(SCI_DOCLINEFROMVISIBLE, uptr_t(shown));
    const auto first = call(SCI_VISIBLEFROMDOCLINE, uptr_t(line));
    return double(line) + double(shown - first) / double(std::max<sptr_t>(1, call(SCI_WRAPCOUNT, uptr_t(line))));
}

bool Editor::atEnd() const {
    const auto all = call(SCI_VISIBLEFROMDOCLINE, uptr_t(call(SCI_GETLINECOUNT)));
    return call(SCI_GETFIRSTVISIBLELINE) + call(SCI_LINESONSCREEN) >= all;
}

void Editor::expectScroll() { expected_ = call(SCI_GETFIRSTVISIBLELINE); }

void Editor::scrollToLine(double line) {
    const auto whole = std::clamp<sptr_t>(sptr_t(line), 0, call(SCI_GETLINECOUNT) - 1);
    const double part = std::clamp(line - double(whole), 0.0, 1.0);
    const auto shown = call(SCI_VISIBLEFROMDOCLINE, uptr_t(whole)) + sptr_t(part * double(call(SCI_WRAPCOUNT, uptr_t(whole))));
    if (shown == call(SCI_GETFIRSTVISIBLELINE)) return;
    call(SCI_SETFIRSTVISIBLELINE, uptr_t(shown));
    expectScroll();
}

void Editor::scrollToEnd() {
    call(SCI_SETFIRSTVISIBLELINE, uptr_t(call(SCI_VISIBLEFROMDOCLINE, uptr_t(call(SCI_GETLINECOUNT)))));
    expectScroll();
}

int Editor::caretLine() const { return int(call(SCI_LINEFROMPOSITION, uptr_t(call(SCI_GETCURRENTPOS)))); }

size_t Editor::find(const std::wstring& wanted) {
    found_ = findAll(text(), wanted);
    for (const int mark : {kMatchMark, kNowMark}) {
        call(SCI_SETINDICATORCURRENT, uptr_t(mark));
        call(SCI_INDICATORCLEARRANGE, 0, call(SCI_GETLENGTH));
    }
    call(SCI_SETINDICATORCURRENT, kMatchMark);
    for (const Match& m : found_) call(SCI_INDICATORFILLRANGE, m.start, sptr_t(m.size));
    return found_.size();
}

int Editor::nextMatch(int current, int step) const {
    const int n = int(found_.size());
    if (!n) return -1;
    if (current >= 0) return (current + step + n) % n;
    const size_t from = size_t(call(SCI_GETSELECTIONSTART));
    for (int i = 0; i < n; ++i)
        if (found_[size_t(i)].start >= from) return i;
    return 0;
}

void Editor::showMatch(int match) {
    if (match < 0 || match >= int(found_.size())) return;
    const Match& m = found_[size_t(match)];
    call(SCI_SETINDICATORCURRENT, uptr_t(kNowMark));
    call(SCI_INDICATORCLEARRANGE, 0, call(SCI_GETLENGTH));
    call(SCI_INDICATORFILLRANGE, m.start, sptr_t(m.size));
    call(SCI_SETSEL, m.start, sptr_t(m.start + m.size));
    // Not at the very edge.
    const auto line = call(SCI_VISIBLEFROMDOCLINE, uptr_t(call(SCI_LINEFROMPOSITION, m.start)));
    const auto top = call(SCI_GETFIRSTVISIBLELINE), rows = call(SCI_LINESONSCREEN);
    if (line < top + 2 || line > top + rows - 3) call(SCI_SETFIRSTVISIBLELINE, uptr_t(std::max<sptr_t>(0, line - rows / 3)));
}

void Editor::apply(const TextEdit& e) {
    call(SCI_BEGINUNDOACTION);
    call(SCI_SETTARGETRANGE, e.from, sptr_t(e.to));
    call(SCI_REPLACETARGET, e.put.size(), sptr_t(e.put.data()));
    call(SCI_ENDUNDOACTION);
    call(SCI_SETSEL, e.selectFrom, sptr_t(e.selectTo));
    call(SCI_CHOOSECARETX);
}

void Editor::put(size_t at, char c) {
    const sptr_t anchor = call(SCI_GETANCHOR), caret = call(SCI_GETCURRENTPOS);
    const double top = topLine();
    call(SCI_BEGINUNDOACTION);
    call(SCI_SETTARGETRANGE, at, sptr_t(at + 1));
    call(SCI_REPLACETARGET, 1, sptr_t(&c));
    call(SCI_ENDUNDOACTION);
    call(SCI_SETANCHOR, uptr_t(anchor));
    call(SCI_SETCURRENTPOS, uptr_t(caret));
    scrollToLine(top);
}

bool Editor::continueList() {
    if (call(SCI_GETSELECTIONS) != 1 || !call(SCI_GETSELECTIONEMPTY)) return false;
    const int line = caretLine();
    style(caret());
    if (call(SCI_GETLINESTATE, uptr_t(line))) return false;  // in a code block, or at its beginning
    const auto mode = call(SCI_GETEOLMODE);
    const auto edit = ::continueList(text(), caret(), mode == SC_EOL_CRLF ? "\r\n" : mode == SC_EOL_CR ? "\r" : "\n");
    if (edit) apply(*edit);
    return edit.has_value();
}
