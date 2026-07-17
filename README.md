# Branchline

Branchline is a dependency-free, cross-platform command-line application that
prints a directory as a portable ASCII tree. It is written in C++17 using
`std::filesystem` and is designed to build with GCC, Clang, and Microsoft Visual
C++.

```text
$ branchline example --depth 2

example
|-- include
|   `-- example.hpp
|-- src
|   |-- example.cpp
|   `-- main.cpp
|-- CMakeLists.txt
`-- README.md
```

## Features

- Recursive directory traversal with consistently correct tree indentation
- Directories-first, alphabetical ordering by default
- Portable ASCII branches (`|--`, `` `-- ``) rather than Unicode characters
- Depth limits and directory-only or file-only views
- Optional hidden entries, human-readable file sizes, and absolute root paths
- Repeatable ignore rules with exact names and `*`/`?` wildcards
- Symbolic-link target display without following directory links by default
- Opt-in symbolic-link traversal with cycle prevention
- Output to standard output or directly to a file
- Recoverable handling of inaccessible or disappearing nested entries
- No required third-party runtime or test dependencies

## Requirements

Prebuilt releases do not require CMake or a compiler. The following tools are
only needed when building Branchline from source.

- CMake 3.16 or newer
- A C++17 compiler:
  - GCC 9 or newer on Linux
  - Clang 9 or newer on Linux, paired with a C++17
    `std::filesystem`-capable libstdc++ or libc++
  - Microsoft Visual C++ from Visual Studio 2019 or newer on Windows

## Download and install

Download the package for your system from the
[latest GitHub Release](https://github.com/CurtisJ123/Branchline/releases/latest).
Each release provides:

| System | Recommended download |
| --- | --- |
| Windows x64 | `branchline-<version>-windows-x86_64.exe` installer |
| Windows x64 portable | `branchline-<version>-windows-x86_64.zip` |
| Linux x64 | `branchline-<version>-linux-x86_64.tar.gz` |
| Linux ARM64 | `branchline-<version>-linux-aarch64.tar.gz` |
| macOS Intel | `branchline-<version>-macos-x86_64.tar.gz` |
| macOS Apple silicon | `branchline-<version>-macos-arm64.tar.gz` |

The Windows installer includes an option to add Branchline to `PATH`. After it
finishes, open a new terminal and verify the installation:

```powershell
branchline --version
```

The installer is not currently code-signed, so Windows may show a Microsoft
Defender SmartScreen confirmation before it starts.

For a portable Windows installation, extract the ZIP and run
`bin\branchline.exe`, or place its `bin` directory on `PATH`.

On Linux or macOS, extract the archive and copy the executable to a directory
on `PATH`:

```bash
tar -xzf branchline-<version>-<platform>.tar.gz
mkdir -p "$HOME/.local/bin"
install -m 755 branchline-<version>-<platform>/bin/branchline \
  "$HOME/.local/bin/branchline"
branchline --version
```

If `$HOME/.local/bin` is not already on `PATH`, add it in your shell profile.
The macOS binaries are not currently code-signed or notarized, so macOS may ask
you to approve the downloaded executable in **System Settings > Privacy &
Security** before it can run.

The `SHA256SUMS` file beside the downloads can be used to verify that a package
was downloaded intact.

## Build on Linux

Configure a release build, compile it, and run the tests:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

The executable is written to `build/branchline`.

## Build on Windows

From PowerShell with a Visual Studio C++ toolchain installed:

```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

With a multi-configuration Visual Studio generator, the executable is normally
written to `build\Release\branchline.exe`.

## Installation

This section describes installation from a source build. CMake installs
`branchline` into the platform's normal binary installation directory. On
Linux, a default system-wide installation is:

```bash
sudo cmake --install build
branchline --version
```

For a user-local installation, choose a prefix while configuring and ensure its
`bin` directory is on `PATH`:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX="$HOME/.local"
cmake --build build --parallel
cmake --install build
```

On Windows, install the selected configuration. `--prefix` provides a location
that does not normally require administrator access:

```powershell
cmake --install build --config Release --prefix "$env:LOCALAPPDATA\Branchline"
& "$env:LOCALAPPDATA\Branchline\bin\branchline.exe" --version
```

Add that `bin` directory to `PATH` to invoke `branchline` from any terminal.

## Usage

```text
branchline [directory] [options]
```

If `directory` is omitted, Branchline uses the current working directory.
Paths containing spaces should be quoted in the shell.

| Option | Description |
| --- | --- |
| `-h`, `--help` | Show help information. |
| `-v`, `--version` | Show the application version. |
| `-d`, `--depth <number>` | Limit recursion depth. |
| `-a`, `--all` | Include hidden files and directories. |
| `--dirs-only` | Display directories only. |
| `--files-only` | Display files only. |
| `--show-size` | Display human-readable sizes beside files. |
| `--absolute` | Display the absolute root path. |
| `--follow-symlinks` | Follow symbolic links to directories. |
| `--ignore <pattern>` | Ignore matching entry names; may be repeated. |
| `--output <file>` | Write the tree to a file instead of standard output. |
| `--no-sort` | Preserve filesystem iteration order. |

`--dirs-only` and `--files-only` are mutually exclusive. A missing option value,
an invalid depth, or an unknown option is reported as a command-line error.

The `--files-only` view remains recursive but omits directory nodes. Nested
files are therefore displayed in one flat list using paths relative to the
requested root, such as `src/main.cpp`, so their directory context is retained.
With `--show-size`, byte counts use 1024-based thresholds and the labels `B`,
`KB`, `MB`, `GB`, and `TB`; non-byte units are shown to one decimal place.

### Examples

Print the current directory:

```bash
branchline
```

Limit a project view to three levels:

```bash
branchline ./project --depth 3
```

Include hidden entries and display file sizes:

```bash
branchline . --all --show-size
```

Exclude build output, Git metadata, and temporary files. Ignore rules are
matched against each entry's name:

```bash
branchline . --ignore build --ignore .git --ignore "*.tmp"
```

Write a directory-only view to a file:

```bash
branchline . --dirs-only --output directories.txt
```

Branchline validates that the requested root exists, is a directory, and can
be opened for the requested traversal before it opens `--output`. An existing
output file is therefore preserved when the input path is invalid or the root
cannot be opened. If the output file is inside the requested root, Branchline
omits that file from the rendered tree.

Windows paths work when quoted normally in PowerShell:

```powershell
branchline "C:\Users\Example\My Project" --depth 2
```

The version command has stable output suitable for scripts:

```text
$ branchline --version
Branchline 0.1.0
```

## Exit codes

| Code | Meaning |
| ---: | --- |
| `0` | Success |
| `1` | General runtime error |
| `2` | Invalid command-line arguments |
| `3` | Invalid input path |
| `4` | Output file error |

Errors are written to standard error. Output-file failures are diagnosed using
the output path, including failures detected while flushing or closing the
file. Failure to inspect one nested directory does not abort the rest of an
otherwise valid traversal; Branchline emits an informative marker and
continues where possible.

## Testing

The test suite uses small, dependency-free C++ executables plus a CMake-script
process integration test, all registered with CTest. The integration coverage
checks the public help/version output, process exit codes, Unicode and spaced
paths, file-output success and failure, preservation of existing output for an
invalid input, and output files located inside the rendered root. Each suite
creates temporary filesystem fixtures and cleans them up afterward.

```bash
cmake -S . -B build -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

For a multi-configuration generator on Windows, include the configuration:

```powershell
cmake --build build --config Debug
ctest --test-dir build -C Debug --output-on-failure
```

Set `-DBUILD_TESTING=OFF` when only the application is needed.

## Architecture

- `src/main.cpp` maps parsing, filesystem, and output failures to process exit
  codes.
- `cli.*` parses arguments and owns help/version presentation.
- `options.hpp` contains the configuration shared by parsing and rendering.
- `tree.*` performs filesystem traversal and writes the rendered tree to any
  `std::ostream`.
- `wildcard.*` implements dependency-free `*` and `?` matching for ignore
  rules.

The application and tests link the same `branchline_core` library. The project
version is defined once in the root `CMakeLists.txt` and exposed to the code
through a generated header.

## Platform-specific behavior

- On Linux, names beginning with `.` are considered hidden. On Windows, dot
  names are treated consistently and the Windows hidden-file attribute is also
  considered.
- The Windows executable uses the native wide-character command line, so path
  decoding does not depend on the active ANSI code page. Rendered names and
  redirected output are UTF-8. While attached to a Windows console, Branchline
  temporarily selects the UTF-8 console output code page and restores the
  previous value before exiting; actual glyph coverage still depends on the
  terminal and font.
- Directory symbolic links are shown but not traversed unless
  `--follow-symlinks` is supplied. Links are rendered as `name -> target`, and
  following a link that resolves to an ancestor produces a `[cycle detected]`
  marker instead of recurring. Creating or accessing symbolic links on Windows
  can depend on the account's permissions and Developer Mode setting.
- On Windows, the decision to treat a directory junction or another reparse
  point as a symbolic link follows its classification by the active
  `std::filesystem` implementation. Junction behavior is therefore not
  guaranteed to match `--follow-symlinks`; use an actual directory symbolic
  link when that option's precise display and traversal behavior matters.
- Branchline uses native wide paths on Windows but does not install its own
  `longPathAware` application manifest. Unprefixed paths beyond the traditional
  Win32 `MAX_PATH` limit are therefore not guaranteed; behavior depends on the
  Windows long-path policy and the compiler runtime. Extended-length `\\?\`
  paths may be used where the shell and `std::filesystem` accept them, subject
  to the normal extended-path rules.
- `--no-sort` exposes the order supplied by the underlying filesystem; that
  order is intentionally not portable or stable.
- Ignore patterns match individual file or directory names, not full paths.
- Permission results can differ by operating system and by the privileges of
  the current process.

## Contributing

Bug reports and focused pull requests are welcome. Before submitting a change:

1. Keep the implementation portable and limited to standard C++ where
   practical.
2. Add or update tests for observable behavior.
3. Build with compiler warnings enabled and run CTest on a supported platform.
4. Avoid adding a required dependency unless the portability and maintenance
   tradeoff is clearly justified.

## Making a release

Releases are built and published by GitHub Actions. Update the version in
`CMakeLists.txt`, commit and push the change, then create and push a matching
tag:

```bash
git tag -a v0.2.0 -m "Branchline 0.2.0"
git push origin v0.2.0
```

The tag must be `v` followed by the exact CMake project version. The release
workflow builds and tests all supported packages, creates `SHA256SUMS`, and
publishes the downloads to GitHub Releases.

## License

Branchline is available under the [MIT License](LICENSE).
