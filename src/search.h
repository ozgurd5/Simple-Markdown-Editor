#pragma once
#include <string>
#include <string_view>
#include <vector>

struct Match { size_t start, size; };

// Every place where the text holds the wanted words, whatever the case. The four i's of Turkish count as one letter, so that
// "istanbul" finds "\u0130stanbul" and "ISTANBUL". Positions are in the units of the text that is searched.
std::vector<Match> findAll(std::string_view utf8, std::wstring_view wanted);
std::vector<Match> findAll(std::wstring_view text, std::wstring_view wanted);
