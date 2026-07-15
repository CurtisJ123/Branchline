#pragma once

#include <string_view>

namespace branchline {

// Matches an entire string using a compact glob syntax: '*' matches zero or
// more characters and '?' matches exactly one character. Matching is
// case-sensitive and operates on the bytes represented by string_view.
[[nodiscard]] bool wildcard_match(std::string_view pattern,
                                  std::string_view text) noexcept;

} // namespace branchline
