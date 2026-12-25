#pragma once
#include "commands.h"

// What the program can do. A row begins with the keys of its commands, then what else does the same. A title has no text.
struct Feature { const wchar_t* name; int commands[3]; const wchar_t* text; };
inline constexpr Feature kFeatures[] = {
    {L"Reading", {}, nullptr},
    {nullptr, {CmdWrite, CmdSplit, CmdPreview},
     L"The text, both side by side, or the preview. Side by side they scroll together; drag the line between them."},
    {nullptr, {CmdHeadings}, L"Shows the headings beside the text. Click one to go there."},
    {L"Click on a link", {}, L"Opens web addresses in the browser and Markdown files here. Any other file is only shown in its folder."},
    {nullptr, {CmdBack, CmdForward}, L"Goes back and forward through the files that links led to."},
    {L"Click on a box", {}, L"Ticks a task, in the preview alone too. Save keeps it."},
    {L"Code", {}, L"Has colors when its fence names the language, as in ```cpp. About thirty are known."},
    {L"Ctrl+Wheel", {CmdZoomIn, CmdZoomOut, CmdZoomReset}, L"Makes the text larger, smaller, or as large as usual."},
    {L"Writing", {}, nullptr},
    {nullptr, {CmdBold, CmdItalic}, L"Bold or italic, for what is selected or the word at the caret. Once more takes it away."},
    {nullptr, {CmdLink}, L"Makes a link of it."},
    {L"Enter", {}, L"Goes on with a list: the next item gets its sign, number or box. In an empty item it ends the list; with Shift it is a plain new line."},
    {L"Ctrl+Z / Ctrl+Y", {}, L"Takes back what you did, or does it again. That goes for Refresh and for ticked tasks too."},
    {L"Finding", {}, nullptr},
    {nullptr, {CmdFind}, L"Finds words in the text or in the preview. Enter goes to the next place, Shift+Enter to the previous one, Esc closes it."},
    {L"Files", {}, nullptr},
    {nullptr, {CmdOpen}, L"Opens a file. You can also drop one on the window, or click the preview while the window is empty. The menu behind the three dots keeps the last ten."},
    {nullptr, {CmdSave, CmdSaveAs},
     L"Saves, or saves under another name. Save can only be pressed while there is something to save. It asks before unsaved text would be lost, or text whose file is gone, and before writing over what another program wrote meanwhile."},
    {nullptr, {CmdRefresh},
     L"Reads the file from disk again. It can only be pressed once the file has changed there, which shows within a second. Undo brings your own text back."},
    {nullptr, {CmdShowInFolder}, L"Shows the file in its folder."},
    {nullptr, {CmdFeatures}, L"Opens and closes this list. Esc closes it too."},
};
