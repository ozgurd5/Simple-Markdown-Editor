#pragma once
#include <windows.h>

struct Theme {
    bool dark;
    COLORREF back, text, muted, link, line, codeBack, monoBack, headBack, selection, match, matchNow;
    COLORREF tones[6];   // of the bars, in the order of Tone
    COLORREF titles[6];  // the same as words, which need more contrast than a bar; the first is not used
    COLORREF bar, barHot, barOn, warn, warnText, off;  // off: a button that cannot be pressed
    COLORREF heading, source, sourceCode, caretLine;  // the editor's own
    COLORREF code[9];                                 // in the order of CodeInk; the first is not used
};

constexpr Theme kLight{false,
    RGB(255,255,255), RGB(31,35,40), RGB(101,109,118), RGB(9,105,218), RGB(209,217,224), RGB(246,248,250), RGB(236,240,244), RGB(246,248,250),
    RGB(173,214,255), RGB(255,236,150), RGB(255,186,73),
    {RGB(209,217,224), RGB(9,105,218), RGB(26,127,55), RGB(130,80,223), RGB(154,103,0), RGB(207,34,46)},
    {0, RGB(9,105,218), RGB(26,127,55), RGB(130,80,223), RGB(154,103,0), RGB(207,34,46)},
    RGB(243,244,246), RGB(226,229,233), RGB(208,214,221), RGB(255,213,128), RGB(80,50,0), RGB(172,178,186),
    RGB(0,90,180), RGB(110,110,120), RGB(150,60,20), RGB(247,248,250),
    {0, RGB(207,34,46), RGB(149,56,0), RGB(20,110,60), RGB(5,80,174), RGB(101,109,118), RGB(130,80,223), RGB(17,99,41), RGB(174,28,40)}};

constexpr Theme kDark{true,
    RGB(30,31,34), RGB(218,221,226), RGB(145,152,161), RGB(88,166,255), RGB(61,68,77), RGB(40,42,46), RGB(52,55,60), RGB(40,42,46),
    RGB(38,79,120), RGB(98,84,20), RGB(130,86,2),
    {RGB(61,68,77), RGB(31,111,235), RGB(35,134,54), RGB(137,87,229), RGB(158,106,3), RGB(218,54,51)},
    {0, RGB(88,166,255), RGB(63,185,80), RGB(171,125,248), RGB(210,153,34), RGB(248,81,73)},
    RGB(43,45,49), RGB(57,60,65), RGB(75,79,86), RGB(120,80,10), RGB(255,225,170), RGB(92,97,105),
    RGB(110,180,255), RGB(136,143,153), RGB(230,160,120), RGB(36,37,41),
    {0, RGB(255,123,114), RGB(255,166,87), RGB(165,214,255), RGB(121,192,255), RGB(145,152,161), RGB(210,168,255), RGB(126,231,135), RGB(255,161,152)}};
