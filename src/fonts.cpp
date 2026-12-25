#include "fonts.h"

#include <algorithm>
#include <bit>
#include <cwchar>

using Microsoft::WRL::ComPtr;

namespace fonts {
namespace {

constexpr const wchar_t* kFamily = L"JetBrains Mono NL";  // the one that joins no signs
constexpr const wchar_t* kStyles[] = {L"Regular", L"Bold", L"Italic", L"BoldItalic"};
constexpr int kAll = int(std::size(kStyles));
int loaded = 0;  // of the styles, from the folder, for GDI
bool leftOut = false;

std::wstring fileOf(int style) {
    static const std::wstring start = [] {
        std::wstring path(32768, 0);
        path.resize(GetModuleFileNameW(nullptr, path.data(), DWORD(path.size())));
        return path.substr(0, path.find_last_of(L'\\') + 1) + L"fonts\\JetBrainsMonoNL-";
    }();
    return start + kStyles[style] + L".ttf";
}

int styleAt(bool bold, bool slanted) { return 1 << (bold + 2 * slanted); }  // as a bit, in the order of kStyles

bool windowsHasIt() {
    if (leftOut) return false;
    LOGFONTW l{};
    l.lfCharSet = DEFAULT_CHARSET;
    wcscpy_s(l.lfFaceName, kFamily);
    int found = 0;
    const HDC dc = GetDC(nullptr);
    EnumFontFamiliesExW(dc, &l, [](const LOGFONTW* f, const TEXTMETRICW*, DWORD, LPARAM p) {
        *reinterpret_cast<int*>(p) |= styleAt(f->lfWeight >= FW_SEMIBOLD, f->lfItalic);
        return 1;
    }, LPARAM(&found), 0);
    ReleaseDC(nullptr, dc);
    return std::popcount(unsigned(found)) == kAll;
}

// With fewer styles than the program has of its own, Windows would show slanted letters for upright ones.
bool hasStyles(IDWriteFontFamily* family, int styles) {
    unsigned found = 0;
    for (UINT32 i = 0; i < family->GetFontCount(); ++i) {
        ComPtr<IDWriteFont> font;
        if (SUCCEEDED(family->GetFont(i, &font)) && font->GetSimulations() == DWRITE_FONT_SIMULATIONS_NONE)
            found |= styleAt(font->GetWeight() >= DWRITE_FONT_WEIGHT_SEMI_BOLD, font->GetStyle() != DWRITE_FONT_STYLE_NORMAL);
    }
    return std::popcount(found) >= styles;
}

bool fill(Face& face, int styles = 1) {
    ComPtr<IDWriteFontCollection> all = face.collection;
    if (!all) factory()->GetSystemFontCollection(&all, FALSE);
    UINT32 index = 0;
    BOOL exists = FALSE;
    ComPtr<IDWriteFontFamily> family;
    ComPtr<IDWriteFont> font;
    ComPtr<IDWriteFontFace> letters;
    if (!all || FAILED(all->FindFamilyName(face.family.c_str(), &index, &exists)) || !exists || FAILED(all->GetFontFamily(index, &family)) || !hasStyles(family.Get(), styles) ||
        FAILED(family->GetFirstMatchingFont(DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, DWRITE_FONT_STYLE_NORMAL, &font)) ||
        FAILED(font->CreateFontFace(&letters))) return false;
    DWRITE_FONT_METRICS m;
    letters->GetMetrics(&m);
    const float em = float(std::max<UINT16>(1, m.designUnitsPerEm));
    face.up = float(m.ascent) / em;
    face.natural = float(m.ascent + m.descent) / em;
    if (m.xHeight) face.fit = std::clamp(0.5f * em / float(m.xHeight), 0.8f, 1.1f);
    const UINT32 blank = L' ';
    UINT16 glyph = 0;
    DWRITE_GLYPH_METRICS g{};
    if (SUCCEEDED(letters->GetGlyphIndicesW(&blank, 1, &glyph)) && SUCCEEDED(letters->GetDesignGlyphMetrics(&glyph, 1, &g))) face.space = float(g.advanceWidth) / em;
    return true;
}

}  // namespace

IDWriteFactory* factory() {
    static IDWriteFactory* const f = [] {
        IDWriteFactory* made = nullptr;
        DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&made));
        return made;
    }();
    return f;
}

void leaveWindowsOut() { leftOut = true; }

Face forDrawing() {
    Face face;
    face.family = kFamily;
    if (!leftOut && fill(face, kAll)) return face;
    ComPtr<IDWriteFactory5> maker;
    ComPtr<IDWriteFontSetBuilder1> builder;
    ComPtr<IDWriteFontSet> set;
    ComPtr<IDWriteFontCollection1> collection;
    if (SUCCEEDED(factory()->QueryInterface(IID_PPV_ARGS(&maker)))) maker->CreateFontSetBuilder(&builder);
    for (int i = 0; builder && i < kAll; ++i) {
        ComPtr<IDWriteFontFile> file;
        if (SUCCEEDED(maker->CreateFontFileReference(fileOf(i).c_str(), nullptr, &file))) builder->AddFontFile(file.Get());
    }
    if (builder && SUCCEEDED(builder->CreateFontSet(&set)) && SUCCEEDED(maker->CreateFontCollectionFromFontSet(set.Get(), &collection))) {
        face.collection = collection;
        if (fill(face)) return face;
        face.collection.Reset();
    }
    for (const wchar_t* const other : {L"Consolas", L"Segoe UI"}) {
        face.family = other;
        if (fill(face)) break;
    }
    return face;
}

std::wstring forWindow(bool allStyles) {
    static const bool there = windowsHasIt();
    if (there) return kFamily;
    for (; loaded < (allStyles ? kAll : 1); ++loaded)
        if (!AddFontResourceExW(fileOf(loaded).c_str(), FR_PRIVATE, nullptr)) break;
    return loaded ? kFamily : L"Consolas";
}

std::jthread prepare(const std::wstring& letters, int height) {
    if (letters.empty()) return {};
    const std::wstring family = forWindow(true);
    if (!loaded) return {};
    return std::jthread([=] {
        const HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
        const HBITMAP picture = CreateCompatibleBitmap(screen, 2 * height * int(letters.size()), 2 * height);
        const HFONT font = CreateFontW(-height, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, DEFAULT_QUALITY, 0, family.c_str());  // as Scintilla does
        const HGDIOBJ before = SelectObject(dc, picture), fontBefore = SelectObject(dc, font);
        TextOutW(dc, 0, 0, letters.c_str(), int(letters.size()));
        GdiFlush();
        SelectObject(dc, before);
        SelectObject(dc, fontBefore);
        DeleteObject(font);
        DeleteObject(picture);
        DeleteDC(dc);
        ReleaseDC(nullptr, screen);
    });
}

}  // namespace fonts
