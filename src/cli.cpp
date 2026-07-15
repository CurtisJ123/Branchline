#include "branchline/cli.hpp"

#include "branchline/version.hpp"

#include <filesystem>
#include <limits>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace branchline {
namespace {

[[nodiscard]] bool starts_with(std::string_view value,
                               std::string_view prefix) noexcept {
    return value.size() >= prefix.size() &&
           value.compare(0, prefix.size(), prefix) == 0;
}

[[nodiscard]] bool has_attached_value(std::string_view argument,
                                      std::string_view option) noexcept {
    return argument.size() > option.size() &&
           starts_with(argument, option) && argument[option.size()] == '=';
}

[[nodiscard]] bool is_flag_name(std::string_view name) noexcept {
    return name == "--help" || name == "--version" || name == "--all" ||
           name == "--dirs-only" || name == "--files-only" ||
           name == "--show-size" || name == "--absolute" ||
           name == "--follow-symlinks" || name == "--no-sort";
}

enum class DepthParseStatus {
    valid,
    invalid,
    out_of_range,
};

[[nodiscard]] DepthParseStatus parse_depth(std::string_view text,
                                           std::size_t& depth) noexcept {
    if (text.empty()) {
        return DepthParseStatus::invalid;
    }

    std::size_t parsed = 0;
    constexpr auto maximum = std::numeric_limits<std::size_t>::max();
    for (const char character : text) {
        if (character < '0' || character > '9') {
            return DepthParseStatus::invalid;
        }

        const auto digit = static_cast<std::size_t>(character - '0');
        if (parsed > (maximum - digit) / 10) {
            return DepthParseStatus::out_of_range;
        }
        parsed = parsed * 10 + digit;
    }

    depth = parsed;
    return DepthParseStatus::valid;
}

[[nodiscard]] CliParseResult parse_error(Options options, CliAction action,
                                         std::string message) {
    CliParseResult result;
    result.options = std::move(options);
    result.action = action;
    result.error = std::move(message);
    return result;
}

struct ArgumentToken {
    std::string text;
#ifdef _WIN32
    // Present only for the native Windows argv overload. Keeping the original
    // token lets filesystem::path consume UTF-16 directly instead of passing
    // through the process' active code page.
    std::optional<std::wstring> native_text;
#endif
};

[[nodiscard]] std::filesystem::path
path_from_token(const ArgumentToken& token, std::size_t offset = 0) {
#ifdef _WIN32
    if (token.native_text.has_value()) {
        return std::filesystem::path(token.native_text->substr(offset));
    }
#endif
    return std::filesystem::path(token.text.substr(offset));
}

[[nodiscard]] CliParseResult
parse_tokens(const std::vector<ArgumentToken>& arguments) {
    Options options;
    CliAction action = CliAction::run;
    bool directory_seen = false;
    bool options_ended = false;
    std::string directory_text;

    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const ArgumentToken& token = arguments[index];
        const std::string& argument = token.text;

        if (!options_ended && argument == "--") {
            options_ended = true;
            continue;
        }

        if (!options_ended && (argument == "-h" || argument == "--help")) {
            if (action == CliAction::run) {
                action = CliAction::show_help;
            }
            continue;
        }

        if (!options_ended &&
            (argument == "-v" || argument == "--version")) {
            if (action == CliAction::run) {
                action = CliAction::show_version;
            }
            continue;
        }

        if (!options_ended &&
            (argument == "-d" || argument == "--depth" ||
             has_attached_value(argument, "--depth"))) {
            std::string_view value;
            if (has_attached_value(argument, "--depth")) {
                value = std::string_view(argument).substr(
                    std::string_view("--depth=").size());
            } else {
                if (index + 1 >= arguments.size()) {
                    return parse_error(std::move(options), action,
                                       "missing value for option '--depth'");
                }
                value = arguments[++index].text;
            }

            std::size_t depth = 0;
            const auto status = parse_depth(value, depth);
            if (status == DepthParseStatus::invalid) {
                return parse_error(
                    std::move(options), action,
                    "invalid value for '--depth': '" + std::string(value) +
                        "' (expected a non-negative decimal integer)");
            }
            if (status == DepthParseStatus::out_of_range) {
                return parse_error(std::move(options), action,
                                   "value for '--depth' is too large: '" +
                                       std::string(value) + "'");
            }
            options.max_depth = depth;
            continue;
        }

        if (!options_ended &&
            (argument == "--ignore" ||
             has_attached_value(argument, "--ignore"))) {
            std::string value;
            if (has_attached_value(argument, "--ignore")) {
                value = argument.substr(std::string("--ignore=").size());
            } else {
                if (index + 1 >= arguments.size()) {
                    return parse_error(std::move(options), action,
                                       "missing value for option '--ignore'");
                }
                value = arguments[++index].text;
            }
            if (value.empty()) {
                return parse_error(std::move(options), action,
                                   "missing value for option '--ignore'");
            }
            options.ignore_patterns.push_back(std::move(value));
            continue;
        }

        if (!options_ended &&
            (argument == "--output" ||
             has_attached_value(argument, "--output"))) {
            constexpr std::string_view attached_prefix = "--output=";
            const ArgumentToken* value_token = &token;
            std::size_t value_offset = attached_prefix.size();

            if (!has_attached_value(argument, "--output")) {
                if (index + 1 >= arguments.size()) {
                    return parse_error(std::move(options), action,
                                       "missing value for option '--output'");
                }
                value_token = &arguments[++index];
                value_offset = 0;
            }

            if (value_token->text.size() == value_offset) {
                return parse_error(std::move(options), action,
                                   "missing value for option '--output'");
            }
            options.output_file = path_from_token(*value_token, value_offset);
            continue;
        }

        if (!options_ended && argument == "-a") {
            options.show_hidden = true;
            continue;
        }
        if (!options_ended && argument == "--all") {
            options.show_hidden = true;
            continue;
        }
        if (!options_ended && argument == "--dirs-only") {
            options.directories_only = true;
            continue;
        }
        if (!options_ended && argument == "--files-only") {
            options.files_only = true;
            continue;
        }
        if (!options_ended && argument == "--show-size") {
            options.show_size = true;
            continue;
        }
        if (!options_ended && argument == "--absolute") {
            options.absolute_root = true;
            continue;
        }
        if (!options_ended && argument == "--follow-symlinks") {
            options.follow_symlinks = true;
            continue;
        }
        if (!options_ended && argument == "--no-sort") {
            options.sort_entries = false;
            continue;
        }

        if (!options_ended && argument.size() > 1 && argument.front() == '-') {
            if (starts_with(argument, "--")) {
                const auto separator = argument.find('=');
                if (separator != std::string::npos) {
                    const std::string_view name(argument.data(), separator);
                    if (is_flag_name(name)) {
                        return parse_error(
                            std::move(options), action,
                            "option '" + std::string(name) +
                                "' does not take a value");
                    }
                }
            }
            return parse_error(std::move(options), action,
                               "unknown option: '" + argument + "'");
        }

        if (directory_seen) {
            const std::string message =
                "multiple directories provided: '" + directory_text +
                "' and '" + argument + "'";
            return parse_error(std::move(options), action, message);
        }
        options.root = path_from_token(token);
        directory_text = argument;
        directory_seen = true;
    }

    if (options.directories_only && options.files_only) {
        return parse_error(
            std::move(options), action,
            "options '--dirs-only' and '--files-only' cannot be used together");
    }

    CliParseResult result;
    result.options = std::move(options);
    result.action = action;
    return result;
}

#ifdef _WIN32
struct Utf8ConversionResult {
    std::string text;
    DWORD error = ERROR_SUCCESS;
    bool too_long = false;

    [[nodiscard]] bool ok() const noexcept {
        return error == ERROR_SUCCESS && !too_long;
    }
};

[[nodiscard]] Utf8ConversionResult wide_to_utf8(std::wstring_view input) {
    Utf8ConversionResult result;
    if (input.empty()) {
        return result;
    }
    if (input.size() > static_cast<std::size_t>(
                           std::numeric_limits<int>::max())) {
        result.too_long = true;
        return result;
    }

    const auto input_size = static_cast<int>(input.size());
    ::SetLastError(ERROR_SUCCESS);
    const int required = ::WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, input.data(), input_size, nullptr, 0,
        nullptr, nullptr);
    if (required == 0) {
        result.error = ::GetLastError();
        if (result.error == ERROR_SUCCESS) {
            result.error = ERROR_NO_UNICODE_TRANSLATION;
        }
        return result;
    }

    result.text.resize(static_cast<std::size_t>(required));
    ::SetLastError(ERROR_SUCCESS);
    const int written = ::WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, input.data(), input_size,
        result.text.data(), required, nullptr, nullptr);
    if (written != required) {
        result.text.clear();
        result.error = ::GetLastError();
        if (result.error == ERROR_SUCCESS) {
            result.error = ERROR_NO_UNICODE_TRANSLATION;
        }
    }
    return result;
}

[[nodiscard]] std::string conversion_error(int index,
                                           const Utf8ConversionResult& result) {
    if (result.too_long) {
        return "argument " + std::to_string(index) +
               " is too long to convert from UTF-16 to UTF-8";
    }
    if (result.error == ERROR_NO_UNICODE_TRANSLATION) {
        return "argument " + std::to_string(index) +
               " contains invalid UTF-16 text";
    }
    return "could not convert argument " + std::to_string(index) +
           " from UTF-16 to UTF-8 (Windows error " +
           std::to_string(result.error) + ")";
}
#endif

} // namespace

CliParseResult parse_arguments(const std::vector<std::string>& arguments) {
    std::vector<ArgumentToken> tokens;
    tokens.reserve(arguments.size());
    for (const auto& argument : arguments) {
        tokens.push_back(ArgumentToken{argument
#ifdef _WIN32
                                       , std::nullopt
#endif
        });
    }
    return parse_tokens(tokens);
}

CliParseResult parse_command_line(int argc, const char* const argv[]) {
    if (argc < 0) {
        return parse_error(Options{}, CliAction::run,
                           "invalid negative argument count");
    }
    if (argc > 0 && argv == nullptr) {
        return parse_error(Options{}, CliAction::run,
                           "argument vector is null");
    }

    std::vector<ArgumentToken> arguments;
    if (argc > 1) {
        arguments.reserve(static_cast<std::size_t>(argc - 1));
    }
    for (int index = 1; index < argc; ++index) {
        if (argv[index] == nullptr) {
            return parse_error(
                Options{}, CliAction::run,
                "argument " + std::to_string(index) + " is null");
        }
        arguments.push_back(ArgumentToken{argv[index]
#ifdef _WIN32
                                          , std::nullopt
#endif
        });
    }
    return parse_tokens(arguments);
}

#ifdef _WIN32
CliParseResult parse_command_line(int argc, const wchar_t* const argv[]) {
    if (argc < 0) {
        return parse_error(Options{}, CliAction::run,
                           "invalid negative argument count");
    }
    if (argc > 0 && argv == nullptr) {
        return parse_error(Options{}, CliAction::run,
                           "argument vector is null");
    }

    std::vector<ArgumentToken> arguments;
    if (argc > 1) {
        arguments.reserve(static_cast<std::size_t>(argc - 1));
    }
    for (int index = 1; index < argc; ++index) {
        if (argv[index] == nullptr) {
            return parse_error(
                Options{}, CliAction::run,
                "argument " + std::to_string(index) + " is null");
        }

        std::wstring native_text(argv[index]);
        auto converted = wide_to_utf8(native_text);
        if (!converted.ok()) {
            return parse_error(Options{}, CliAction::run,
                               conversion_error(index, converted));
        }
        arguments.push_back(
            ArgumentToken{std::move(converted.text), std::move(native_text)});
    }
    return parse_tokens(arguments);
}
#endif

void print_help(std::ostream& output, std::string_view program_name) {
    if (program_name.empty()) {
        program_name = "branchline";
    }

    output
        << "Usage: " << program_name << " [directory] [options]\n\n"
        << "Print a directory's contents as an ASCII tree. If directory is "
           "omitted, the current directory is used.\n\n"
        << "Options:\n"
        << "  -h, --help                Show this help information.\n"
        << "  -v, --version             Show the application version.\n"
        << "  -d, --depth <number>      Limit recursion depth.\n"
        << "  -a, --all                 Include hidden entries.\n"
        << "      --dirs-only           Display directories only.\n"
        << "      --files-only          Display files only.\n"
        << "      --show-size           Display human-readable file sizes.\n"
        << "      --absolute            Display the absolute root path.\n"
        << "      --follow-symlinks     Follow directory symbolic links.\n"
        << "      --ignore <pattern>    Ignore matching entry names; may be "
           "repeated.\n"
        << "      --output <file>       Write the tree to a file.\n"
        << "      --no-sort             Preserve filesystem iteration order.\n"
        << "\nPatterns support '*' (zero or more characters) and '?' (one "
           "character).\n";
}

void print_version(std::ostream& output) {
    output << "Branchline " << version << '\n';
}

} // namespace branchline
