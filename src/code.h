#pragma once
#include <cstdint>
#include <string_view>
#include <vector>

// The colors of the code in the preview.

enum class CodeInk : uint8_t { None, Keyword, Type, String, Number, Comment, Name, Added, Removed, Count };

struct InkRun {
    uint32_t start, size;
    CodeInk ink;
};

// The colored parts of a code block in the language its fence names, in order. Empty for a language it does not know.
// It knows words, strings, numbers and comments, not the grammar: enough to read by, and quick.
std::vector<InkRun> colorCode(std::wstring_view code, std::wstring_view language);
