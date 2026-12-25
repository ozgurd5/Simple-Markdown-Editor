#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

// What the keys for writing Markdown do to a text, as one change: this part of it becomes that, and then this is selected.
struct TextEdit {
    size_t from, to;
    std::string put;
    size_t selectFrom, selectTo;   // in the changed text
};

// Bold (two stars) or italic (one) on or off, for what is selected or the word at the caret.
TextEdit toggleStars(std::string_view text, size_t from, size_t to, size_t stars);
TextEdit makeLink(std::string_view text, size_t from, size_t to);
// Enter in a list or a quote: the next item gets its sign, and an empty one ends the list. Nothing anywhere else.
std::optional<TextEdit> continueList(std::string_view text, size_t caret, std::string_view lineEnd);
