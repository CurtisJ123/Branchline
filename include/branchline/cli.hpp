#pragma once

#include "branchline/options.hpp"

#include <iosfwd>
#include <string>
#include <string_view>
#include <vector>

namespace branchline {

enum class ExitCode : int {
    success = 0,
    runtime_error = 1,
    invalid_arguments = 2,
    invalid_input_path = 3,
    output_error = 4,
};

enum class CliAction {
    run,
    show_help,
    show_version,
};

struct CliParseResult {
    Options options;
    CliAction action = CliAction::run;
    std::string error;

    [[nodiscard]] bool ok() const noexcept { return error.empty(); }

    [[nodiscard]] ExitCode exit_code() const noexcept {
        return ok() ? ExitCode::success : ExitCode::invalid_arguments;
    }
};

// Parses command-line arguments excluding the executable name. This overload is
// convenient for tests and for callers that already hold arguments as strings.
[[nodiscard]] CliParseResult
parse_arguments(const std::vector<std::string>& arguments);

// Parses a conventional argc/argv array. argv[0], when present, is ignored.
[[nodiscard]] CliParseResult
parse_command_line(int argc, const char* const argv[]);

#ifdef _WIN32
// Parses Windows' native UTF-16 argv without narrowing filesystem paths.
// argv[0], when present, is ignored.
[[nodiscard]] CliParseResult
parse_command_line(int argc, const wchar_t* const argv[]);
#endif

void print_help(std::ostream& output,
                std::string_view program_name = "branchline");
void print_version(std::ostream& output);

} // namespace branchline
