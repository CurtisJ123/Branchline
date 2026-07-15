#include "branchline/cli.hpp"

#include <filesystem>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

class TestFailure : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

void expect(bool condition, const std::string& message) {
    if (!condition) {
        throw TestFailure(message);
    }
}

void expect_error_contains(const branchline::CliParseResult& result,
                           const std::string& fragment) {
    expect(!result.ok(), "expected parsing to fail");
    expect(result.exit_code() == branchline::ExitCode::invalid_arguments,
           "parse errors must map to exit code 2");
    expect(result.error.find(fragment) != std::string::npos,
           "error did not contain expected text: " + fragment +
               " (actual: " + result.error + ")");
}

void test_defaults() {
    const auto result = branchline::parse_arguments({});
    expect(result.ok(), "empty arguments should parse");
    expect(result.action == branchline::CliAction::run,
           "default action should run");
    expect(result.options.root == std::filesystem::path("."),
           "default root should be lexical current directory");
    expect(!result.options.max_depth.has_value(),
           "depth should be unlimited by default");
    expect(!result.options.show_hidden, "hidden entries should default off");
    expect(result.options.sort_entries, "sorting should default on");
    expect(result.options.ignore_patterns.empty(),
           "ignore patterns should default empty");
    expect(!result.options.output_file.has_value(),
           "output file should default empty");
}

void test_all_options_and_position_flexibility() {
    const auto result = branchline::parse_arguments(
        {"--all", "--depth=3", "a directory with spaces", "--dirs-only",
         "--show-size", "--absolute", "--follow-symlinks", "--no-sort",
         "--ignore", "build", "--ignore=*.tmp", "--output", "tree.txt"});

    expect(result.ok(), result.error);
    expect(result.options.root ==
               std::filesystem::path("a directory with spaces"),
           "positional directory should be preserved");
    expect(result.options.max_depth == 3, "depth should parse");
    expect(result.options.show_hidden, "--all should parse");
    expect(result.options.directories_only, "--dirs-only should parse");
    expect(!result.options.files_only, "--files-only should remain false");
    expect(result.options.show_size, "--show-size should parse");
    expect(result.options.absolute_root, "--absolute should parse");
    expect(result.options.follow_symlinks, "--follow-symlinks should parse");
    expect(!result.options.sort_entries, "--no-sort should parse");
    expect(result.options.ignore_patterns ==
               std::vector<std::string>({"build", "*.tmp"}),
           "repeated ignore patterns should retain order");
    expect(result.options.output_file == std::filesystem::path("tree.txt"),
           "output path should parse");
}

void test_short_options_and_argv_overload() {
    const char* argv[] = {"branchline", "project", "-d", "0", "-a"};
    const auto result = branchline::parse_command_line(5, argv);
    expect(result.ok(), result.error);
    expect(result.options.root == std::filesystem::path("project"),
           "argv root should parse");
    expect(result.options.max_depth == 0, "zero depth should be valid");
    expect(result.options.show_hidden, "-a should parse");
}

#ifdef _WIN32
void test_wide_argv_preserves_separate_unicode_paths() {
    const wchar_t* argv[] = {
        L"branchline.exe", L"--all",
        L"C:\\\u30c7\u30fc\u30bf\\\u6839\U0001F333", L"--depth", L"2",
        L"--output", L"C:\\\u51fa\u529b\\\u6728\U0001F4C4.txt",
        L"--no-sort"};
    const auto result = branchline::parse_command_line(8, argv);

    expect(result.ok(), result.error);
    expect(result.options.root ==
               std::filesystem::path(
                   L"C:\\\u30c7\u30fc\u30bf\\\u6839\U0001F333"),
           "wide argv should preserve a Unicode positional root");
    expect(result.options.output_file ==
               std::filesystem::path(
                   L"C:\\\u51fa\u529b\\\u6728\U0001F4C4.txt"),
           "wide argv should preserve a separate Unicode output path");
    expect(result.options.show_hidden,
           "options before the positional root should parse");
    expect(result.options.max_depth == 2,
           "options after the positional root should parse");
    expect(!result.options.sort_entries,
           "options after a separate output value should parse");
}

void test_wide_argv_preserves_attached_unicode_output() {
    const wchar_t* argv[] = {
        L"branchline.exe",
        L"--output=C:\\\u51fa\u529b\U0001F4C1\\\u69cb\u9020.txt",
        L"--show-size", L"C:\\\u8cc7\u6599\\\u6839\U0001F333",
        L"--absolute"};
    const auto result = branchline::parse_command_line(5, argv);

    expect(result.ok(), result.error);
    expect(result.options.root ==
               std::filesystem::path(
                   L"C:\\\u8cc7\u6599\\\u6839\U0001F333"),
           "wide positional root should parse after options");
    expect(result.options.output_file ==
               std::filesystem::path(
                   L"C:\\\u51fa\u529b\U0001F4C1\\\u69cb\u9020.txt"),
           "attached --output should preserve its native wide substring");
    expect(result.options.show_size && result.options.absolute_root,
           "options surrounding the positional root should parse");
}

void test_wide_argv_reports_invalid_utf16() {
    const wchar_t invalid_text[] = {static_cast<wchar_t>(0xD800), L'\0'};
    const wchar_t* argv[] = {L"branchline.exe", invalid_text};
    const auto result = branchline::parse_command_line(2, argv);

    expect_error_contains(result, "invalid UTF-16");
}
#endif

void test_option_terminator() {
    const auto result = branchline::parse_arguments({"--", "--not-an-option"});
    expect(result.ok(), result.error);
    expect(result.options.root == std::filesystem::path("--not-an-option"),
           "terminator should permit a dash-prefixed directory");
}

void test_help_and_version_actions() {
    const auto help = branchline::parse_arguments({"--help"});
    expect(help.ok(), help.error);
    expect(help.action == branchline::CliAction::show_help,
           "--help should select help action");

    const auto version = branchline::parse_arguments({"-v"});
    expect(version.ok(), version.error);
    expect(version.action == branchline::CliAction::show_version,
           "-v should select version action");

    const auto first_wins =
        branchline::parse_arguments({"--version", "--help"});
    expect(first_wins.action == branchline::CliAction::show_version,
           "first informational action should win deterministically");
}

void test_help_and_version_text() {
    std::ostringstream help;
    branchline::print_help(help, "my-branchline");
    expect(help.str().find("Usage: my-branchline [directory] [options]") !=
               std::string::npos,
           "help should use the supplied program name");
    expect(help.str().find("--follow-symlinks") != std::string::npos,
           "help should list every supported option");

    std::ostringstream version;
    branchline::print_version(version);
    expect(version.str() == "Branchline 0.1.0\n",
           "version output should match the public contract");
}

void test_invalid_depth_values() {
    expect_error_contains(branchline::parse_arguments({"--depth"}),
                          "missing value");
    expect_error_contains(branchline::parse_arguments({"--depth="}),
                          "non-negative decimal");
    expect_error_contains(branchline::parse_arguments({"--depth", "-1"}),
                          "non-negative decimal");
    expect_error_contains(branchline::parse_arguments({"-d", "+1"}),
                          "non-negative decimal");
    expect_error_contains(branchline::parse_arguments({"--depth", "1x"}),
                          "non-negative decimal");
    expect_error_contains(
        branchline::parse_arguments(
            {"--depth", "999999999999999999999999999999999999999"}),
        "too large");
}

void test_other_parse_errors() {
    expect_error_contains(branchline::parse_arguments({"--unknown"}),
                          "unknown option");
    expect_error_contains(branchline::parse_arguments({"--all=yes"}),
                          "does not take a value");
    expect_error_contains(branchline::parse_arguments({"--ignore"}),
                          "missing value");
    expect_error_contains(branchline::parse_arguments({"--output="}),
                          "missing value");
    expect_error_contains(branchline::parse_arguments({"one", "two"}),
                          "multiple directories");
    expect_error_contains(
        branchline::parse_arguments({"--dirs-only", "--files-only"}),
        "cannot be used together");
}

} // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<void()>>> tests = {
        {"defaults", test_defaults},
        {"all options", test_all_options_and_position_flexibility},
        {"short options", test_short_options_and_argv_overload},
#ifdef _WIN32
        {"wide argv separate paths",
         test_wide_argv_preserves_separate_unicode_paths},
        {"wide argv attached output",
         test_wide_argv_preserves_attached_unicode_output},
        {"wide argv invalid UTF-16", test_wide_argv_reports_invalid_utf16},
#endif
        {"option terminator", test_option_terminator},
        {"help and version actions", test_help_and_version_actions},
        {"help and version text", test_help_and_version_text},
        {"invalid depth", test_invalid_depth_values},
        {"other parse errors", test_other_parse_errors},
    };

    int failures = 0;
    for (const auto& test : tests) {
        try {
            test.second();
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << "[FAIL] " << test.first << ": " << error.what()
                      << '\n';
        }
    }

    if (failures != 0) {
        std::cerr << failures << " CLI test(s) failed\n";
        return 1;
    }
    std::cout << tests.size() << " CLI tests passed\n";
    return 0;
}
