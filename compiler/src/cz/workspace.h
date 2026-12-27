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
    std::map<std::string, std::string> open;
    std::map<std::string, std::unique_ptr<Analysis>> analyzed;

    void
    forget(const std::string& file);
};

/// Make a name available in the file, with a import after the others or in one that already is there. The name can't be imported already.
TextEdit
add_import(const Analysis& analysis, const std::string& module, const std::string& name);

}
