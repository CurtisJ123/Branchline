#include "branchline/tree.hpp"

#include "branchline/wildcard.hpp"

#include <algorithm>
#include <iomanip>
#include <ostream>
#include <sstream>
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
#include <Windows.h>
#endif

namespace branchline {
namespace {

namespace fs = std::filesystem;

struct Entry {
    fs::path path;
    std::string name;
    bool type_known = false;
    bool is_directory = false;
    bool is_regular_file = false;
    bool is_symlink = false;
    fs::path symlink_target;
    std::error_code metadata_error;
    std::error_code target_status_error;
    std::error_code read_symlink_error;
};

struct DirectoryListing {
    std::vector<Entry> entries;
    std::error_code open_error;
    std::error_code iteration_error;
};

struct FlatItem {
    Entry entry;
    std::string display_name;
    bool marker = false;
};

bool is_error(const std::error_code& error, std::errc condition) noexcept {
    return error == std::make_error_condition(condition);
}

TreeStatus root_error_status(const std::error_code& error) noexcept {
    if (is_error(error, std::errc::no_such_file_or_directory)) {
        return TreeStatus::invalid_path;
    }
    if (is_error(error, std::errc::not_a_directory)) {
        return TreeStatus::not_directory;
    }
    return TreeStatus::filesystem_error;
}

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

std::string generic_path_to_utf8(const fs::path& path) {
    return utf8_bytes(path.generic_u8string());
}

std::string error_marker(const std::error_code& error) {
    if (is_error(error, std::errc::permission_denied)) {
        return "[permission denied]";
    }
    if (is_error(error, std::errc::no_such_file_or_directory)) {
        return "[entry disappeared]";
    }
    if (is_error(error, std::errc::too_many_symbolic_link_levels)) {
        return "[symlink cycle]";
    }

    const std::string message = error.message();
    return message.empty() ? "[unavailable]" : "[unavailable: " + message + "]";
}

bool is_hidden(const fs::path& path, const std::string& name) noexcept {
    if (!name.empty() && name.front() == '.') {
        return true;
    }

#ifdef _WIN32
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
           (attributes & FILE_ATTRIBUTE_HIDDEN) != 0;
#else
    (void)path;
    return false;
#endif
}

bool is_ignored(const Options& options, const std::string& name) noexcept {
    return std::any_of(options.ignore_patterns.begin(),
                       options.ignore_patterns.end(),
                       [&name](const std::string& pattern) {
                           return wildcard_match(pattern, name);
                       });
}

Entry inspect_entry(const fs::directory_entry& directory_entry) {
    Entry entry;
    entry.path = directory_entry.path();
    entry.name = path_to_utf8(entry.path.filename());

    std::error_code error;
    const fs::file_status link_status = directory_entry.symlink_status(error);
    if (error || link_status.type() == fs::file_type::not_found) {
        entry.metadata_error = error ? error :
            std::make_error_code(std::errc::no_such_file_or_directory);
        return entry;
    }

    entry.is_symlink = fs::is_symlink(link_status);
    if (!entry.is_symlink) {
        entry.type_known = true;
        entry.is_directory = fs::is_directory(link_status);
        entry.is_regular_file = fs::is_regular_file(link_status);
        return entry;
    }

    entry.symlink_target = fs::read_symlink(entry.path, error);
    if (error) {
        entry.read_symlink_error = error;
    }

    error.clear();
    const fs::file_status target_status = directory_entry.status(error);
    if (error || target_status.type() == fs::file_type::not_found) {
        entry.target_status_error = error ? error :
            std::make_error_code(std::errc::no_such_file_or_directory);
        return entry;
    }

    entry.type_known = true;
    entry.is_directory = fs::is_directory(target_status);
    entry.is_regular_file = fs::is_regular_file(target_status);
    return entry;
}

class OutputFileMatcher {
public:
    explicit OutputFileMatcher(const Options& options) {
        if (!options.output_file) {
            return;
        }

        enabled_ = true;
        path_ = *options.output_file;
        std::error_code error;
        absolute_path_ = fs::absolute(path_, error);
        if (error) {
            absolute_path_ = path_;
        }
        absolute_path_ = absolute_path_.lexically_normal();
    }

    bool matches(const fs::path& candidate) const {
        if (!enabled_) {
            return false;
        }

        std::error_code error;
        if (fs::equivalent(candidate, path_, error) && !error) {
            return true;
        }

        error.clear();
        fs::path absolute_candidate = fs::absolute(candidate, error);
        if (error) {
            absolute_candidate = candidate;
        }
        return absolute_candidate.lexically_normal() == absolute_path_;
    }

private:
    bool enabled_ = false;
    fs::path path_;
    fs::path absolute_path_;
};

DirectoryListing read_directory(const fs::path& directory,
                                const Options& options,
                                const OutputFileMatcher& output_file) {
    DirectoryListing listing;
    std::error_code error;
    fs::directory_iterator iterator(directory, fs::directory_options::none,
                                    error);
    const fs::directory_iterator end;
    if (error) {
        listing.open_error = error;
        return listing;
    }

    while (iterator != end) {
        const fs::path entry_path = iterator->path();
        const std::string name = path_to_utf8(entry_path.filename());
        if (!output_file.matches(entry_path) &&
            (options.show_hidden || !is_hidden(entry_path, name)) &&
            !is_ignored(options, name)) {
            listing.entries.push_back(inspect_entry(*iterator));
        }

        iterator.increment(error);
        if (error) {
            listing.iteration_error = error;
            break;
        }
    }

    if (options.sort_entries) {
        std::stable_sort(listing.entries.begin(), listing.entries.end(),
                         [](const Entry& left, const Entry& right) {
                             if (left.is_directory != right.is_directory) {
                                 return left.is_directory;
                             }
                             return left.name < right.name;
                         });
    }
    return listing;
}

fs::path directory_identity(const fs::path& path, std::error_code& error) {
    fs::path canonical_path = fs::canonical(path, error);
    if (error) {
        return {};
    }
    return canonical_path.lexically_normal();
}

struct AncestorCheck {
    bool found = false;
    std::error_code error;
};

AncestorCheck find_equivalent_ancestor(const std::vector<fs::path>& ancestors,
                                       const fs::path& identity) {
    AncestorCheck check;
    for (const fs::path& ancestor : ancestors) {
        check.error.clear();
        check.found = fs::equivalent(ancestor, identity, check.error);
        if (check.error || check.found) {
            return check;
        }
    }
    return check;
}

class Renderer {
public:
    Renderer(const Options& options, std::ostream& output, TreeResult& result)
        : options_(options), output_(output), result_(result),
          output_file_(options) {}

    bool render(const fs::path& root) {
        std::vector<fs::path> ancestors;
        if (options_.follow_symlinks) {
            std::error_code error;
            fs::path identity = directory_identity(root, error);
            if (error) {
                set_root_open_error(root, error);
                return false;
            }
            ancestors.push_back(std::move(identity));
        }

        if (options_.files_only) {
            return render_files_only(root, ancestors);
        }
        return render_hierarchy(root, 0, "", ancestors);
    }

private:
    void set_root_open_error(const fs::path& root,
                             const std::error_code& error) {
        result_.status = root_error_status(error);
        result_.error = error;
        result_.error_path = root;
    }

    bool can_enumerate(std::size_t directory_depth) const noexcept {
        return !options_.max_depth || directory_depth < *options_.max_depth;
    }

    bool write_raw_line(const std::string& prefix,
                        const char* connector,
                        const std::string& label) {
        output_ << prefix << connector << label << '\n';
        return static_cast<bool>(output_);
    }

    bool write_entry_line(const std::string& prefix,
                          bool is_last,
                          const Entry& entry,
                          const std::string& display_name) {
        const std::string label = make_entry_label(entry, display_name);
        if (!write_raw_line(prefix, is_last ? "`-- " : "|-- ", label)) {
            return false;
        }
        ++result_.entries_written;
        return true;
    }

    bool write_marker_line(const std::string& prefix,
                           const std::string& marker) {
        ++result_.recoverable_errors;
        return write_raw_line(prefix, "`-- ", marker);
    }

    std::string make_entry_label(const Entry& entry,
                                 const std::string& display_name) {
        std::string label = display_name;
        if (entry.is_symlink) {
            label += " -> ";
            if (entry.read_symlink_error) {
                label += error_marker(entry.read_symlink_error);
                ++result_.recoverable_errors;
            } else {
                label += path_to_utf8(entry.symlink_target);
            }
        }

        if (entry.metadata_error) {
            label += " ";
            label += error_marker(entry.metadata_error);
            ++result_.recoverable_errors;
        } else if (entry.target_status_error) {
            label += " ";
            label += error_marker(entry.target_status_error);
            ++result_.recoverable_errors;
        }

        if (options_.show_size && entry.is_regular_file) {
            std::error_code error;
            const std::uintmax_t bytes = fs::file_size(entry.path, error);
            if (error) {
                label += " ";
                label += error_marker(error);
                ++result_.recoverable_errors;
            } else {
                label += " [";
                label += format_file_size(bytes);
                label += "]";
            }
        }
        return label;
    }

    bool render_hierarchy(const fs::path& directory,
                          std::size_t depth,
                          const std::string& prefix,
                          std::vector<fs::path>& ancestors) {
        if (!can_enumerate(depth)) {
            return true;
        }

        DirectoryListing listing = read_directory(directory, options_,
                                                  output_file_);
        if (listing.open_error) {
            if (depth == 0) {
                set_root_open_error(directory, listing.open_error);
                return false;
            }
            return write_marker_line(prefix,
                                     error_marker(listing.open_error));
        }

        std::vector<const Entry*> visible_entries;
        visible_entries.reserve(listing.entries.size());
        for (const Entry& entry : listing.entries) {
            // An entry whose type vanished between iteration and inspection is
            // retained as a diagnostic even for --dirs-only.
            if (options_.directories_only && entry.type_known &&
                !entry.is_directory) {
                continue;
            }
            visible_entries.push_back(&entry);
        }

        for (std::size_t index = 0; index < visible_entries.size(); ++index) {
            const Entry& entry = *visible_entries[index];
            const bool is_last = index + 1 == visible_entries.size() &&
                                 !listing.iteration_error;
            if (!write_entry_line(prefix, is_last, entry, entry.name)) {
                return false;
            }

            const std::size_t child_depth = depth + 1;
            const bool may_follow = !entry.is_symlink ||
                                    options_.follow_symlinks;
            if (!entry.is_directory || !may_follow ||
                !can_enumerate(child_depth)) {
                continue;
            }

            const std::string child_prefix = prefix +
                (is_last ? "    " : "|   ");
            if (options_.follow_symlinks) {
                std::error_code error;
                fs::path identity = directory_identity(entry.path, error);
                if (error) {
                    if (!write_marker_line(child_prefix,
                                           error_marker(error))) {
                        return false;
                    }
                    continue;
                }
                const AncestorCheck ancestor =
                    find_equivalent_ancestor(ancestors, identity);
                if (ancestor.error) {
                    if (!write_marker_line(child_prefix,
                                           error_marker(ancestor.error))) {
                        return false;
                    }
                    continue;
                }
                if (ancestor.found) {
                    if (!write_marker_line(child_prefix,
                                           "[cycle detected]")) {
                        return false;
                    }
                    continue;
                }

                ancestors.push_back(std::move(identity));
                const bool rendered = render_hierarchy(entry.path, child_depth,
                                                       child_prefix, ancestors);
                ancestors.pop_back();
                if (!rendered) {
                    return false;
                }
            } else if (!render_hierarchy(entry.path, child_depth, child_prefix,
                                        ancestors)) {
                return false;
            }
        }

        if (listing.iteration_error) {
            return write_marker_line(prefix,
                                     error_marker(listing.iteration_error));
        }
        return true;
    }

    bool render_files_only(const fs::path& root,
                           std::vector<fs::path>& ancestors) {
        std::vector<FlatItem> items;
        if (!collect_files(root, fs::path{}, 0, ancestors, items)) {
            return false;
        }

        if (options_.sort_entries) {
            std::stable_sort(items.begin(), items.end(),
                             [](const FlatItem& left, const FlatItem& right) {
                                 return left.display_name < right.display_name;
                             });
        }

        for (std::size_t index = 0; index < items.size(); ++index) {
            const bool is_last = index + 1 == items.size();
            const FlatItem& item = items[index];
            if (item.marker) {
                ++result_.recoverable_errors;
                if (!write_raw_line("", is_last ? "`-- " : "|-- ",
                                    item.display_name)) {
                    return false;
                }
            } else if (!write_entry_line("", is_last, item.entry,
                                         item.display_name)) {
                return false;
            }
        }
        return true;
    }

    bool collect_files(const fs::path& directory,
                       const fs::path& relative_directory,
                       std::size_t depth,
                       std::vector<fs::path>& ancestors,
                       std::vector<FlatItem>& items) {
        if (!can_enumerate(depth)) {
            return true;
        }

        DirectoryListing listing = read_directory(directory, options_,
                                                  output_file_);
        if (listing.open_error) {
            if (depth == 0) {
                set_root_open_error(directory, listing.open_error);
                return false;
            }
            add_flat_marker(relative_directory,
                            error_marker(listing.open_error), items);
            return true;
        }

        for (Entry& entry : listing.entries) {
            const fs::path relative_path =
                relative_directory / entry.path.filename();
            if (!entry.type_known) {
                FlatItem item;
                item.entry = std::move(entry);
                item.display_name = generic_path_to_utf8(relative_path);
                items.push_back(std::move(item));
                continue;
            }

            if (!entry.is_directory) {
                FlatItem item;
                item.entry = std::move(entry);
                item.display_name = generic_path_to_utf8(relative_path);
                items.push_back(std::move(item));
                continue;
            }

            const std::size_t child_depth = depth + 1;
            const bool may_follow = !entry.is_symlink ||
                                    options_.follow_symlinks;
            if (!may_follow || !can_enumerate(child_depth)) {
                continue;
            }

            if (options_.follow_symlinks) {
                std::error_code error;
                fs::path identity = directory_identity(entry.path, error);
                if (error) {
                    add_flat_marker(relative_path, error_marker(error), items);
                    continue;
                }
                const AncestorCheck ancestor =
                    find_equivalent_ancestor(ancestors, identity);
                if (ancestor.error) {
                    add_flat_marker(relative_path,
                                    error_marker(ancestor.error), items);
                    continue;
                }
                if (ancestor.found) {
                    add_flat_marker(relative_path, "[cycle detected]", items);
                    continue;
                }

                ancestors.push_back(std::move(identity));
                const bool collected = collect_files(entry.path, relative_path,
                                                     child_depth, ancestors,
                                                     items);
                ancestors.pop_back();
                if (!collected) {
                    return false;
                }
            } else if (!collect_files(entry.path, relative_path, child_depth,
                                     ancestors, items)) {
                return false;
            }
        }

        if (listing.iteration_error) {
            add_flat_marker(relative_directory,
                            error_marker(listing.iteration_error), items);
        }
        return true;
    }

    static void add_flat_marker(const fs::path& relative_directory,
                                const std::string& marker,
                                std::vector<FlatItem>& items) {
        FlatItem item;
        item.marker = true;
        const std::string directory =
            generic_path_to_utf8(relative_directory);
        item.display_name = directory.empty() ? marker :
            directory + "/" + marker;
        items.push_back(std::move(item));
    }

    const Options& options_;
    std::ostream& output_;
    TreeResult& result_;
    OutputFileMatcher output_file_;
};

TreeResult failure(TreeStatus status,
                   const fs::path& path,
                   const std::error_code& error) {
    TreeResult result;
    result.status = status;
    result.error = error;
    result.error_path = path;
    return result;
}

} // namespace

std::string format_file_size(std::uintmax_t bytes) {
    static const char* const units[] = {"B", "KB", "MB", "GB", "TB"};
    constexpr std::size_t unit_count = sizeof(units) / sizeof(units[0]);
    constexpr long double unit_base = 1024.0L;

    if (bytes < 1024) {
        return std::to_string(bytes) + " B";
    }

    long double value = static_cast<long double>(bytes);
    std::size_t unit = 0;
    while (value >= unit_base && unit + 1 < unit_count) {
        value /= unit_base;
        ++unit;
    }

    std::ostringstream stream;
    stream << std::fixed << std::setprecision(1)
           << static_cast<double>(value) << ' ' << units[unit];
    return stream.str();
}

TreeResult render_tree(const Options& options, std::ostream& output) noexcept {
    TreeResult result;
    try {
        if (options.directories_only && options.files_only) {
            return failure(TreeStatus::invalid_options, {},
                           std::make_error_code(std::errc::invalid_argument));
        }

        const fs::path root = options.root.empty() ? fs::path{"."} :
                                                    options.root;
        std::error_code error;
        const fs::file_status root_status = fs::status(root, error);
        if (error || root_status.type() == fs::file_type::not_found) {
            const std::error_code reported_error = error ? error :
                std::make_error_code(std::errc::no_such_file_or_directory);
            const TreeStatus status = root_error_status(reported_error);
            return failure(status, root, reported_error);
        }
        if (!fs::is_directory(root_status)) {
            return failure(TreeStatus::not_directory, root,
                           std::make_error_code(std::errc::not_a_directory));
        }

        fs::path displayed_root = root;
        if (options.absolute_root) {
            displayed_root = fs::absolute(root, error);
            if (error) {
                return failure(TreeStatus::filesystem_error, root, error);
            }
            displayed_root = displayed_root.lexically_normal();
        }

        std::string root_label = path_to_utf8(displayed_root);
        if (root_label.empty()) {
            root_label = ".";
        }
        output << root_label << '\n';
        if (!output) {
            return failure(TreeStatus::output_error, root,
                           std::make_error_code(std::errc::io_error));
        }

        Renderer renderer(options, output, result);
        if (!renderer.render(root)) {
            if (result.status != TreeStatus::success) {
                return result;
            }
            result.status = TreeStatus::output_error;
            result.error = std::make_error_code(std::errc::io_error);
            result.error_path = root;
        }
        return result;
    } catch (...) {
        result.status = output ? TreeStatus::filesystem_error :
                                 TreeStatus::output_error;
        result.error = std::make_error_code(std::errc::io_error);
        return result;
    }
}

} // namespace branchline
