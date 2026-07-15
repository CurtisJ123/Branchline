#pragma once

#include "branchline/options.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <string>
#include <system_error>

namespace branchline {

// Fatal outcomes reported by the renderer. Errors below the requested root are
// recoverable: the renderer writes a marker, increments recoverable_errors, and
// continues with the remaining entries.
enum class TreeStatus {
    success,
    invalid_options,
    invalid_path,
    not_directory,
    filesystem_error,
    output_error,
};

struct TreeResult {
    TreeStatus status = TreeStatus::success;
    std::error_code error;
    std::filesystem::path error_path;
    std::size_t entries_written = 0;
    std::size_t recoverable_errors = 0;

    [[nodiscard]] bool ok() const noexcept {
        return status == TreeStatus::success;
    }

    explicit operator bool() const noexcept {
        return ok();
    }
};

// Writes a complete tree, including its root label, to output. The function
// does not throw: fatal root/output failures are represented by TreeResult,
// while nested filesystem failures are rendered in place and traversal goes on.
[[nodiscard]] TreeResult render_tree(const Options& options,
                                     std::ostream& output) noexcept;

// Formats a byte count using binary multiples and the labels B through TB.
// Non-byte units are shown with one digit after the decimal point.
[[nodiscard]] std::string format_file_size(std::uintmax_t bytes);

} // namespace branchline
