#pragma once

// Everything the program can be told to do: by its buttons, its menus and its keys.
enum Command {
    CmdOpen = 100, CmdSave, CmdSaveAs, CmdRefresh, CmdWrite, CmdSplit, CmdPreview, CmdFind, CmdFindNext, CmdFindBefore, CmdFindClose,
    CmdBack, CmdForward, CmdMenu, CmdZoomIn, CmdZoomOut, CmdZoomReset, CmdCheckDisk, CmdHeadings, CmdBold, CmdItalic, CmdLink,
    CmdFeatures, CmdShowInFolder
};
constexpr int CmdRecent = 300;       // and the files after it
constexpr int CmdRecentClear = 399;
