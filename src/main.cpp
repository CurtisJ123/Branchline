#include "branchline/cli.hpp"
#include "branchline/tree.hpp"

#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <ostream>
#include <string>
#include <system_error>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {

using branchline::ExitCode;

[[nodiscard]] int exit_status(ExitCode code) noexcept {
    return static_cast<int>(code);
}

[[nodiscard]] std::string display_path(const std::filesystem::path& path) {
    try {
        const auto utf8 = path.u8string();
#if defined(__cpp_char8_t)
        return {reinterpret_cast<const char*>(utf8.data()), utf8.size()};
#else
        return utf8;
#endif
    } catch (const std::exception&) {
        return "<unprintable path>";
    }
}

[[nodiscard]] bool is_error(const std::error_code& error,
                            std::errc condition) noexcept {
    return error == std::make_error_condition(condition);
}

[[nodiscard]] branchline::TreeStatus
input_error_status(const std::error_code& error) noexcept {
    if (is_error(error, std::errc::no_such_file_or_directory)) {
        return branchline::TreeStatus::invalid_path;
    }
    if (is_error(error, std::errc::not_a_directory)) {
        return branchline::TreeStatus::not_directory;
    }
    return branchline::TreeStatus::filesystem_error;
}

[[nodiscard]] branchline::TreeResult
validate_input(const branchline::Options& options) {
    namespace fs = std::filesystem;

    branchline::TreeResult result;
    if (options.directories_only && options.files_only) {
        result.status = branchline::TreeStatus::invalid_options;
        result.error = std::make_error_code(std::errc::invalid_argument);
        return result;
    }

    const fs::path root = options.root.empty() ? fs::path{"."} : options.root;
    std::error_code error;
    const fs::file_status root_status = fs::status(root, error);
    if (error || root_status.type() == fs::file_type::not_found) {
        result.error = error ? error :
            std::make_error_code(std::errc::no_such_file_or_directory);
        result.status = input_error_status(result.error);
        result.error_path = root;
        return result;
    }
    if (!fs::is_directory(root_status)) {
        result.status = branchline::TreeStatus::not_directory;
        result.error = std::make_error_code(std::errc::not_a_directory);
        result.error_path = root;
        return result;
    }

    // Constructing an iterator is the portable, side-effect-free way to prove
    // that traversal can actually open the requested root. Do this before an
    // output file is opened so a permissions failure cannot truncate it.
    if (!options.max_depth || *options.max_depth > 0) {
        fs::directory_iterator probe(root, fs::directory_options::none, error);
        (void)probe;
        if (error) {
            result.status = input_error_status(error);
            result.error = error;
            result.error_path = root;
            return result;
        }
    }

    // These transformations are repeated by the renderer. Probe them now so
    // their filesystem failures also happen before --output is touched.
    if (options.absolute_root) {
        (void)fs::absolute(root, error);
        if (error) {
            result.status = branchline::TreeStatus::filesystem_error;
            result.error = error;
            result.error_path = root;
            return result;
        }
    }
    if (options.follow_symlinks) {
        (void)fs::canonical(root, error);
        if (error) {
            result.status = input_error_status(error);
            result.error = error;
            result.error_path = root;
            return result;
        }
    }

    return result;
}

void report_tree_error(
    const branchline::TreeResult& result,
    const std::filesystem::path* output_path = nullptr) {
    std::cerr << "branchline: ";

    switch (result.status) {
    case branchline::TreeStatus::invalid_options:
        std::cerr << "incompatible rendering options";
        break;
    case branchline::TreeStatus::invalid_path:
        std::cerr << "path does not exist";
        break;
    case branchline::TreeStatus::not_directory:
        std::cerr << "path is not a directory";
        break;
    case branchline::TreeStatus::filesystem_error:
        std::cerr << "filesystem error";
        break;
    case branchline::TreeStatus::output_error:
        std::cerr << "could not write tree output";
        break;
    case branchline::TreeStatus::success:
        std::cerr << "unexpected tree-rendering error";
        break;
    }

    const std::filesystem::path& reported_path =
        result.status == branchline::TreeStatus::output_error && output_path
            ? *output_path
            : result.error_path;
    if (!reported_path.empty()) {
        std::cerr << ": " << display_path(reported_path);
    }
    if (result.error) {
        std::cerr << ": " << result.error.message();
    }
    std::cerr << '\n';
}

void report_output_error(const std::filesystem::path& path) {
    std::cerr << "branchline: could not finish writing output file '"
              << display_path(path) << "'\n";
}

[[nodiscard]] bool finish_output_file(
    std::ofstream& output,
    const std::filesystem::path& path) noexcept {
    bool succeeded = true;
    try {
        output.flush();
        succeeded = static_cast<bool>(output);
    } catch (...) {
        succeeded = false;
    }

    try {
        output.close();
        succeeded = static_cast<bool>(output) && !output.is_open() && succeeded;
    } catch (...) {
        succeeded = false;
    }

    if (!succeeded) {
        report_output_error(path);
    }
    return succeeded;
}

[[nodiscard]] bool finish_standard_output() noexcept {
    try {
        std::cout.flush();
    } catch (...) {
        return false;
    }
    return static_cast<bool>(std::cout);
}

[[nodiscard]] ExitCode tree_exit_code(const branchline::TreeResult& result,
                                      bool writing_to_file) noexcept {
    switch (result.status) {
    case branchline::TreeStatus::success:
        return ExitCode::success;
    case branchline::TreeStatus::invalid_options:
        return ExitCode::invalid_arguments;
    case branchline::TreeStatus::invalid_path:
    case branchline::TreeStatus::not_directory:
        return ExitCode::invalid_input_path;
    case branchline::TreeStatus::filesystem_error:
        return ExitCode::runtime_error;
    case branchline::TreeStatus::output_error:
        return writing_to_file ? ExitCode::output_error
                               : ExitCode::runtime_error;
    }
    return ExitCode::runtime_error;
}

template <typename Character>
[[nodiscard]] int run(int argc, const Character* const argv[]) {
    const auto parsed = branchline::parse_command_line(argc, argv);
    if (!parsed.ok()) {
        std::cerr << "branchline: " << parsed.error
                  << "\nTry 'branchline --help' for more information.\n";
        return exit_status(ExitCode::invalid_arguments);
    }

    if (parsed.action == branchline::CliAction::show_help) {
        branchline::print_help(std::cout);
        if (finish_standard_output()) {
            return exit_status(ExitCode::success);
        }
        std::cerr << "branchline: could not write help to standard output\n";
        return exit_status(ExitCode::runtime_error);
    }
    if (parsed.action == branchline::CliAction::show_version) {
        branchline::print_version(std::cout);
        if (finish_standard_output()) {
            return exit_status(ExitCode::success);
        }
        std::cerr << "branchline: could not write version to standard output\n";
        return exit_status(ExitCode::runtime_error);
    }

    const auto validation = validate_input(parsed.options);
    if (!validation.ok()) {
        report_tree_error(validation);
        return exit_status(tree_exit_code(validation, false));
    }

    std::ofstream output_file;
    std::ostream* output = &std::cout;
    const bool writing_to_file = parsed.options.output_file.has_value();

    if (writing_to_file) {
        try {
            output_file.open(*parsed.options.output_file,
                             std::ios::out | std::ios::trunc);
        } catch (const std::exception& error) {
            std::cerr << "branchline: cannot open output file '"
                      << display_path(*parsed.options.output_file)
                      << "': " << error.what() << '\n';
            return exit_status(ExitCode::output_error);
        }

        if (!output_file.is_open()) {
            std::cerr << "branchline: cannot open output file '"
                      << display_path(*parsed.options.output_file) << "'\n";
            return exit_status(ExitCode::output_error);
        }
        output = &output_file;
    }

    const auto result = branchline::render_tree(parsed.options, *output);
    if (!result.ok()) {
        report_tree_error(result,
                          writing_to_file
                              ? &*parsed.options.output_file
                              : nullptr);
        return exit_status(tree_exit_code(result, writing_to_file));
    }

    if (writing_to_file) {
        if (!finish_output_file(output_file, *parsed.options.output_file)) {
            return exit_status(ExitCode::output_error);
        }
    } else if (!finish_standard_output()) {
        std::cerr << "branchline: could not write tree to standard output\n";
        return exit_status(ExitCode::runtime_error);
    }

    return exit_status(ExitCode::success);
}

#ifdef _WIN32

class ConsoleOutputCodePage {
public:
    ConsoleOutputCodePage() noexcept {
        DWORD mode = 0;
        const HANDLE standard_output = GetStdHandle(STD_OUTPUT_HANDLE);
        const HANDLE standard_error = GetStdHandle(STD_ERROR_HANDLE);
        const bool has_console_output =
            (standard_output != nullptr &&
             standard_output != INVALID_HANDLE_VALUE &&
             GetConsoleMode(standard_output, &mode) != 0) ||
            (standard_error != nullptr && standard_error != INVALID_HANDLE_VALUE &&
             GetConsoleMode(standard_error, &mode) != 0);
        if (!has_console_output) {
            return;
        }

        const UINT current = GetConsoleOutputCP();
        if (current != 0 && current != CP_UTF8 &&
            SetConsoleOutputCP(CP_UTF8) != 0) {
            previous_ = current;
        }
    }

    ~ConsoleOutputCodePage() {
        if (previous_ != 0) {
            (void)SetConsoleOutputCP(previous_);
        }
    }

    ConsoleOutputCodePage(const ConsoleOutputCodePage&) = delete;
    ConsoleOutputCodePage& operator=(const ConsoleOutputCodePage&) = delete;

private:
    UINT previous_ = 0;
};

#endif

} // namespace

#ifdef _WIN32
int wmain(int argc, wchar_t* argv[]) {
    ConsoleOutputCodePage utf8_console;
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "branchline: unexpected error: " << error.what() << '\n';
    } catch (...) {
        std::cerr << "branchline: unexpected non-standard error\n";
    }
    return exit_status(ExitCode::runtime_error);
}
#else
int main(int argc, char* argv[]) {
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << "branchline: unexpected error: " << error.what() << '\n';
    } catch (...) {
        std::cerr << "branchline: unexpected non-standard error\n";
    }
    return exit_status(ExitCode::runtime_error);
}
#endif
