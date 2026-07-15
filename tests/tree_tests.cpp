#include "branchline/tree.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <streambuf>
#include <string>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace {

namespace fs = std::filesystem;

template <typename String>
std::string utf8_bytes(const String& encoded) {
    static_assert(sizeof(typename String::value_type) == sizeof(char),
                  "UTF-8 code units must be byte-sized");
    return std::string(reinterpret_cast<const char*>(encoded.data()),
                       encoded.size());
}

std::string path_to_utf8(const fs::path& path) {
    return utf8_bytes(path.u8string());
}

fs::path path_from_utf8(const std::string& encoded) {
#if defined(__cpp_char8_t)
    const auto* bytes = reinterpret_cast<const char8_t*>(encoded.data());
    return fs::path(std::u8string(bytes, encoded.size()));
#else
    return fs::u8path(encoded);
#endif
}

class TempTree {
public:
    explicit TempTree(const std::string& test_name) {
        static std::size_t sequence = 0;
        const auto tick = std::chrono::high_resolution_clock::now()
                              .time_since_epoch()
                              .count();
        root = fs::temp_directory_path() /
               ("branchline-tree-tests-" + std::to_string(tick) + "-" +
                std::to_string(sequence++)) /
               test_name;
        std::error_code error;
        fs::create_directories(root, error);
        if (error) {
            throw std::runtime_error("could not create temporary test tree: " +
                                     error.message());
        }
    }

    TempTree(const TempTree&) = delete;
    TempTree& operator=(const TempTree&) = delete;

    ~TempTree() {
        std::error_code error;
        fs::remove_all(root.parent_path(), error);
    }

    void make_directory(const fs::path& relative_path) const {
        std::error_code error;
        fs::create_directories(root / relative_path, error);
        if (error) {
            throw std::runtime_error("could not create test directory: " +
                                     error.message());
        }
    }

    void make_file(const fs::path& relative_path,
                   const std::string& contents = {}) const {
        make_directory(relative_path.parent_path());
        std::ofstream stream(root / relative_path,
                             std::ios::out | std::ios::binary | std::ios::trunc);
        stream << contents;
        if (!stream) {
            throw std::runtime_error("could not create test file");
        }
    }

    fs::path root;
};

struct RenderedTree {
    branchline::TreeResult result;
    std::string text;
};

RenderedTree render(const branchline::Options& options) {
    std::ostringstream output;
    const branchline::TreeResult result =
        branchline::render_tree(options, output);
    return {result, output.str()};
}

branchline::Options options_for(const TempTree& tree) {
    branchline::Options options;
    options.root = tree.root;
    return options;
}

void expect(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void expect_equal(const std::string& actual,
                  const std::string& expected,
                  const std::string& message) {
    if (actual != expected) {
        throw std::runtime_error(message + "\nexpected:\n" + expected +
                                 "actual:\n" + actual);
    }
}

std::string root_line(const TempTree& tree) {
    return path_to_utf8(tree.root) + "\n";
}

class RejectingStreamBuffer final : public std::streambuf {
protected:
    int_type overflow(int_type) override {
        return traits_type::eof();
    }

    std::streamsize xsputn(const char*, std::streamsize) override {
        return 0;
    }
};

void empty_directory_prints_only_the_root() {
    const TempTree tree("empty");
    const RenderedTree rendered = render(options_for(tree));
    expect(rendered.result.ok(), "empty directory rendering failed");
    expect_equal(rendered.text, root_line(tree),
                 "empty directory output was incorrect");
    expect(rendered.result.entries_written == 0,
           "empty tree reported an entry");
}

void one_file_uses_the_final_connector() {
    const TempTree tree("one file");
    tree.make_file("only.txt");
    const RenderedTree rendered = render(options_for(tree));
    expect_equal(rendered.text, root_line(tree) + "`-- only.txt\n",
                 "single-file connector was incorrect");
}

void hierarchy_has_exact_indentation_and_ordering() {
    const TempTree tree("hierarchy");
    tree.make_file("README.md");
    tree.make_file(fs::path{"src"} / "nested" / "main.cpp");
    tree.make_file(fs::path{"include"} / "z.hpp");
    tree.make_file(fs::path{"include"} / "a.hpp");

    const RenderedTree rendered = render(options_for(tree));
    const std::string expected =
        root_line(tree) +
        "|-- include\n"
        "|   |-- a.hpp\n"
        "|   `-- z.hpp\n"
        "|-- src\n"
        "|   `-- nested\n"
        "|       `-- main.cpp\n"
        "`-- README.md\n";
    expect_equal(rendered.text, expected,
                 "hierarchical indentation or sorting was incorrect");
}

void directories_are_sorted_before_files() {
    const TempTree tree("ordering");
    tree.make_file("alpha.txt");
    tree.make_file("zeta.txt");
    tree.make_directory("beta-dir");
    tree.make_directory("alpha-dir");

    const RenderedTree rendered = render(options_for(tree));
    const std::string expected =
        root_line(tree) +
        "|-- alpha-dir\n"
        "|-- beta-dir\n"
        "|-- alpha.txt\n"
        "`-- zeta.txt\n";
    expect_equal(rendered.text, expected,
                 "directories-first ordering was incorrect");
}

void no_sort_keeps_entries_and_connectors_valid() {
    const TempTree tree("no sort");
    tree.make_file("zeta.txt");
    tree.make_directory("alpha-dir");
    tree.make_file("middle.txt");
    tree.make_directory("beta-dir");

    branchline::Options options = options_for(tree);
    options.sort_entries = false;
    options.max_depth = 1;
    std::istringstream lines(render(options).text);
    std::string line;
    expect(static_cast<bool>(std::getline(lines, line)),
           "--no-sort output omitted its root");
    expect(line == path_to_utf8(tree.root),
           "--no-sort output changed its root label");

    std::vector<std::string> rendered_names;
    std::size_t final_connectors = 0;
    while (std::getline(lines, line)) {
        const bool branch = line.rfind("|-- ", 0) == 0;
        const bool final = line.rfind("`-- ", 0) == 0;
        expect(branch || final,
               "--no-sort produced an invalid top-level connector");
        final_connectors += final ? 1U : 0U;
        rendered_names.push_back(line.substr(4));
    }

    std::sort(rendered_names.begin(), rendered_names.end());
    expect(rendered_names ==
               std::vector<std::string>({"alpha-dir", "beta-dir",
                                         "middle.txt", "zeta.txt"}),
           "--no-sort lost or duplicated a directory entry");
    expect(final_connectors == 1,
           "--no-sort did not emit exactly one final connector");
}

void depth_uses_the_root_as_depth_zero() {
    const TempTree tree("depth");
    tree.make_file(fs::path{"alpha"} / "beta" / "deep.txt");
    tree.make_file("root.txt");

    branchline::Options options = options_for(tree);
    options.max_depth = 0;
    expect_equal(render(options).text, root_line(tree),
                 "depth zero should print only the root");

    options.max_depth = 1;
    expect_equal(render(options).text,
                 root_line(tree) +
                     "|-- alpha\n"
                     "`-- root.txt\n",
                 "depth one should print immediate children");

    options.max_depth = 2;
    expect_equal(render(options).text,
                 root_line(tree) +
                     "|-- alpha\n"
                     "|   `-- beta\n"
                     "`-- root.txt\n",
                 "depth two should stop before great-grandchildren");
}

void hidden_entries_are_filtered_unless_requested() {
    const TempTree tree("hidden");
    tree.make_file(fs::path{".private"} / "inside.txt");
    tree.make_file(".secret");
    tree.make_file("visible.txt");

    branchline::Options options = options_for(tree);
    expect_equal(render(options).text,
                 root_line(tree) + "`-- visible.txt\n",
                 "hidden entries were shown by default");

    options.show_hidden = true;
    expect_equal(render(options).text,
                 root_line(tree) +
                     "|-- .private\n"
                     "|   `-- inside.txt\n"
                     "|-- .secret\n"
                     "`-- visible.txt\n",
                 "--all did not include hidden entries");
}

#ifdef _WIN32
void windows_hidden_attribute_is_respected() {
    const TempTree tree("Windows hidden attribute");
    tree.make_file("attribute-hidden.txt");
    tree.make_file("visible.txt");

    const fs::path hidden_path = tree.root / "attribute-hidden.txt";
    const DWORD original_attributes = GetFileAttributesW(hidden_path.c_str());
    expect(original_attributes != INVALID_FILE_ATTRIBUTES,
           "could not inspect Windows test-file attributes");
    expect(SetFileAttributesW(hidden_path.c_str(),
                              original_attributes | FILE_ATTRIBUTE_HIDDEN) != 0,
           "could not set the Windows hidden-file attribute");

    branchline::Options options = options_for(tree);
    const RenderedTree filtered = render(options);
    options.show_hidden = true;
    const RenderedTree shown = render(options);

    // Restore the original attributes before assertions can throw so the
    // temporary fixture remains straightforward to clean up.
    (void)SetFileAttributesW(hidden_path.c_str(), original_attributes);

    expect_equal(filtered.text,
                 root_line(tree) + "`-- visible.txt\n",
                 "a Windows hidden-attribute file was shown by default");
    expect_equal(shown.text,
                 root_line(tree) +
                     "|-- attribute-hidden.txt\n"
                     "`-- visible.txt\n",
                 "--all omitted a Windows hidden-attribute file");
}
#endif

void directories_only_keeps_the_hierarchy() {
    const TempTree tree("directories only");
    tree.make_file(fs::path{"alpha"} / "beta" / "inside.txt");
    tree.make_file(fs::path{"alpha"} / "other.txt");
    tree.make_file("root.txt");

    branchline::Options options = options_for(tree);
    options.directories_only = true;
    expect_equal(render(options).text,
                 root_line(tree) +
                     "`-- alpha\n"
                     "    `-- beta\n",
                 "--dirs-only retained a file or lost hierarchy");
}

void files_only_is_a_recursive_flat_projection() {
    const TempTree tree("files only");
    tree.make_file("alpha.txt");
    tree.make_file(fs::path{"src"} / "main.cpp");
    tree.make_file(fs::path{"src"} / "nested" / "util.cpp");
    tree.make_file(fs::path{".hidden"} / "secret.txt");

    branchline::Options options = options_for(tree);
    options.files_only = true;
    expect_equal(render(options).text,
                 root_line(tree) +
                     "|-- alpha.txt\n"
                     "|-- src/main.cpp\n"
                     "`-- src/nested/util.cpp\n",
                 "--files-only did not recursively project relative paths");

    options.max_depth = 1;
    expect_equal(render(options).text,
                 root_line(tree) + "`-- alpha.txt\n",
                 "--files-only did not respect the depth limit");

    options.max_depth = 2;
    expect_equal(render(options).text,
                 root_line(tree) +
                     "|-- alpha.txt\n"
                     "`-- src/main.cpp\n",
                 "--files-only used inconsistent nested depth");
}

void ignore_patterns_filter_names_and_prune_directories() {
    const TempTree tree("ignore");
    tree.make_file(fs::path{"build"} / "artifact.bin");
    tree.make_file(fs::path{"src"} / "keep.cpp");
    tree.make_file(fs::path{"src"} / "scratch.tmp");
    tree.make_file("file1.log");
    tree.make_file("file10.log");

    branchline::Options options = options_for(tree);
    options.ignore_patterns = {"build", "*.tmp", "file?.log"};
    expect_equal(render(options).text,
                 root_line(tree) +
                     "|-- src\n"
                     "|   `-- keep.cpp\n"
                     "`-- file10.log\n",
                 "exact, '*' or '?' ignore matching failed");
}

void spaces_in_paths_are_preserved() {
    const TempTree tree("directory with spaces");
    tree.make_file(fs::path{"child folder"} / "file name.txt");

    const RenderedTree rendered = render(options_for(tree));
    expect_equal(rendered.text,
                 root_line(tree) +
                     "`-- child folder\n"
                     "    `-- file name.txt\n",
                 "spaces in filesystem paths were not preserved");
}

void unicode_names_are_rendered_as_utf8_bytes() {
    const TempTree tree("unicode");
    const std::string directory_name = "caf\xc3\xa9";
    const std::string file_name = "\xe9\x9b\xaa.txt";
    tree.make_file(path_from_utf8(directory_name) /
                   path_from_utf8(file_name));

    branchline::Options options = options_for(tree);
    expect_equal(render(options).text,
                 root_line(tree) +
                     "`-- " + directory_name + "\n" +
                     "    `-- " + file_name + "\n",
                 "Unicode hierarchy names were not encoded as UTF-8");

    options.files_only = true;
    expect_equal(render(options).text,
                 root_line(tree) + "`-- " + directory_name + "/" +
                     file_name + "\n",
                 "Unicode relative file paths were not encoded as UTF-8");
}

void output_file_is_excluded_from_both_traversal_modes() {
    const TempTree tree("output exclusion");
    tree.make_file("kept.txt");
    tree.make_file("tree.txt", "previous output");

    const fs::path output_path = tree.root / "." / "tree.txt";
    std::ofstream open_output(output_path,
                              std::ios::out | std::ios::binary | std::ios::app);
    expect(open_output.is_open(), "could not hold the output file open");

    branchline::Options options = options_for(tree);
    options.output_file = output_path;
    RenderedTree rendered = render(options);
    expect_equal(rendered.text,
                 root_line(tree) + "`-- kept.txt\n",
                 "the output file appeared in hierarchy traversal");
    expect(rendered.result.entries_written == 1,
           "the excluded output file was counted as an entry");

    options.files_only = true;
    rendered = render(options);
    expect_equal(rendered.text,
                 root_line(tree) + "`-- kept.txt\n",
                 "the output file appeared in files-only traversal");
}

void output_stream_failures_are_reported() {
    const TempTree tree("output failure");
    tree.make_file("entry.txt");
    RejectingStreamBuffer buffer;
    std::ostream output(&buffer);

    const branchline::TreeResult result =
        branchline::render_tree(options_for(tree), output);
    expect(result.status == branchline::TreeStatus::output_error,
           "a failed output stream did not return output_error");
    expect(result.error == std::make_error_code(std::errc::io_error),
           "a failed output stream did not report an I/O error");
    expect(result.error_path == tree.root,
           "a failed output stream did not identify the requested root");
}

void root_open_failures_are_fatal_when_observable() {
#ifndef _WIN32
    const TempTree tree("root open failure");
    std::error_code error;
    fs::permissions(tree.root, fs::perms::none,
                    fs::perm_options::replace, error);
    if (error) {
        return;
    }

    const RenderedTree rendered = render(options_for(tree));
    fs::permissions(tree.root, fs::perms::owner_all,
                    fs::perm_options::replace, error);

    // Elevated test users may retain directory access despite mode bits.
    if (rendered.result.ok()) {
        return;
    }
    expect(rendered.result.status == branchline::TreeStatus::filesystem_error,
           "a root directory open failure was treated as recoverable");
    expect(rendered.result.error_path == tree.root,
           "a root directory open failure reported the wrong path");
#endif
}

void sizes_are_human_readable() {
    expect_equal(branchline::format_file_size(0), "0 B",
                 "zero-byte size formatting failed");
    expect_equal(branchline::format_file_size(1023), "1023 B",
                 "byte size formatting failed");
    expect_equal(branchline::format_file_size(1024), "1.0 KB",
                 "kilobyte size formatting failed");
    expect_equal(branchline::format_file_size(1536), "1.5 KB",
                 "fractional size formatting failed");
    expect_equal(branchline::format_file_size(1024ULL * 1024ULL), "1.0 MB",
                 "megabyte size formatting failed");

    const TempTree tree("sizes");
    tree.make_file("payload.bin", std::string(1536, 'x'));
    branchline::Options options = options_for(tree);
    options.show_size = true;
    expect_equal(render(options).text,
                 root_line(tree) + "`-- payload.bin [1.5 KB]\n",
                 "file size was not appended to a rendered entry");
}

void invalid_inputs_return_status_without_output() {
    const TempTree tree("invalid inputs");
    branchline::Options options = options_for(tree);
    options.root /= "missing";
    RenderedTree rendered = render(options);
    expect(rendered.result.status == branchline::TreeStatus::invalid_path,
           "missing root did not return invalid_path");
    expect(rendered.text.empty(), "invalid root produced partial output");

    tree.make_file("plain.txt");
    options.root = tree.root / "plain.txt";
    rendered = render(options);
    expect(rendered.result.status == branchline::TreeStatus::not_directory,
           "file root did not return not_directory");

    options.root /= "child";
    rendered = render(options);
    expect(rendered.result.status == branchline::TreeStatus::not_directory ||
               rendered.result.status == branchline::TreeStatus::invalid_path,
           "a path below a non-directory component was not invalid input");

    options = options_for(tree);
    options.directories_only = true;
    options.files_only = true;
    rendered = render(options);
    expect(rendered.result.status == branchline::TreeStatus::invalid_options,
           "incompatible library options were not rejected");
    expect(rendered.text.empty(), "invalid options produced partial output");
}

void absolute_root_is_normalized() {
    const TempTree tree("absolute");
    branchline::Options options = options_for(tree);
    options.root /= ".";
    options.absolute_root = true;
    const RenderedTree rendered = render(options);
    const std::string expected_root =
        path_to_utf8(fs::absolute(options.root).lexically_normal()) + "\n";
    expect_equal(rendered.text, expected_root,
                 "absolute root label was not normalized");
}

void directory_symlinks_are_displayed_and_cycles_are_stopped() {
    const TempTree tree("symlink cycle");
    std::error_code error;
    fs::create_directory_symlink(fs::path{"."}, tree.root / "loop", error);
    if (error) {
        // Creating symlinks commonly requires an explicit Windows privilege;
        // the behavior is covered whenever the running platform permits it.
        return;
    }

    branchline::Options options = options_for(tree);
    RenderedTree rendered = render(options);
    expect_equal(rendered.text,
                 root_line(tree) + "`-- loop -> .\n",
                 "directory symlink was not displayed without traversal");

    options.follow_symlinks = true;
    rendered = render(options);
    expect(rendered.result.ok(), "cycle-safe symlink rendering failed");
    expect_equal(rendered.text,
                 root_line(tree) +
                     "`-- loop -> .\n"
                     "    `-- [cycle detected]\n",
                 "followed symlink cycle was not marked and stopped");
    expect(rendered.result.recoverable_errors == 1,
           "cycle marker was not counted as a recoverable error");

    options.follow_symlinks = false;
    options.files_only = true;
    rendered = render(options);
    expect_equal(rendered.text, root_line(tree),
                 "directory symlink was treated as a file");
}

} // namespace

int main() {
    const std::vector<std::pair<const char*, std::function<void()>>> tests = {
        {"empty directory", empty_directory_prints_only_the_root},
        {"single file", one_file_uses_the_final_connector},
        {"hierarchy", hierarchy_has_exact_indentation_and_ordering},
        {"directories first", directories_are_sorted_before_files},
        {"no sort", no_sort_keeps_entries_and_connectors_valid},
        {"depth", depth_uses_the_root_as_depth_zero},
        {"hidden entries", hidden_entries_are_filtered_unless_requested},
#ifdef _WIN32
        {"Windows hidden attribute", windows_hidden_attribute_is_respected},
#endif
        {"directories only", directories_only_keeps_the_hierarchy},
        {"files only", files_only_is_a_recursive_flat_projection},
        {"ignore patterns", ignore_patterns_filter_names_and_prune_directories},
        {"spaces", spaces_in_paths_are_preserved},
        {"Unicode", unicode_names_are_rendered_as_utf8_bytes},
        {"output exclusion", output_file_is_excluded_from_both_traversal_modes},
        {"output failure", output_stream_failures_are_reported},
        {"root open failure", root_open_failures_are_fatal_when_observable},
        {"sizes", sizes_are_human_readable},
        {"invalid inputs", invalid_inputs_return_status_without_output},
        {"absolute root", absolute_root_is_normalized},
        {"symlinks", directory_symlinks_are_displayed_and_cycles_are_stopped},
    };

    std::size_t failures = 0;
    for (const auto& test : tests) {
        try {
            test.second();
            std::cout << "[PASS] " << test.first << '\n';
        } catch (const std::exception& error) {
            ++failures;
            std::cerr << "[FAIL] " << test.first << ": " << error.what()
                      << '\n';
        }
    }

    if (failures != 0) {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << tests.size() << " test(s) passed\n";
    return 0;
}
