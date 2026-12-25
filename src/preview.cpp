#include "preview.h"

#include <wincodec.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "code.h"
#include "document.h"

using Microsoft::WRL::ComPtr;

namespace {

enum Format { Body, H1, H2, H3, H4, H5, H6, CodeText, MarkerText };
constexpr float kSizes[] = {1, 1.9f, 1.5f, 1.25f, 1.08f, 1, 0.92f, 0.88f, 1};
constexpr float kBox = 0.9f;          // em, the box of a task
constexpr float kList = 1.9f;         // em, the room for the sign of a list item
constexpr float kCodePad = 0.85f, kCellX = 0.75f, kCellY = 0.32f;
constexpr float kWidest = 60;         // em, the longest lines that still read well
constexpr float kHuge = 1e6f;
constexpr double kLargestPicture = 1e8;  // pixels; a small file can hold far more, and take minutes to show them
constexpr UINT_PTR kMeasure = 1, kDrag = 2;
constexpr int kAround = 12;           // blocks that stay laid out on both sides of the view

// A color for a part of a text. DirectWrite carries it from the layout to the drawing.
struct Ink : IUnknown {
    COLORREF color = 0;
    HRESULT __stdcall QueryInterface(REFIID id, void** out) override {
        *out = id == __uuidof(IUnknown) ? this : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
    ULONG __stdcall AddRef() override { return 1; }
    ULONG __stdcall Release() override { return 1; }
};
Ink textInk, linkInk, mutedInk, codeInks[size_t(CodeInk::Count)];

// What is found or selected in a text. It has the color of the text whatever it is, as the others are too close to these grounds. The
// layout does not hear of it: many colored parts would make DirectWrite take seconds over a long paragraph.
struct Marks {
    std::vector<std::pair<uint32_t, uint32_t>> ranges;  // from and to, one after the other
    std::vector<RECT> places;
    void add(uint32_t from, uint32_t to) {
        auto at = std::lower_bound(ranges.begin(), ranges.end(), from, [](const auto& r, uint32_t f) { return r.second < f; });
        auto end = at;
        for (; end != ranges.end() && end->first <= to; ++end) from = std::min(from, end->first), to = std::max(to, end->second);
        ranges.insert(ranges.erase(at, end), {from, to});
    }
};

struct Canvas {
    HDC dc;
    IDWriteBitmapRenderTarget* target;
    IDWriteRenderingParams* params;
    IDWriteFactory2* factory;
    COLORREF color;
    const Marks* marks = nullptr;
};

class TextPainter : public IDWriteTextRenderer {
public:
    HRESULT __stdcall QueryInterface(REFIID id, void** out) override {
        *out = id == __uuidof(IUnknown) || id == __uuidof(IDWritePixelSnapping) || id == __uuidof(IDWriteTextRenderer) ? this : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
    ULONG __stdcall AddRef() override { return 1; }
    ULONG __stdcall Release() override { return 1; }
    HRESULT __stdcall IsPixelSnappingDisabled(void*, BOOL* v) override { return *v = FALSE, S_OK; }
    HRESULT __stdcall GetCurrentTransform(void*, DWRITE_MATRIX* m) override { return *m = {1, 0, 0, 1, 0, 0}, S_OK; }
    HRESULT __stdcall GetPixelsPerDip(void*, FLOAT* v) override { return *v = 1, S_OK; }

    HRESULT __stdcall DrawGlyphRun(void* context, FLOAT x, FLOAT y, DWRITE_MEASURING_MODE mode, const DWRITE_GLYPH_RUN* run,
                                   const DWRITE_GLYPH_RUN_DESCRIPTION* description, IUnknown* effect) override {
        const Canvas& c = *static_cast<Canvas*>(context);
        const COLORREF color = colorOf(c, effect);
        if (c.factory && isColored(run->fontFace)) {
            ComPtr<IDWriteColorGlyphRunEnumerator> layers;
            if (SUCCEEDED(c.factory->TranslateColorGlyphRun(x, y, run, description, mode, nullptr, 0, &layers))) {
                for (BOOL more = FALSE; SUCCEEDED(layers->MoveNext(&more)) && more;) {
                    const DWRITE_COLOR_GLYPH_RUN* l = nullptr;
                    if (FAILED(layers->GetCurrentRun(&l))) break;
                    auto byte = [](float v) { return BYTE(std::lround(std::clamp(v, 0.f, 1.f) * 255)); };
                    const COLORREF layer = l->paletteIndex == 0xffff ? color : RGB(byte(l->runColor.r), byte(l->runColor.g), byte(l->runColor.b));
                    c.target->DrawGlyphRun(l->baselineOriginX, l->baselineOriginY, mode, &l->glyphRun, c.params, layer);
                }
                return S_OK;
            }
        }
        if (!c.marks || !description || !description->clusterMap) return c.target->DrawGlyphRun(x, y, mode, run, c.params, color);
        const UINT32 start = description->textPosition, size = description->stringLength;
        const auto& ranges = c.marks->ranges;
        auto m = std::upper_bound(ranges.begin(), ranges.end(), start, [](uint32_t at, const auto& r) { return at < r.second; });
        for (UINT32 at = 0, glyph = 0; at < size;) {
            const bool marked = m != ranges.end() && m->first <= start + at;
            const UINT32 end = m == ranges.end() ? size : std::min(size, (marked ? m->second : m->first) - start);
            const UINT32 next = end == size ? run->glyphCount : UINT32(description->clusterMap[end] - description->clusterMap[0]);
            DWRITE_GLYPH_RUN part = *run;
            part.glyphIndices += glyph, part.glyphAdvances += glyph, part.glyphCount = next - glyph;
            if (part.glyphOffsets) part.glyphOffsets += glyph;
            if (part.glyphCount) c.target->DrawGlyphRun(x, y, mode, &part, c.params, marked ? textInk.color : color);
            for (; glyph < next; ++glyph) x += run->bidiLevel & 1 ? -run->glyphAdvances[glyph] : run->glyphAdvances[glyph];
            if (marked) ++m;
            at = end;
        }
        return S_OK;
    }
    HRESULT __stdcall DrawUnderline(void*, FLOAT, FLOAT, const DWRITE_UNDERLINE*, IUnknown*) override { return S_OK; }
    HRESULT __stdcall DrawStrikethrough(void* context, FLOAT x, FLOAT y, const DWRITE_STRIKETHROUGH* s, IUnknown* effect) override {
        const Canvas& c = *static_cast<Canvas*>(context);
        const int top = int(std::lround(y + s->offset));
        const RECT r{int(x), top, int(std::ceil(x + s->width)), top + std::max(1, int(std::lround(s->thickness)))};
        const HBRUSH brush = HBRUSH(GetStockObject(DC_BRUSH));
        SetDCBrushColor(c.dc, colorOf(c, effect));
        FillRect(c.dc, &r, brush);
        if (!c.marks) return S_OK;
        SetDCBrushColor(c.dc, textInk.color);
        RECT both;
        for (const RECT& place : c.marks->places) if (IntersectRect(&both, &place, &r)) FillRect(c.dc, &both, brush);
        return S_OK;
    }
    HRESULT __stdcall DrawInlineObject(void* context, FLOAT x, FLOAT y, IDWriteInlineObject* o, BOOL sideways, BOOL rtl, IUnknown* effect) override {
        return o->Draw(context, this, x, y, sideways, rtl, effect);
    }

private:
    static COLORREF colorOf(const Canvas& c, IUnknown* effect) { return effect ? static_cast<Ink*>(effect)->color : c.color; }
    bool isColored(IDWriteFontFace* face) {
        if (face != last_) {
            ComPtr<IDWriteFontFace2> f;
            colored_ = SUCCEEDED(face->QueryInterface(IID_PPV_ARGS(&f))) && f->IsColorFont();
            last_ = face;
        }
        return colored_;
    }
    IDWriteFontFace* last_ = nullptr;
    bool colored_ = false;
};
TextPainter painter;

IWICImagingFactory* imaging() {
    static IWICImagingFactory* factory = [] {
        IWICImagingFactory* f = nullptr;
        CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
        return f;
    }();
    return factory;
}

ComPtr<IWICBitmapFrameDecode> openPicture(const std::wstring& path) {
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (!path.empty() && imaging() && SUCCEEDED(imaging()->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)))
        decoder->GetFrame(0, &frame);
    return frame;
}

// A camera that was held upright writes that into the file and leaves the picture lying: this is the turn that is still to be made.
WICBitmapTransformOptions turnOf(IWICBitmapFrameDecode* frame) {
    constexpr int turns[] = {WICBitmapTransformRotate0, WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate180, WICBitmapTransformFlipVertical,
                             WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate90,
                             WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal, WICBitmapTransformRotate270};
    int turn = 0;
    ComPtr<IWICMetadataQueryReader> facts;
    if (SUCCEEDED(frame->GetMetadataQueryReader(&facts)))
        for (const wchar_t* where : {L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}"}) {  // JPEG, TIFF
            PROPVARIANT v;
            PropVariantInit(&v);
            if (SUCCEEDED(facts->GetMetadataByName(where, &v)) && v.vt == VT_UI2 && v.uiVal >= 1 && v.uiVal <= 8) turn = turns[v.uiVal - 1];
            PropVariantClear(&v);
        }
    return WICBitmapTransformOptions(turn);
}
bool isSideways(WICBitmapTransformOptions turn) { return turn & WICBitmapTransformRotate90; }  // 270 has it too

// A picture inside a text, or its description where there is no picture to show.
class InlinePicture : public IDWriteInlineObject {
public:
    InlinePicture(std::wstring path, int width, int height) : path_(std::move(path)), width_(width), height_(height) {}
    explicit InlinePicture(ComPtr<IDWriteTextLayout> words) : words_(std::move(words)) {}
    virtual ~InlinePicture() { DeleteObject(bitmap_); }

    HRESULT __stdcall QueryInterface(REFIID id, void** out) override {
        *out = id == __uuidof(IUnknown) || id == __uuidof(IDWriteInlineObject) ? this : nullptr;
        return *out ? (AddRef(), S_OK) : E_NOINTERFACE;
    }
    ULONG __stdcall AddRef() override { return ++users_; }
    ULONG __stdcall Release() override {
        const ULONG n = --users_;
        if (!n) delete this;
        return n;
    }
    HRESULT __stdcall GetMetrics(DWRITE_INLINE_OBJECT_METRICS* m) override {
        *m = {float(width_), float(height_), float(height_), FALSE};
        if (words_) {
            DWRITE_TEXT_METRICS t;
            DWRITE_LINE_METRICS l;
            UINT32 lines = 0;
            words_->GetMetrics(&t);
            const bool one = words_->GetLineMetrics(&l, 1, &lines) == S_OK;
            *m = {t.width, t.height, one ? l.baseline : t.height, FALSE};
        }
        return S_OK;
    }
    HRESULT __stdcall GetOverhangMetrics(DWRITE_OVERHANG_METRICS* m) override { return *m = {}, S_OK; }
    HRESULT __stdcall GetBreakConditions(DWRITE_BREAK_CONDITION* before, DWRITE_BREAK_CONDITION* after) override {
        *before = *after = DWRITE_BREAK_CONDITION_NEUTRAL;
        return S_OK;
    }
    HRESULT __stdcall Draw(void* context, IDWriteTextRenderer* renderer, FLOAT x, FLOAT y, BOOL, BOOL, IUnknown*) override {
        const Canvas& c = *static_cast<Canvas*>(context);
        if (words_) {
            Canvas own = c;
            const POINT inside{int(x) + 2, int(y) + 2};
            own.marks = nullptr;
            own.color = c.marks && std::ranges::any_of(c.marks->places, [&](const RECT& r) { return PtInRect(&r, inside); }) ? textInk.color : mutedInk.color;
            return words_->Draw(&own, renderer, x, y);
        }
        const RECT r{int(x), int(y), int(x) + width_, int(y) + height_};
        if (!RectVisible(c.dc, &r)) return S_OK;
        if (!tried_) load(c.dc);
        if (!bitmap_) return S_OK;
        const HDC from = CreateCompatibleDC(c.dc);
        const HGDIOBJ old = SelectObject(from, bitmap_);
        GdiAlphaBlend(c.dc, r.left, r.top, width_, height_, from, 0, 0, width_, height_, {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA});
        SelectObject(from, old);
        DeleteDC(from);
        return S_OK;
    }

private:
    void load(HDC dc) {
        tried_ = true;
        const auto frame = openPicture(path_);
        ComPtr<IWICFormatConverter> converted;
        ComPtr<IWICBitmapScaler> scaled;
        if (!frame) return;
        const WICBitmapTransformOptions turn = turnOf(frame.Get());
        const UINT w = UINT(isSideways(turn) ? height_ : width_), h = UINT(isSideways(turn) ? width_ : height_);
        if (FAILED(imaging()->CreateFormatConverter(&converted)) || FAILED(imaging()->CreateBitmapScaler(&scaled)) ||
            FAILED(converted->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
            FAILED(scaled->Initialize(converted.Get(), w, h, WICBitmapInterpolationModeFant))) return;
        ComPtr<IWICBitmapSource> ready = scaled;
        if (turn) {
            // Turned when it is small already, and from memory: the lines of the file come in the wrong order for it.
            ComPtr<IWICBitmap> lying;
            ComPtr<IWICBitmapFlipRotator> turned;
            if (FAILED(imaging()->CreateBitmapFromSource(scaled.Get(), WICBitmapCacheOnLoad, &lying)) || FAILED(imaging()->CreateBitmapFlipRotator(&turned)) ||
                FAILED(turned->Initialize(lying.Get(), turn))) return;
            ready = turned;
        }
        BITMAPINFO info{};
        info.bmiHeader = {sizeof info.bmiHeader, width_, -height_, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* pixels = nullptr;
        bitmap_ = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (bitmap_ && FAILED(ready->CopyPixels(nullptr, UINT(width_) * 4, UINT(width_) * 4 * UINT(height_), static_cast<BYTE*>(pixels)))) {
            DeleteObject(bitmap_);
            bitmap_ = nullptr;
        }
    }

    ULONG users_ = 1;
    std::wstring path_;
    int width_ = 0, height_ = 0;
    ComPtr<IDWriteTextLayout> words_;
    HBITMAP bitmap_ = nullptr;
    bool tried_ = false;
};

int px(float v) { return int(std::lround(v)); }

}  // namespace

// --- The window

void Preview::create(HWND parent, HINSTANCE instance) {
    WNDCLASSEXW c{sizeof c};
    c.lpfnWndProc = proc;
    c.hInstance = instance;
    c.style = CS_DBLCLKS;
    c.lpszClassName = L"SimpleMarkdownPreview";
    RegisterClassExW(&c);
    factory_ = fonts::factory();
    face_ = fonts::forDrawing();
    factory_.As(&factory2_);
    factory_->GetGdiInterop(&interop_);
    factory_->CreateRenderingParams(&params_);
    CreateWindowExW(0, c.lpszClassName, L"", WS_CHILD | WS_VSCROLL | WS_CLIPSIBLINGS, 0, 0, 0, 0, parent, nullptr, instance, this);
}

LRESULT CALLBACK Preview::proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_NCCREATE) {
        auto* me = static_cast<Preview*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        me->window_ = w;
        SetWindowLongPtrW(w, GWLP_USERDATA, LONG_PTR(me));
    }
    auto* me = reinterpret_cast<Preview*>(GetWindowLongPtrW(w, GWLP_USERDATA));
    return me ? me->handle(m, wp, lp) : DefWindowProcW(w, m, wp, lp);
}

LRESULT Preview::handle(UINT m, WPARAM wp, LPARAM lp) {
    const POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    const int line = px(em() * 1.5f);
    switch (m) {
        case WM_PAINT: paint(); return 0;
        case WM_ERASEBKGND: return 1;
        case WM_SIZE:
            if (const SIZE s{LOWORD(lp), HIWORD(lp)}; s.cx != size_.cx || s.cy != size_.cy) {
                const LONG before = std::exchange(size_, s).cx;
                if (s.cx != before) forget(before != 0);  // without a width every guess was far too high
                changed();
            }
            return 0;
        case WM_VSCROLL: {
            SCROLLINFO i{sizeof i, SIF_ALL};
            GetScrollInfo(window_, SB_VERT, &i);
            switch (LOWORD(wp)) {
                case SB_LINEUP: userScroll(-line); break;
                case SB_LINEDOWN: userScroll(line); break;
                case SB_PAGEUP: userScroll(line - size_.cy); break;
                case SB_PAGEDOWN: userScroll(size_.cy - line); break;
                case SB_THUMBTRACK:
                case SB_THUMBPOSITION:
                    setY(i.nTrackPos);
                    if (onScroll) onScroll();
                    break;
                default: break;
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (GET_KEYSTATE_WPARAM(wp) & MK_CONTROL) {
                zoomWheel_ += delta;
                const int steps = zoomWheel_ / WHEEL_DELTA;
                zoomWheel_ -= steps * WHEEL_DELTA;
                if (steps && onZoom) onZoom(steps);
                return 0;
            }
            UINT lines = 3;
            SystemParametersInfoW(SPI_GETWHEELSCROLLLINES, 0, &lines, 0);
            const int each = lines == WHEEL_PAGESCROLL ? size_.cy - line : int(lines) * line;
            wheel_ -= delta * each;
            const int dy = wheel_ / WHEEL_DELTA;
            wheel_ -= dy * WHEEL_DELTA;
            userScroll(dy);
            return 0;
        }
        case WM_KEYDOWN:
            if (GetKeyState(VK_SHIFT) < 0 || GetKeyState(VK_MENU) < 0 || (GetKeyState(VK_CONTROL) < 0) != (wp == 'A' || wp == 'C')) break;
            switch (wp) {
                case VK_UP: userScroll(-line * 2); break;
                case VK_DOWN: userScroll(line * 2); break;
                case VK_PRIOR: userScroll(line - size_.cy); break;
                case VK_NEXT: userScroll(size_.cy - line); break;
                case VK_HOME: scrollToLine(0); if (onScroll) onScroll(); break;
                case VK_END: scrollToEnd(); if (onScroll) onScroll(); break;
                case 'A': select(0, doc_.size); break;
                case 'C': copy(); break;
                default: return DefWindowProcW(window_, m, wp, lp);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            SetFocus(window_);
            SetCapture(window_);
            selecting_ = true;
            dragged_ = false;
            pressedHint_ = !hint_.empty();
            pressedLink_ = linkAt(p);
            pressedTask_ = taskAt(p);
            const uint32_t at = spotAt(p).at;
            select(wp & MK_SHIFT ? selectFrom_ : at, at);
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            if (const int task = taskAt(p); task >= 0) {  // the second click of a quick pair
                pressedTask_ = task;
                return 0;
            }
            const Spot s = spotAt(p);
            if (s.block < 0) return 0;
            const Piece& piece = doc_.blocks[size_t(s.block)].pieces[size_t(s.piece)];
            size_t a = std::min<size_t>(s.at - piece.at, piece.text.size()), b = a;
            auto word = [&](size_t i) { return IsCharAlphaNumericW(piece.text[i]) || piece.text[i] == L'_'; };
            while (a > 0 && word(a - 1)) --a;
            while (b < piece.text.size() && word(b)) ++b;
            select(piece.at + uint32_t(a), piece.at + uint32_t(b));
            return 0;
        }
        case WM_MOUSEMOVE: mouseMove(p); return 0;
        case WM_LBUTTONUP: {
            const bool hint = std::exchange(pressedHint_, false) && !hint_.empty();
            if (GetCapture() == window_) ReleaseCapture();
            if (hint) {
                if (p.x >= 0 && p.y >= 0 && p.x < size_.cx && p.y < size_.cy && onHintClick) onHintClick();
                return 0;
            }
            if (const int task = std::exchange(pressedTask_, -1); task >= 0 && !dragged_ && taskAt(p) == task) {
                if (onTask) onTask(doc_.blocks[size_t(task)].task);
                return 0;
            }
            if (pressedLink_ >= 0 && !dragged_ && linkAt(p) == pressedLink_ && onLink) {
                const std::wstring target = doc_.links[size_t(pressedLink_)];  // the document may go away with the click
                pressedLink_ = -1;
                onLink(target);
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            selecting_ = pressedHint_ = false;
            KillTimer(window_, kDrag);
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                POINT at;
                GetCursorPos(&at);
                ScreenToClient(window_, &at);
                SetCursor(LoadCursorW(nullptr, linkAt(at) >= 0 || taskAt(at) >= 0 ? IDC_HAND : spotAt(at).inside ? IDC_IBEAM : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_SETFOCUS: if (onFocus) onFocus(); return 0;
        case WM_TIMER:
            if (wp == kMeasure) measureMore();
            if (wp == kDrag) {
                POINT at;
                GetCursorPos(&at);
                ScreenToClient(window_, &at);
                userScroll(at.y < 0 ? at.y : at.y > size_.cy ? at.y - size_.cy : 0);
                mouseMove(at);
            }
            return 0;
        case WM_GETDLGCODE: return DLGC_WANTARROWS | DLGC_WANTCHARS;
        default: break;
    }
    return DefWindowProcW(window_, m, wp, lp);
}

void Preview::setTheme(const Theme& theme) {
    theme_ = &theme;
    textInk.color = theme.text;
    linkInk.color = theme.link;
    mutedInk.color = theme.muted;
    for (size_t i = 0; i < std::size(codeInks); ++i) codeInks[i].color = theme.code[i];
    InvalidateRect(window_, nullptr, FALSE);
}

void Preview::setHint(std::wstring words) {
    if (words == hint_) return;
    hint_ = std::move(words);
    InvalidateRect(window_, nullptr, FALSE);
}

void Preview::setScale(float pixels) {
    if (scale_ == pixels) return;
    offset_ = int(float(offset_) * pixels / scale_);
    scale_ = pixels;
    for (auto& f : formats_) f.Reset();
    forget(true);
    changed();
}

void Preview::reload() {
    forget(true);
    changed();
}

// --- Laying out

int Preview::gap(int i) const {
    return px(doc_.blocks[size_t(i)].gap * em()) + (i == 0 ? px(em() * 1.3f) : 0);
}
// The text stands in the middle of the room there is without what is open beside it.
int Preview::margin() const { return std::max(px(em() * 1.7f), (int(size_.cx) + beside_ - px(em() * kWidest)) / 2); }
int Preview::width() const { return std::max(px(em() * 4), std::min(int(size_.cx) - margin() - px(em() * 1.7f), px(em() * kWidest))); }
int Preview::left() const { return std::max(px(em() * 0.5f), std::min(margin(), int(size_.cx) - width() - px(em() * 1.7f))); }

IDWriteTextFormat* Preview::format(int kind) {
    auto& f = formats_[kind];
    if (!f) {
        const bool code = kind == CodeText, head = kind >= H1 && kind <= H6;
        const float size = em() * kSizes[kind] * face_.fit;
        factory_->CreateTextFormat(face_.family.c_str(), face_.collection.Get(), head ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                   DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &f);
        if (code) f->SetIncrementalTabStop(std::max(1.f, size * face_.space * 4));
        // Lines of one height, whatever other fonts a line needs.
        const float line = float(px(em() * kSizes[kind] * (head ? 1.35f : code ? 1.4f : 1.5f)));
        f->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_UNIFORM, line, float(px((line - face_.natural * size) / 2 + face_.up * size)));
    }
    return f.Get();
}

ComPtr<IDWriteTextLayout> Preview::layOut(const Piece& p, int kind, float width, Table::Align align) {
    ComPtr<IDWriteTextLayout> l;
    IDWriteTextFormat* const f = format(kind);
    if (FAILED(factory_->CreateTextLayout(p.text.data(), UINT32(p.text.size()), f, std::max(1.f, width), kHuge, &l))) return l;
    const float size = f->GetFontSize();
    for (const Span& s : p.spans) {
        const DWRITE_TEXT_RANGE r{s.start, s.size};
        if (s.style & Bold) l->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, r);
        if (s.style & Italic) l->SetFontStyle(DWRITE_FONT_STYLE_ITALIC, r);
        if (s.style & Small) l->SetFontSize(size * 0.78f, r);
        if (const int ink = s.style >> kInkShift) l->SetDrawingEffect(&codeInks[ink], r);
        if (s.style & Strike) l->SetStrikethrough(TRUE, r);
        if (s.style & Mono) l->SetDrawingEffect(&textInk, r);  // its ground is darker: a muted word could hardly be read there
        if (s.link >= 0) l->SetDrawingEffect(&linkInk, r);
    }
    if (kind == H6) {
        l->SetDrawingEffect(&mutedInk, {0, UINT32(p.text.size())});
        for (const Span& s : p.spans) if (s.style & Mono) l->SetDrawingEffect(&textInk, {s.start, s.size});
    }
    for (const Picture& pic : p.pictures) {
        const std::wstring path = linkedFile(folder_, pic.source);
        UINT w = 0, h = 0;
        ComPtr<IDWriteInlineObject> o;
        if (const auto frame = openPicture(path); frame && SUCCEEDED(frame->GetSize(&w, &h)) && w && h && double(w) * h <= kLargestPicture) {
            float pw = float(w), ph = float(h);
            if (isSideways(turnOf(frame.Get()))) std::swap(pw, ph);
            if (pic.width && pic.height) pw = float(pic.width), ph = float(pic.height);
            else if (pic.width) ph *= float(pic.width) / pw, pw = float(pic.width);
            else if (pic.height) pw *= float(pic.height) / ph, ph = float(pic.height);
            const float shrink = std::min(1.f, width / (pw * scale_)) * scale_;
            o.Attach(new InlinePicture(path, std::max(1, int(pw * shrink)), std::clamp(int(ph * shrink), 1, 20000)));
        } else {
            std::wstring words = pic.alt;
            if (words.empty()) words = pic.source.substr(pic.source.find_last_of(L"/\\") + 1);
            words = L"[" + words + L"]";
            ComPtr<IDWriteTextLayout> alt;
            factory_->CreateTextLayout(words.data(), UINT32(words.size()), format(Body), width, kHuge, &alt);
            if (!alt) continue;
            o.Attach(new InlinePicture(alt));
        }
        l->SetInlineObject(o.Get(), {pic.at, 1});
        l->SetLineSpacing(DWRITE_LINE_SPACING_METHOD_DEFAULT, 0, 0);  // lines grow with what is in them
    }
    if (align == Table::Center) l->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    if (align == Table::Right) l->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
    return l;
}

// The widths of a table's columns: what their texts need when there is room, and otherwise a fair share of it.
const std::vector<float>& Preview::columns(int table) {
    auto& widths = columns_[size_t(table)];
    if (!widths.empty()) return widths;
    const Table& t = doc_.tables[size_t(table)];
    const size_t n = t.columns.size();
    const float room = float(width()) - doc_.blocks[size_t(t.firstRow)].indent * em() - 1, pad = 2 * kCellX * em();
    std::vector<float> least(n), most(n);
    for (size_t c = 0; c < n; ++c) {
        // Measuring every cell of a long table takes too long. The widest is among those with the most letters.
        std::vector<std::pair<size_t, int>> longest;
        for (int r = 0; r < t.rows; ++r) {
            const Block& b = doc_.blocks[size_t(t.firstRow + r)];
            if (c >= b.pieces.size()) continue;
            size_t word = 0, run = 0;
            for (const wchar_t ch : b.pieces[c].text) word = std::max(word, run = ch == L' ' || ch == L'\n' ? 0 : run + 1);
            longest.push_back({b.pieces[c].text.size() + word * 2, r});
        }
        const size_t look = std::min<size_t>(longest.size(), 8);
        std::partial_sort(longest.begin(), longest.begin() + ptrdiff_t(look), longest.end(), std::greater<>());
        if (t.rows) longest.push_back({0, 0});  // the head is bold
        for (size_t i = 0; i < longest.size(); ++i) {
            if (i >= look && i + 1 != longest.size()) continue;
            const Block& b = doc_.blocks[size_t(t.firstRow + longest[i].second)];
            if (c >= b.pieces.size()) continue;
            const auto l = layOut(b.pieces[c], Body, std::max(1.f, room - pad), Table::Left);
            if (!l) continue;
            FLOAT word = 0;
            DWRITE_TEXT_METRICS m;
            l->DetermineMinWidth(&word);
            l->SetMaxWidth(kHuge);
            l->GetMetrics(&m);
            least[c] = std::max(least[c], std::ceil(std::min(word, room)) + pad + 1);
            most[c] = std::max(most[c], std::ceil(m.widthIncludingTrailingWhitespace) + pad + 1);
        }
        least[c] = std::max(least[c], pad + 1);
        most[c] = std::max(most[c], least[c]);
    }
    // A column that needs no more than its fair part gets all it needs, as long as the others can still hold their words.
    std::vector<char> settled(n, 0);
    float left = room;
    auto sum = [&](const std::vector<float>& v) {
        float all = 0;
        for (size_t c = 0; c < n; ++c) all += settled[c] ? 0 : v[c];
        return all;
    };
    widths.assign(n, 0);
    for (bool again = true; again;) {
        again = false;
        const auto open = float(std::count(settled.begin(), settled.end(), char(0)));
        for (size_t c = 0; c < n; ++c) {
            if (settled[c] || most[c] > left / open || sum(least) - least[c] > left - most[c]) continue;
            widths[c] = most[c];
            left -= most[c];
            settled[c] = 1;
            again = true;
            break;
        }
    }
    const float sumLeast = sum(least), sumMost = sum(most);
    for (size_t c = 0; c < n; ++c) {
        if (settled[c]) continue;
        if (sumMost <= left) widths[c] = most[c];
        else if (sumLeast >= left) widths[c] = std::max(pad + 1, std::floor(least[c] * left / sumLeast));
        else widths[c] = std::floor(least[c] + (most[c] - least[c]) * (left - sumLeast) / (sumMost - sumLeast));
    }
    return widths;
}

std::unique_ptr<Preview::Laid> Preview::build(int i, int& height) {
    const Block& b = doc_.blocks[size_t(i)];
    auto laid = std::make_unique<Laid>();
    const float x = b.indent * em(), room = float(width()) - x;
    float content = 0;
    auto heightOf = [](IDWriteTextLayout* l) {
        DWRITE_TEXT_METRICS m{};
        if (l) l->GetMetrics(&m);
        return std::ceil(m.height);
    };
    switch (b.kind) {
        case Kind::Rule: content = float(std::max(1, px(scale_))); break;
        case Kind::Code: {
            const float pad = kCodePad * em();
            Cell c{layOut(b.pieces[0], CodeText, room - 2 * pad, Table::Left), x + pad, b.first ? float(px(pad * 0.8f)) : 0, room - 2 * pad};
            content = c.y + heightOf(c.layout.Get()) + (b.last ? float(px(pad * 0.8f)) : 0);
            laid->cells.push_back(std::move(c));
            break;
        }
        case Kind::Row: {
            const auto& widths = columns(b.table);
            const Table& t = doc_.tables[size_t(b.table)];
            const float padX = kCellX * em(), padY = float(px(kCellY * em()));
            float at = x;
            for (size_t c = 0; c < b.pieces.size() && c < widths.size(); ++c) {
                const float inner = widths[c] - 2 * padX;
                Cell cell{layOut(b.pieces[c], Body, inner, t.columns[c]), at + padX, padY, inner};
                content = std::max(content, heightOf(cell.layout.Get()) + 2 * padY + 1);
                laid->cells.push_back(std::move(cell));
                at += widths[c];
            }
            break;
        }
        case Kind::Text: {
            Cell c{layOut(b.pieces[0], b.heading, room, Table::Left), x, 0, room};
            content = heightOf(c.layout.Get());
            if (b.heading == 1 || b.heading == 2) content += float(px(em() * 0.35f));  // room for the line under it
            laid->cells.push_back(std::move(c));
            break;
        }
    }
    if (b.marker != Marker::None && b.marker != Marker::Open) {
        const std::wstring sign = b.marker == Marker::Bullet ? L"\x2022" : b.marker == Marker::Done ? L"\x2713" : std::to_wstring(b.number) + L".";
        factory_->CreateTextLayout(sign.data(), UINT32(sign.size()), format(MarkerText), (kList + 1) * em(), kHuge, &laid->marker);
        if (laid->marker) {
            laid->marker->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
            laid->marker->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            if (b.marker == Marker::Done) {  // it sits in the middle of its box
                laid->marker->SetMaxWidth(kBox * em());
                laid->marker->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                laid->marker->SetFontSize(em() * 0.8f, {0, 1});
                laid->marker->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, {0, 1});
            }
        }
    }
    height = gap(i) + int(std::ceil(content)) + (i == count() - 1 ? px(em() * 3) : 0);
    return laid;
}

int Preview::guess(int i) const {
    const Block& b = doc_.blocks[size_t(i)];
    const float room = std::max(em() * 4, float(width()) - b.indent * em());
    float lines = 0;
    for (const Piece& p : b.pieces) {
        const float own = b.kind == Kind::Row ? room / float(doc_.tables[size_t(b.table)].columns.size()) : room;
        float n = 1 + std::floor(float(p.text.size()) * 0.5f * em() * kSizes[b.heading] / own);
        if (b.kind == Kind::Code) n = 1 + float(std::count(p.text.begin(), p.text.end(), L'\n'));
        lines = std::max(lines, n);
    }
    const float pad = b.kind == Kind::Row ? 2 * kCellY : b.kind == Kind::Code ? (float(b.first) + float(b.last)) * kCodePad * 0.8f : 0;
    return gap(i) + px((lines * (b.kind == Kind::Code ? 1.23f : 1.5f * kSizes[b.heading]) + pad) * em());
}

bool Preview::ensure(int i) {
    const size_t n = size_t(i);
    if (laid_[n]) return false;
    int height = 0;
    laid_[n] = build(i, height);
    live_.push_back(i);
    const bool other = height != heights_[n];
    heights_[n] = height;
    exact_[n] = 1;
    topsOld_ = topsOld_ || other;
    return other;
}

void Preview::forget(bool keepHeights) {
    for (auto& l : laid_) l.reset();
    live_.clear();
    columns_.assign(doc_.tables.size(), {});
    exact_.assign(doc_.blocks.size(), 0);
    if (!keepHeights) {
        heights_.resize(doc_.blocks.size());
        for (int i = 0; i < count(); ++i) heights_[size_t(i)] = guess(i);
    }
    topsOld_ = true;
    measured_ = 0;
}

void Preview::refreshTops() {
    if (!topsOld_) return;
    tops_.resize(doc_.blocks.size() + 1);
    int y = 0;
    for (size_t i = 0; i < heights_.size(); ++i) {
        tops_[i] = y;
        y += heights_[i];
    }
    tops_[heights_.size()] = y;
    topsOld_ = false;
}

void Preview::setDoc(Doc doc, const std::wstring& folder, bool sameText) {
    const bool moved = folder != folder_;
    folder_ = folder;
    if (!sameText) {
        doc_ = std::move(doc);
        laid_.clear();
        laid_.resize(doc_.blocks.size());
        forget(false);
        anchor_ = offset_ = 0;
    } else {
        // What is above and below the change stays as it is.
        const int before = count(), now = int(doc.blocks.size());
        auto same = [&](int o, int n) {
            const Block &a = doc_.blocks[size_t(o)], &b = doc.blocks[size_t(n)];
            return a.looksLike(b) && (a.kind != Kind::Row || doc_.tables[size_t(a.table)].columns == doc.tables[size_t(b.table)].columns);
        };
        int head = 0, tail = 0;
        while (head < before && head < now && same(head, head)) ++head;
        while (tail < before - head && tail < now - head && same(before - 1 - tail, now - 1 - tail)) ++tail;
        // The rows of a table share its widths, and the last block has the empty end below it.
        auto whole = [&](const Doc& d, int n) {
            const Block& b = d.blocks[size_t(n)];
            if (b.kind != Kind::Row) return true;
            const Table& t = d.tables[size_t(b.table)];
            return t.firstRow + t.rows <= head || t.firstRow >= int(d.blocks.size()) - tail;
        };
        std::vector<std::unique_ptr<Laid>> laid;
        laid.resize(size_t(now));
        std::vector<int> heights(size_t(now), -1);
        std::vector<char> exact(size_t(now), 0);
        const Doc old = std::move(doc_);
        doc_ = std::move(doc);
        for (int n = 0; n < now; ++n) {
            const int o = n < head ? n : n >= now - tail ? n - now + before : -1;
            if (o < 0) continue;
            heights[size_t(n)] = heights_[size_t(o)];
            if ((o == 0) != (n == 0) || (o == before - 1) != (n == now - 1) || !whole(old, o) || !whole(doc_, n)) continue;
            laid[size_t(n)] = std::move(laid_[size_t(o)]);
            exact[size_t(n)] = exact_[size_t(o)];
        }
        laid_ = std::move(laid);
        heights_ = std::move(heights);
        exact_ = std::move(exact);
        live_.clear();
        for (int n = 0; n < now; ++n) {
            if (heights_[size_t(n)] < 0) heights_[size_t(n)] = guess(n);
            if (laid_[size_t(n)]) live_.push_back(n);
        }
        columns_.assign(doc_.tables.size(), {});
        topsOld_ = true;
        measured_ = 0;
        if (anchor_ >= before - tail) anchor_ += now - before;
        else if (anchor_ >= head) anchor_ = std::min(anchor_, std::max(0, now - tail - 1));
        anchor_ = std::clamp(anchor_, 0, std::max(0, now - 1));
        if (moved) forget(true);  // the pictures may be other ones there
    }
    selectFrom_ = selectTo_ = 0;
    pressedLink_ = pressedTask_ = -1;
    found_.clear();
    shown_ = -1;
    changed();
}

void Preview::changed() {
    if (!size_.cx || !size_.cy) return;
    if (count()) {
        ensure(anchor_);
        offset_ = std::clamp(offset_, 0, std::max(0, heights_[size_t(anchor_)] - 1));
        clampEnd(nullptr);
    }
    settle();
    if (measured_ < count()) SetTimer(window_, kMeasure, USER_TIMER_MINIMUM, nullptr);
    InvalidateRect(window_, nullptr, FALSE);
}

// Finds out the heights of the blocks nobody has looked at yet, a little at a time, until the scroll bar is exact.
void Preview::measureMore() {
    LARGE_INTEGER start, now, frequency;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&start);
    for (; measured_ < count(); ++measured_) {
        const size_t i = size_t(measured_);
        if (exact_[i]) continue;
        int height = 0;
        build(measured_, height);
        topsOld_ = topsOld_ || height != heights_[i];
        heights_[i] = height;
        exact_[i] = 1;
        QueryPerformanceCounter(&now);
        if ((now.QuadPart - start.QuadPart) * 1000 > 6 * frequency.QuadPart) break;
    }
    if (measured_ >= count()) KillTimer(window_, kMeasure);
    updateBar();
}

// --- Moving

void Preview::settle() {
    int y = -offset_, i = anchor_;
    for (; i < count() && y < size_.cy; ++i) {
        ensure(i);
        y += heights_[size_t(i)];
    }
    const int low = anchor_ - kAround, high = i + kAround;
    std::erase_if(live_, [&](int n) {
        const bool away = n < low || n > high;
        if (away) laid_[size_t(n)].reset();
        return away;
    });
    updateBar();
}

void Preview::updateBar() {
    refreshTops();
    const int total = count() ? tops_.back() : 0;
    SCROLLINFO i{sizeof i, SIF_RANGE | SIF_PAGE | SIF_POS | SIF_DISABLENOSCROLL, 0, std::max(0, total - 1), UINT(size_.cy),
                 count() ? tops_[size_t(anchor_)] + offset_ : 0, 0};
    SetScrollInfo(window_, SB_VERT, &i, TRUE);
    if (onPlace && std::exchange(told_, anchor_) != anchor_) onPlace();
}

// Holds the end of the text at the bottom of the window. Takes from moved what was too much.
void Preview::clampEnd(int* moved) {
    int i = count(), room = size_.cy;
    while (i > 0 && room > 0) {
        --i;
        ensure(i);
        room -= heights_[size_t(i)];
    }
    const int last = i, lastOffset = std::max(0, -room);
    if (anchor_ < last || (anchor_ == last && offset_ <= lastOffset)) return;
    if (moved) {
        int over = offset_ - lastOffset;
        for (int n = last; n < anchor_; ++n) over += heights_[size_t(n)];
        *moved -= over;
    }
    anchor_ = last;
    offset_ = lastOffset;
}

int Preview::moveBy(int dy) {
    if (!count() || !dy) return 0;
    int moved = dy;
    offset_ += dy;
    while (offset_ < 0 && anchor_ > 0) {
        ensure(--anchor_);
        offset_ += heights_[size_t(anchor_)];
    }
    if (offset_ < 0) {
        moved -= offset_;
        offset_ = 0;
    }
    if (dy > 0) {
        for (ensure(anchor_); anchor_ < count() - 1 && offset_ >= heights_[size_t(anchor_)]; ensure(anchor_)) offset_ -= heights_[size_t(anchor_++)];
        clampEnd(&moved);
    }
    return moved;
}

void Preview::userScroll(int dy) {
    const int moved = moveBy(dy);
    if (!moved) return;
    settle();
    // The part that stays in view is moved as it is; only what comes in is drawn.
    if (std::abs(moved) < size_.cy) ScrollWindowEx(window_, 0, -moved, nullptr, nullptr, nullptr, nullptr, SW_INVALIDATE);
    else InvalidateRect(window_, nullptr, FALSE);
    UpdateWindow(window_);
    if (onScroll) onScroll();
}

void Preview::setY(int y) {
    if (!count()) return;
    refreshTops();
    const int i = std::clamp(int(std::upper_bound(tops_.begin(), tops_.end(), y) - tops_.begin()) - 1, 0, count() - 1);
    anchor_ = i;
    offset_ = std::max(0, y - tops_[size_t(i)]);
    changed();
}

void Preview::scrollToEnd() {
    if (!count()) return;
    anchor_ = count() - 1;
    offset_ = 1 << 24;
    clampEnd(nullptr);
    changed();
}

bool Preview::atEnd() {
    if (!count()) return true;
    const int a = anchor_, o = offset_;
    const bool more = moveBy(1) != 0;
    anchor_ = a;
    offset_ = o;
    return !more;
}

double Preview::topLine() {
    if (!count() || (anchor_ == 0 && offset_ == 0)) return 0;
    const int from = doc_.blocks[size_t(anchor_)].line;
    const int to = anchor_ + 1 < count() ? doc_.blocks[size_t(anchor_) + 1].line : doc_.lines;
    return from + double(to - from) * offset_ / std::max(1, heights_[size_t(anchor_)]);
}

void Preview::scrollToLine(double line) {
    if (!count()) return;
    int i = 0;
    while (i + 1 < count() && doc_.blocks[size_t(i) + 1].line <= line) ++i;
    ensure(i);
    const int from = doc_.blocks[size_t(i)].line, to = i + 1 < count() ? doc_.blocks[size_t(i) + 1].line : doc_.lines;
    const double part = to > from ? std::clamp((line - from) / (to - from), 0.0, 1.0) : 0;
    const int offset = line <= 0 ? 0 : int(part * heights_[size_t(i)]);
    if (i == anchor_ && offset == offset_) return;
    anchor_ = i;
    offset_ = offset;
    changed();
}

void Preview::scrollToBlock(int i) {
    anchor_ = i;
    ensure(anchor_);
    offset_ = std::max(0, gap(anchor_) - px(em() * 0.5f));
    changed();
}

bool Preview::scrollToAnchor(const std::wstring& name) {
    for (const Anchor& a : doc_.anchors) {
        if (CompareStringOrdinal(a.name.c_str(), -1, name.c_str(), -1, TRUE) != CSTR_EQUAL || a.block >= count()) continue;
        scrollToBlock(a.block);
        return true;
    }
    return false;
}

int Preview::headingsBelowIt() const {
    int n = 0;
    for (size_t i = size_t(anchor_) + 1; i < doc_.blocks.size() && doc_.blocks[i].line == blockAtTop(); ++i) n += doc_.blocks[i].heading && !doc_.blocks[i].goesOn;
    return n;
}

void Preview::scrollToHeading(int index) {
    for (int i = 0; i < count(); ++i) {
        const Block& b = doc_.blocks[size_t(i)];
        if (b.heading && !b.goesOn && index-- == 0) return scrollToBlock(i);
    }
}

// --- Drawing

void Preview::fill(HDC dc, float l, float t, float r, float b, COLORREF c) {
    const RECT rect{px(l), px(t), px(r), px(b)};
    SetDCBrushColor(dc, c);
    FillRect(dc, &rect, HBRUSH(GetStockObject(DC_BRUSH)));
}

void Preview::fillRange(HDC dc, const Cell& cell, float x, float y, uint32_t start, uint32_t size, COLORREF c, float grow, std::vector<RECT>* places) {
    DWRITE_HIT_TEST_METRICS few[8];
    std::vector<DWRITE_HIT_TEST_METRICS> many;
    DWRITE_HIT_TEST_METRICS* m = few;
    UINT32 n = 0;
    HRESULT r = cell.layout->HitTestTextRange(start, size, x + cell.x, y + cell.y, few, 8, &n);
    if (r == E_NOT_SUFFICIENT_BUFFER) {
        many.resize(n);
        m = many.data();
        r = cell.layout->HitTestTextRange(start, size, x + cell.x, y + cell.y, m, n, &n);
    }
    if (FAILED(r)) return;
    // Beside a picture a line is as high as the picture; the words stand at its foot.
    if (grow > 0)
        for (UINT32 i = 0; i < n; ++i)
            if (const float words = 1.5f * em(); m[i].height > 2 * em()) m[i].top += m[i].height - words, m[i].height = words;
    for (UINT32 i = 0; i < n; ++i) {
        fill(dc, m[i].left - grow, m[i].top + grow, m[i].left + m[i].width + grow, m[i].top + m[i].height - grow, c);
        if (places) places->push_back({px(m[i].left), px(m[i].top), px(m[i].left + m[i].width), px(m[i].top + m[i].height)});
    }
}

void Preview::drawBlock(HDC dc, int i, int y) {
    const Block& b = doc_.blocks[size_t(i)];
    const Laid& laid = *laid_[size_t(i)];
    const float x = float(left()), top = float(y + gap(i)), indent = x + b.indent * em();
    const float bottom = float(y + heights_[size_t(i)] - (i == count() - 1 ? px(em() * 3) : 0)), right = x + float(width());
    const float hair = float(std::max(1, px(scale_)));

    for (const Bar& bar : b.bars) {
        bool goesOn = false;
        if (i > 0)
            for (const Bar& above : doc_.blocks[size_t(i) - 1].bars) goesOn = goesOn || above.id == bar.id;
        const float at = x + bar.x * em();
        fill(dc, at, goesOn ? float(y) : top, at + 0.22f * em(), bottom, theme_->tones[int(bar.tone)]);
    }
    COLORREF color = theme_->text;
    if (b.title) color = b.kind == Kind::Row ? theme_->text : theme_->titles[int(b.tone)];
    else if (b.kind == Kind::Text && !b.bars.empty() && b.bars.back().tone == Tone::Quote) color = theme_->muted;

    switch (b.kind) {
        case Kind::Rule: fill(dc, indent, top, right, top + hair, theme_->line); break;
        case Kind::Code: fill(dc, indent, top, right, bottom, theme_->codeBack); break;
        case Kind::Text:
            if (b.heading == 1 || b.heading == 2) fill(dc, indent, bottom - hair, right, bottom, theme_->line);
            break;
        case Kind::Row: {
            const auto& widths = columns(b.table);
            float end = indent;
            for (const float w : widths) end += w;
            if (b.title) fill(dc, indent, top, end, bottom, theme_->headBack);
            if (b.first) fill(dc, indent, top, end + hair, top + hair, theme_->line);
            fill(dc, indent, bottom - hair, end + hair, bottom, theme_->line);
            float at = indent;
            fill(dc, at, top, at + hair, bottom, theme_->line);
            for (const float w : widths) at += w, fill(dc, at, top, at + hair, bottom, theme_->line);
            break;
        }
    }

    Canvas canvas{dc, target_.Get(), params_.Get(), factory2_.Get(), color};
    const uint32_t from = std::min(selectFrom_, selectTo_), to = std::max(selectFrom_, selectTo_);
    for (size_t p = 0; p < laid.cells.size(); ++p) {
        const Cell& cell = laid.cells[p];
        if (!cell.layout) continue;
        const Piece& piece = b.pieces[p];
        for (const Span& s : piece.spans)
            if (s.style & Mono) fillRange(dc, cell, x, top, s.start, s.size, theme_->monoBack, std::round(scale_ * 1.5f));
        Marks marks;
        auto mark = [&](uint32_t start, uint32_t size, COLORREF ground) {
            fillRange(dc, cell, x, top, start, size, ground, 0, &marks.places);
            marks.add(start, start + size);
        };
        const auto first = std::lower_bound(found_.begin(), found_.end(), std::pair(i, int(p)), [](const Found& f, const std::pair<int, int>& k) {
            return std::pair(f.block, f.piece) < k;
        });
        for (auto f = first; f != found_.end() && f->block == i && f->piece == int(p); ++f)
            mark(uint32_t(f->match.start), uint32_t(f->match.size), f - found_.begin() == shown_ ? theme_->matchNow : theme_->match);
        const uint32_t a = std::max(from, piece.at), e = std::min(to, piece.at + uint32_t(piece.text.size()));
        if (a < e) mark(a - piece.at, e - a, theme_->selection);
        canvas.marks = marks.ranges.empty() ? nullptr : &marks;
        cell.layout->Draw(&canvas, &painter, x + cell.x, top + cell.y);
    }
    const float down = top + (b.kind == Kind::Code ? laid.cells[0].y : 0);
    const float sign = x + b.sign * em();
    float at = sign - (kList + 1.45f) * em();
    canvas.color = theme_->text, canvas.marks = nullptr;
    if (b.marker == Marker::Open || b.marker == Marker::Done) {
        const RECT box = boxOf(i, y);
        at = float(box.left);
        fill(dc, at, float(box.top), float(box.right), float(box.bottom), b.marker == Marker::Done ? theme_->link : theme_->muted);
        if (b.marker == Marker::Open) fill(dc, at + hair, float(box.top) + hair, float(box.right) - hair, float(box.bottom) - hair, theme_->back);
        canvas.color = theme_->back;
    }
    if (laid.marker) laid.marker->Draw(&canvas, &painter, at, down);
}

void Preview::paint() {
    PAINTSTRUCT ps;
    const HDC screen = BeginPaint(window_, &ps);
    RECT& r = ps.rcPaint;
    if (r.right > r.left && r.bottom > r.top) {
        if (!target_ || targetSize_.cx < size_.cx || targetSize_.cy < size_.cy || targetSize_.cx > size_.cx + 400 || targetSize_.cy > size_.cy + 400) {
            targetSize_ = size_;
            if (target_) target_->Resize(UINT32(size_.cx), UINT32(size_.cy));
            else {
                interop_->CreateBitmapRenderTarget(screen, UINT32(size_.cx), UINT32(size_.cy), &target_);
                if (target_) target_->SetPixelsPerDip(1);
            }
        }
        if (target_) {
            const HDC dc = target_->GetMemoryDC();
            const int state = SaveDC(dc);
            IntersectClipRect(dc, r.left, r.top, r.right, r.bottom);
            fill(dc, float(r.left), float(r.top), float(r.right), float(r.bottom), theme_->back);
            int y = -offset_;
            for (int i = anchor_; i < count() && y < r.bottom; ++i) {
                ensure(i);
                if (y + heights_[size_t(i)] > r.top) drawBlock(dc, i, y);
                y += heights_[size_t(i)];
            }
            if (!hint_.empty()) {
                Ptr<IDWriteTextLayout> layout;
                const float side = 2 * em();
                if (SUCCEEDED(factory_->CreateTextLayout(hint_.c_str(), UINT32(hint_.size()), format(Body), std::max(1.f, float(size_.cx) - 2 * side), float(size_.cy), &layout))) {
                    layout->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                    layout->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                    Canvas canvas{dc, target_.Get(), params_.Get(), factory2_.Get(), theme_->muted};
                    layout->Draw(&canvas, &painter, side, 0);
                }
            }
            RestoreDC(dc, state);
            BitBlt(screen, r.left, r.top, r.right - r.left, r.bottom - r.top, dc, r.left, r.top, SRCCOPY);
        }
    }
    EndPaint(window_, &ps);
}

// --- The mouse, selecting and finding

Preview::Spot Preview::spotAt(POINT p) {
    Spot s;
    if (!count()) return s;
    int y = -offset_, i = anchor_;
    for (; i < count() - 1 && p.y >= y + heights_[size_t(i)]; ++i) y += heights_[size_t(i)];
    while (i > 0 && doc_.blocks[size_t(i)].pieces.empty()) y -= heights_[size_t(--i)];
    const Block& b = doc_.blocks[size_t(i)];
    if (b.pieces.empty()) return s;
    ensure(i);
    const Laid& laid = *laid_[size_t(i)];
    if (laid.cells.empty()) return s;
    const float x = float(p.x - left()), dy = float(p.y - y - gap(i));
    size_t c = 0;
    while (c + 1 < laid.cells.size() && x >= laid.cells[c].x + laid.cells[c].width + kCellX * em()) ++c;
    const Cell& cell = laid.cells[c];
    if (!cell.layout) return s;
    BOOL trailing = FALSE, inside = FALSE;
    DWRITE_HIT_TEST_METRICS m{};
    cell.layout->HitTestPoint(x - cell.x, dy - cell.y, &trailing, &inside, &m);
    s.block = i;
    s.piece = int(c);
    s.inside = inside && m.length > 0;
    s.at = b.pieces[c].at + std::min(m.textPosition + (trailing ? m.length : 0), UINT32(b.pieces[c].text.size()));
    return s;
}

RECT Preview::boxOf(int i, int y) const {
    const Block& b = doc_.blocks[size_t(i)];
    const Laid& laid = *laid_[size_t(i)];
    const float down = float(y + gap(i)) + (b.kind == Kind::Code && !laid.cells.empty() ? laid.cells[0].y : 0);
    const int x = px(float(left()) + (b.sign - kBox - 0.5f) * em()), top = px(down + (1.5f - kBox) / 2 * em()), size = px(kBox * em());
    return {x, top, x + size, top + size};
}

int Preview::taskAt(POINT p) const {
    int y = -offset_;
    for (int i = anchor_; i < count() && y <= p.y && laid_[size_t(i)]; y += heights_[size_t(i++)]) {
        const Block& b = doc_.blocks[size_t(i)];
        if (b.marker != Marker::Open && b.marker != Marker::Done) continue;
        RECT box = boxOf(i, y);
        InflateRect(&box, px(em() * 0.2f), px(em() * 0.2f));
        if (PtInRect(&box, p)) return i;
    }
    return -1;
}

int Preview::linkAt(POINT p) {
    const Spot s = spotAt(p);
    if (!s.inside) return -1;
    const Cell& cell = laid_[size_t(s.block)]->cells[size_t(s.piece)];
    int y = -offset_ + gap(s.block);
    for (int i = anchor_; i < s.block; ++i) y += heights_[size_t(i)];
    BOOL trailing, inside;
    DWRITE_HIT_TEST_METRICS m{};
    cell.layout->HitTestPoint(float(p.x - left()) - cell.x, float(p.y - y) - cell.y, &trailing, &inside, &m);
    for (const Span& span : doc_.blocks[size_t(s.block)].pieces[size_t(s.piece)].spans)
        if (span.link >= 0 && m.textPosition >= span.start && m.textPosition < span.start + span.size) return span.link;
    return -1;
}

void Preview::select(uint32_t a, uint32_t b) {
    if (a == selectFrom_ && b == selectTo_) return;
    const bool shown = selectFrom_ != selectTo_ || a != b;
    selectFrom_ = a;
    selectTo_ = b;
    if (shown) InvalidateRect(window_, nullptr, FALSE);
}

void Preview::mouseMove(POINT p) {
    if (!selecting_) return;
    const Spot s = spotAt(p);
    if (s.block < 0) return;
    if (s.at != selectFrom_) dragged_ = true;
    if (dragged_) select(selectFrom_, s.at);
    if (p.y < 0 || p.y > size_.cy) SetTimer(window_, kDrag, 30, nullptr);
    else KillTimer(window_, kDrag);
}

void Preview::copy() {
    const uint32_t from = std::min(selectFrom_, selectTo_), to = std::max(selectFrom_, selectTo_);
    std::wstring out;
    for (size_t i = 0; i < doc_.blocks.size(); ++i) {
        const Block& b = doc_.blocks[i];
        const bool goesOn = i + 1 < doc_.blocks.size() && doc_.blocks[i + 1].goesOn;
        for (size_t p = 0; p < b.pieces.size(); ++p) {
            const Piece& piece = b.pieces[p];
            const uint32_t end = piece.at + uint32_t(piece.text.size());
            if (end < from || piece.at >= to) continue;
            const uint32_t a = std::max(from, piece.at), e = std::min(to, end);
            for (const wchar_t c : piece.text.substr(a - piece.at, e - a)) {
                if (c == L'\n') out += L"\r\n";
                else if (c != 0xFFFC) out += c;
            }
            if (to > end && !goesOn) out += p + 1 < b.pieces.size() ? L"\t" : L"\r\n";
        }
    }
    if (out.empty()) return;
    bool copied = false;
    const size_t bytes = (out.size() + 1) * sizeof(wchar_t);
    if (const HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
        void* const memory = GlobalLock(g);
        if (memory) std::memcpy(memory, out.c_str(), bytes);
        GlobalUnlock(g);
        if (memory && OpenClipboard(window_)) {
            EmptyClipboard();
            copied = SetClipboardData(CF_UNICODETEXT, g) != nullptr;
            CloseClipboard();
        }
        if (!copied) GlobalFree(g);
    }
    if (!copied && onBusy) onBusy();
}

size_t Preview::find(const std::wstring& wanted) {
    found_.clear();
    shown_ = -1;
    if (!wanted.empty())
        for (int i = 0; i < count(); ++i)
            for (size_t p = 0; p < doc_.blocks[size_t(i)].pieces.size(); ++p)
                for (const Match& m : findAll(std::wstring_view(doc_.blocks[size_t(i)].pieces[p].text), wanted)) found_.push_back({i, int(p), m});
    InvalidateRect(window_, nullptr, FALSE);
    return found_.size();
}

int Preview::nextMatch(int current, int step) {
    const int n = int(found_.size());
    if (!n) return -1;
    if (current >= 0) return (current + step + n) % n;
    for (int i = 0; i < n; ++i)
        if (found_[size_t(i)].block >= anchor_) return i;
    return 0;
}

void Preview::showMatch(int match) {
    if (match < 0 || match >= int(found_.size())) return;
    shown_ = match;
    const Found& f = found_[size_t(match)];
    ensure(f.block);
    const Cell& cell = laid_[size_t(f.block)]->cells[size_t(f.piece)];
    FLOAT x = 0, y = 0;
    DWRITE_HIT_TEST_METRICS m{};
    if (cell.layout) cell.layout->HitTestTextPosition(UINT32(f.match.start), FALSE, &x, &y, &m);
    const int within = gap(f.block) + int(cell.y + y);
    // Stays where it is when the match is in view already.
    int top = -offset_;
    bool visible = f.block >= anchor_;
    for (int i = anchor_; visible && i < f.block; ++i) {
        top += heights_[size_t(i)];
        visible = top < size_.cy;
    }
    visible = visible && top + within >= 0 && top + within + m.height <= size_.cy;
    if (!visible) {
        anchor_ = f.block;
        offset_ = 0;
        moveBy(within - size_.cy / 3);
        changed();
        if (onScroll) onScroll();
    }
    InvalidateRect(window_, nullptr, FALSE);
}
