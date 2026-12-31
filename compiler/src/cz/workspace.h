#pragma once

// All files that a editor works with, and changes to them

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "cz/analysis.h"
#include "cz/modules.h"


namespace cz
{

/// Replace some of the code in a file
struct TextEdit
{
    PlaceRange where;
    std::string text;
};

/// Returns the new source. Edits in other files are ignored, and none of them can overlap.
std::string
apply_edits(const std::string& file, const std::string& source, const std::vector<TextEdit>& edits);

struct Workspace
{
    std::filesystem::path std_dir;
    FileReader read_saved; // from disk
    FileLister list_files;
    std::vector<std::string> folders; // that are open in the editor

    /// The content could be different from what is saved
    void
    set_open(const std::string& file, std::string source);

    void
    set_closed(const std::string& file);

    bool
    is_open(const std::string& file) const;

    /// Files could have been changed, added or removed on the disk
    void
    forget_saved();

    /// A file that isn't code has changed, that a #embed might use
    void
    forget_embedded(const std::filesystem::path& file);

    std::optional<std::string>
    read(const std::string& file) const;

    /// Null if there is no such file. What is returned can be used until a file is changed.
    const Analysis*
    find(const std::string& file);

    /// The file with a different content, without changing anything in the workspace
    std::unique_ptr<Analysis>
    analyze_changed(const std::string& file, const std::map<std::string, std::string>& changed) const;

    /// Every file in the folders, and the ones that are open
    std::vector<const Analysis*>
    find_all();

    /// The other files in the folders and the ones that are open, with the ones that are closest to the file first.
    std::vector<std::filesystem::path>
    find_by_distance(const std::string& file) const;

    /// The folder with everything in the same project. That is the one in a cz_add_executable or cz_add_library in the closest CMakeLists.txt. If
    /// that isn't known then it is the closest with a main.cz or CMakeLists.txt, or the folder with the file if there is none.
    std::filesystem::path
    find_project(const std::string& file) const;

    /// What the project is called in a import. It could be a program, and then nothing should use it.
    std::string
    find_library_name(const std::filesystem::path& project) const;

    /// How to find what is imported by a file
    ImportSearch
    make_search() const;

    /// The file for a module that is imported by a file, where `is_file` is if it is written as a string
    std::optional<std::string>
    find_module(const std::string& file, const std::string& module, bool is_file) const;

    /// What to write after `from` to import another file
    std::string
    find_import_name(const Analysis& importing, const std::string& other) const;

    /// The files that could be imported by a file, without the ones that already are
    std::vector<const Analysis*>
    find_importable(const std::string& file);

    /// From all files
    NameGraph
    find_graph();

    bool
    is_standard(const std::string& file) const;

    /// The first error that the edits lead to, or nullopt if there are no new ones.
    std::optional<Diagnostic>
    find_new_error(const std::vector<TextEdit>& edits);

    /// Why it isn't possible, or what to change
    std::variant<std::string, std::vector<TextEdit>>
    rename(const std::string& file, std::size_t offset, const std::string& new_name);

private:
    /// Also when it is open in the editor
    bool
    is_in_standard(const std::filesystem::path& file) const;

    std::map<std::string, std::string> open;
    std::map<std::string, std::unique_ptr<Analysis>> analyzed;
    mutable std::map<std::filesystem::path, std::filesystem::path> projects; // from the folder with a file
    mutable std::map<std::filesystem::path, std::string> library_names; // from the folder with a project, only the ones that are known
    mutable std::optional<std::vector<std::string>> all_files; // null if it isn't known

    const std::vector<std::string>&
    list_all() const;

    void
    forget_files();

    void
    forget(const std::string& file);
};

/// Make a name in another file available in the file, with a import after the others or in one that already is there. The name can't be imported
/// already. The module is what to write after `from`.
TextEdit
add_import(const Analysis& analysis, const std::string& other, const std::string& module, const std::string& name);

}
