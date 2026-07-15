#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace branchline {

// Configuration shared by the command-line parser and the tree renderer.
// A lexical "." keeps construction free of filesystem access while retaining
// the normal command-line meaning of "the current working directory".
struct Options {
    std::filesystem::path root{"."};
    std::optional<std::size_t> max_depth;
    bool show_hidden = false;
    bool directories_only = false;
    bool files_only = false;
    bool show_size = false;
    bool absolute_root = false;
    bool follow_symlinks = false;
    bool sort_entries = true;
    std::vector<std::string> ignore_patterns;
    std::optional<std::filesystem::path> output_file;
};

} // namespace branchline
