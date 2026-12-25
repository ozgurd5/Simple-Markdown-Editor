#include "keys.h"

#include <windows.h>

constexpr std::array<Action, 19> kActions{{
    {L"Open", CmdOpen, {'O', WithCtrl}},
    {L"Save", CmdSave, {'S', WithCtrl}},
    {L"Save as...", CmdSaveAs, {'S', WithCtrl | WithShift}},
    {L"Refresh", CmdRefresh, {VK_F5, 0}},
    {L"Show in folder", CmdShowInFolder, {'E', WithCtrl | WithShift}},
    {L"Write", CmdWrite, {'1', WithCtrl}},
    {L"Side by side", CmdSplit, {'2', WithCtrl}},
    {L"Preview", CmdPreview, {'3', WithCtrl}},
    {L"Headings", CmdHeadings, {'G', WithCtrl}},
    {L"Find", CmdFind, {'F', WithCtrl}},
    {L"Bold", CmdBold, {'B', WithCtrl}},
    {L"Italic", CmdItalic, {'I', WithCtrl}},
    {L"Link", CmdLink, {'K', WithCtrl}},
    {L"Back", CmdBack, {VK_LEFT, WithAlt}},
    {L"Forward", CmdForward, {VK_RIGHT, WithAlt}},
    {L"Larger text", CmdZoomIn, {VK_OEM_PLUS, WithCtrl}},
    {L"Smaller text", CmdZoomOut, {VK_OEM_MINUS, WithCtrl}},
    {L"Normal size", CmdZoomReset, {'0', WithCtrl}},
    {L"Features", CmdFeatures, {VK_F1, 0}},
}};

int commandFor(unsigned code, bool ctrl, bool shift, bool alt) {
    if (code == VK_ADD) code = VK_OEM_PLUS;
    else if (code == VK_SUBTRACT) code = VK_OEM_MINUS;
    else if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9) code = code - VK_NUMPAD0 + '0';
    else if (const SHORT plus = VkKeyScanW(L'+'); LOBYTE(plus) == code && (HIBYTE(plus) & 6) == 0 && ((HIBYTE(plus) & 1) != 0) == shift) {
        code = VK_OEM_PLUS;  // on a Turkish keyboard it is Shift+4
        shift = false;
    }
    const int with = (ctrl ? WithCtrl : 0) | (shift ? WithShift : 0) | (alt ? WithAlt : 0);
    for (const Action& a : kActions)
        if (a.key.code == code && a.key.with == with) return a.command;
    return 0;
}

bool repeats(int c) {
    return c == CmdZoomIn || c == CmdZoomOut || c == CmdFindNext || c == CmdFindBefore || c == CmdBack || c == CmdForward;
}

std::wstring shownKey(int command) {
    for (const auto& [label, c, key] : kActions) {
        if (c != command) continue;
        std::wstring s = std::wstring(key.with & WithCtrl ? L"Ctrl+" : L"") + (key.with & WithShift ? L"Shift+" : L"") + (key.with & WithAlt ? L"Alt+" : L"");
        switch (key.code) {
            case VK_LEFT: return s + L'\x2190';
            case VK_RIGHT: return s + L'\x2192';
            case VK_OEM_PLUS: return s + L'+';
            case VK_OEM_MINUS: return s + L'-';
            default: return key.code >= VK_F1 && key.code <= VK_F24 ? s + L'F' + std::to_wstring(key.code - VK_F1 + 1) : s + wchar_t(key.code);  // letters and digits are their own code
        }
    }
    return {};
}
