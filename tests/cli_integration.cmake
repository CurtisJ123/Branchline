cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED BRANCHLINE_EXE OR NOT EXISTS "${BRANCHLINE_EXE}")
    message(FATAL_ERROR "BRANCHLINE_EXE must name the built branchline executable")
endif()
if(NOT DEFINED EXPECTED_VERSION)
    message(FATAL_ERROR "EXPECTED_VERSION is required")
endif()
if(NOT DEFINED TEST_TEMP_DIR OR TEST_TEMP_DIR STREQUAL "")
    message(FATAL_ERROR "TEST_TEMP_DIR is required")
endif()

function(run_branchline case_name expected_exit)
    execute_process(
        COMMAND "${BRANCHLINE_EXE}" ${ARGN}
        RESULT_VARIABLE actual_exit
        OUTPUT_VARIABLE captured_stdout
        ERROR_VARIABLE captured_stderr
        ENCODING UTF-8
    )

    # C and C++ text streams use CRLF on Windows. Normalize captures so exact
    # public-output assertions are platform independent.
    string(REPLACE "\r\n" "\n" captured_stdout "${captured_stdout}")
    string(REPLACE "\r\n" "\n" captured_stderr "${captured_stderr}")

    if(NOT "${actual_exit}" STREQUAL "${expected_exit}")
        message(FATAL_ERROR
            "${case_name}: expected exit ${expected_exit}, got ${actual_exit}\n"
            "stdout:\n${captured_stdout}\n"
            "stderr:\n${captured_stderr}")
    endif()

    set(BRANCHLINE_STDOUT "${captured_stdout}" PARENT_SCOPE)
    set(BRANCHLINE_STDERR "${captured_stderr}" PARENT_SCOPE)
endfunction()

function(assert_capture_equals variable_name expected context)
    if(NOT "${${variable_name}}" STREQUAL "${expected}")
        message(FATAL_ERROR
            "${context}: unexpected text\n"
            "expected:\n${expected}\n"
            "actual:\n${${variable_name}}")
    endif()
endfunction()

function(assert_capture_contains variable_name expected_fragment context)
    string(FIND "${${variable_name}}" "${expected_fragment}" position)
    if(position EQUAL -1)
        message(FATAL_ERROR
            "${context}: expected '${expected_fragment}' in:\n"
            "${${variable_name}}")
    endif()
endfunction()

function(assert_capture_excludes variable_name forbidden_fragment context)
    string(FIND "${${variable_name}}" "${forbidden_fragment}" position)
    if(NOT position EQUAL -1)
        message(FATAL_ERROR
            "${context}: did not expect '${forbidden_fragment}' in:\n"
            "${${variable_name}}")
    endif()
endfunction()

file(REMOVE_RECURSE "${TEST_TEMP_DIR}")
file(MAKE_DIRECTORY "${TEST_TEMP_DIR}")

set(input_root "${TEST_TEMP_DIR}/input root café")
file(MAKE_DIRECTORY "${input_root}/nested")
file(WRITE "${input_root}/alpha.txt" "alpha\n")
file(WRITE "${input_root}/café.txt" "unicode\n")
file(WRITE "${input_root}/nested/child.txt" "child\n")

# Informational actions are successful, flushed through a pipe, and stable.
run_branchline("help" 0 --help)
assert_capture_contains(BRANCHLINE_STDOUT
    "Usage: branchline [directory] [options]" "help output")
assert_capture_equals(BRANCHLINE_STDERR "" "help stderr")

run_branchline("version" 0 --version)
assert_capture_equals(BRANCHLINE_STDOUT
    "Branchline ${EXPECTED_VERSION}\n" "version output")
assert_capture_equals(BRANCHLINE_STDERR "" "version stderr")

# A real traversal covers exit 0, paths containing spaces, and Unicode argv and
# filenames. Redirected process output must remain UTF-8.
run_branchline("stdout tree" 0 "${input_root}")
assert_capture_contains(BRANCHLINE_STDOUT "alpha.txt" "stdout tree")
assert_capture_contains(BRANCHLINE_STDOUT "café.txt" "UTF-8 tree output")
assert_capture_equals(BRANCHLINE_STDERR "" "stdout tree stderr")

# Parsing errors are exit 2 and never attempt filesystem work.
run_branchline("invalid arguments" 2 --definitely-not-an-option)
assert_capture_contains(BRANCHLINE_STDERR "unknown option" "parse error")

# Both forms of invalid requested input are exit 3.
set(plain_file "${TEST_TEMP_DIR}/not-a-directory.txt")
file(WRITE "${plain_file}" "not a directory\n")
run_branchline("non-directory input" 3 "${plain_file}")
assert_capture_contains(BRANCHLINE_STDERR
    "path is not a directory" "non-directory diagnostic")

set(path_below_file "${plain_file}/child")
run_branchline("path below non-directory input" 3 "${path_below_file}")

set(missing_root "${TEST_TEMP_DIR}/missing input")
set(preserved_output "${TEST_TEMP_DIR}/preserve me.txt")
set(sentinel "existing output must survive\n")
file(WRITE "${preserved_output}" "${sentinel}")
run_branchline("missing input preserves output" 3
    "${missing_root}" --output "${preserved_output}")
file(READ "${preserved_output}" preserved_contents)
if(NOT preserved_contents STREQUAL sentinel)
    message(FATAL_ERROR
        "invalid input truncated or changed an existing --output file")
endif()

# Successful file output is empty on stdout and contains the rendered tree.
set(output_file "${TEST_TEMP_DIR}/tree output.txt")
run_branchline("file output" 0 "${input_root}" --output "${output_file}")
assert_capture_equals(BRANCHLINE_STDOUT "" "file-output stdout")
assert_capture_equals(BRANCHLINE_STDERR "" "file-output stderr")
file(READ "${output_file}" output_contents)
string(REPLACE "\r\n" "\n" output_contents "${output_contents}")
set(BRANCHLINE_FILE_CONTENTS "${output_contents}")
assert_capture_contains(BRANCHLINE_FILE_CONTENTS "alpha.txt" "file output")
assert_capture_contains(BRANCHLINE_FILE_CONTENTS "café.txt" "UTF-8 file output")

# An existing directory is not a writable regular output file on any supported
# platform. The executable owns this failure and returns exit 4.
set(unopenable_output "${TEST_TEMP_DIR}/cannot-open-as-file")
file(MAKE_DIRECTORY "${unopenable_output}")
run_branchline("output open failure" 4
    "${input_root}" --output "${unopenable_output}")
assert_capture_contains(BRANCHLINE_STDERR
    "cannot-open-as-file" "output-error path")

# Opening an output inside the input root must not make that output an entry in
# its own tree (or recurse/grow by observing itself).
set(inside_output "${input_root}/__branchline_generated_output__.txt")
run_branchline("output inside root" 0
    "${input_root}" --output "${inside_output}")
file(READ "${inside_output}" inside_contents)
string(REPLACE "\r\n" "\n" inside_contents "${inside_contents}")
set(BRANCHLINE_INSIDE_CONTENTS "${inside_contents}")
assert_capture_contains(BRANCHLINE_INSIDE_CONTENTS
    "alpha.txt" "inside-root output")
assert_capture_excludes(BRANCHLINE_INSIDE_CONTENTS
    "__branchline_generated_output__.txt" "inside-root output")

file(REMOVE_RECURSE "${TEST_TEMP_DIR}")
