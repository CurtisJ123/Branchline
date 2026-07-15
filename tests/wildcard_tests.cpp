#include "branchline/wildcard.hpp"

#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

class TestFailure : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

void expect_match(const std::string& pattern, const std::string& text,
                  bool expected) {
    const bool actual = branchline::wildcard_match(pattern, text);
    if (actual != expected) {
        throw TestFailure("pattern '" + pattern + "' against '" + text +
                          "' expected " + (expected ? "match" : "no match"));
    }
}

void test_exact_matching() {
    expect_match("", "", true);
    expect_match("", "file", false);
    expect_match("README.md", "README.md", true);
    expect_match("README.md", "readme.md", false);
    expect_match("build", "build-cache", false);
}

void test_star_matching() {
    expect_match("*", "", true);
    expect_match("*", "anything", true);
    expect_match("*.tmp", "cache.tmp", true);
    expect_match("*.tmp", ".tmp", true);
    expect_match("*.tmp", "cache.tmp.old", false);
    expect_match("build*", "build", true);
    expect_match("a*b*c", "axybzzc", true);
    expect_match("a*b*c", "ac", false);
    expect_match("a**b***c", "abc", true);
}

void test_question_mark_matching() {
    expect_match("?", "a", true);
    expect_match("?", "", false);
    expect_match("file?.cpp", "file1.cpp", true);
    expect_match("file?.cpp", "file10.cpp", false);
    expect_match("??", "ab", true);
    expect_match("??", "a", false);
}

void test_mixed_matching_and_backtracking() {
    expect_match("a*?c", "abbbc", true);
    expect_match("a*?c", "ac", false);
    expect_match("*ab?d", "zzabxd", true);
    expect_match("*ab?d", "zzabd", false);
    expect_match("*a*b", "aaaaaaaaac", false);
    expect_match("*foo*bar?", "prefix-foo-middle-bar7", true);
}

void test_path_characters_are_ordinary() {
    expect_match("src/*.cpp", "src/main.cpp", true);
    expect_match("src/*.cpp", "src/nested/main.cpp", true);
    expect_match("C:/*/file", "C:/tmp/file", true);
    expect_match("a\\*", "a\\anything", true);
}

} // namespace

int main() {
    const std::vector<std::pair<std::string, std::function<void()>>> tests = {
        {"exact", test_exact_matching},
        {"star", test_star_matching},
        {"question mark", test_question_mark_matching},
        {"mixed", test_mixed_matching_and_backtracking},
        {"ordinary path characters", test_path_characters_are_ordinary},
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
        std::cerr << failures << " wildcard test(s) failed\n";
        return 1;
    }
    std::cout << tests.size() << " wildcard tests passed\n";
    return 0;
}
