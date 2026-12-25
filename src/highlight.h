#pragma once
#include <string_view>

// The looks of Markdown's source in the editor.
enum Style : char { StyleText, StyleHeading, StyleMark, StyleCode, StyleBold, StyleItalic, StyleLink, StyleCount };

// Sets one style for each byte of a line, given without its line end. State is 0 outside of a code block and otherwise says
// which fence closes it; the state after the line is returned.
int highlightLine(std::string_view line, int state, char* styles);
