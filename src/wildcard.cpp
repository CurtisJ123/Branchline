#include "branchline/wildcard.hpp"

#include <cstddef>
#include <string_view>

namespace branchline {

bool wildcard_match(std::string_view pattern, std::string_view text) noexcept {
    constexpr auto no_position = std::string_view::npos;

    std::size_t pattern_index = 0;
    std::size_t text_index = 0;
    std::size_t last_star = no_position;
    std::size_t star_match_begin = 0;

    while (text_index < text.size()) {
        if (pattern_index < pattern.size() &&
            (pattern[pattern_index] == '?' ||
             pattern[pattern_index] == text[text_index])) {
            ++pattern_index;
            ++text_index;
            continue;
        }

        if (pattern_index < pattern.size() &&
            pattern[pattern_index] == '*') {
            last_star = pattern_index++;
            star_match_begin = text_index;
            continue;
        }

        if (last_star != no_position) {
            pattern_index = last_star + 1;
            text_index = ++star_match_begin;
            continue;
        }

        return false;
    }

    while (pattern_index < pattern.size() && pattern[pattern_index] == '*') {
        ++pattern_index;
    }
    return pattern_index == pattern.size();
}

} // namespace branchline
