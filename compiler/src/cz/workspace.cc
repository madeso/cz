#include "cz/workspace.h"

#include <algorithm>
#include <regex>
#include <set>

#include <fmt/format.h>

#include "cz/cpp_names.h"
#include "cz/scanner.h"


namespace cz { namespace {


/// There is no reason to have more than this open as a single project, and everything needs to be checked to find all names
constexpr std::size_t max_files = 2000;


/// Something is only reported as unused if there are no other errors, so those can't be compared
bool
is_error(const Diagnostic& x)
{
    return x.is_error && x.message.ends_with("is never used") == false && x.message.ends_with("is assigned but never read") == false;
}


struct AddedFolder
{
    std::filesystem::path folder;
    std::string library; // empty for a program
};


/// The folder in a cz_add_executable or cz_add_library that the files in another folder belong to. Only folders without variables are known.
std::optional<AddedFolder>
find_added_folder(const std::string& cmake, const std::filesystem::path& cmake_folder, const std::filesystem::path& folder)
{
    static const auto comment = std::regex{"#[^\\n]*"};
    static const auto call = std::regex{"cz_add_(executable|library)\\s*\\(\\s*([^\\s()]+)(?:\\s+\"?([^\\s()\"]+))?([^()]*)"};
    static const auto import_name = std::regex{"(?:^|\\s)IMPORT_NAME\\s+\"?([A-Za-z0-9_]+)"};
    const auto code = std::regex_replace(cmake, comment, "");
    std::optional<AddedFolder> ret;
    for(auto found = std::sregex_iterator{code.begin(), code.end(), call}; found != std::sregex_iterator{}; ++found)
    {
        const auto argument = (*found)[3].str();
        const auto is_option = argument == "DOC_DIR" || argument == "LIBRARIES" || argument == "ALLOW_ERRORS" || argument == "DANGLING" || argument == "IMPORT_NAME";
        if(argument.find('$') != std::string::npos) { continue; }
        std::string library;
        if((*found)[1] == "library")
        {
            const auto options = argument + (*found)[4].str();
            std::smatch name;
            library = std::regex_search(options, name, import_name) ? name[1].str() : cpp_module_name((*found)[2].str());
        }
        auto added = argument.empty() || is_option ? cmake_folder : (cmake_folder / argument).lexically_normal();
        if(added.has_filename() == false) { added = added.parent_path(); }
        const auto relative = folder.lexically_relative(added);
        const auto is_in = relative.empty() == false && *relative.begin() != "..";
        // the one that is closest
        if(is_in && (ret.has_value() == false || added.native().size() > ret->folder.native().size())) { ret = AddedFolder{std::move(added), std::move(library)}; }
    }
    return ret;
}


}}


namespace cz
{


std::string
apply_edits(const std::string& file, const std::string& source, const std::vector<TextEdit>& edits)
{
    std::vector<const TextEdit*> sorted;
    for(const auto& x: edits)
    {
        if(x.where.file == file) { sorted.emplace_back(&x); }
    }
    std::stable_sort(sorted.begin(), sorted.end(), [](const TextEdit* lhs, const TextEdit* rhs) { return lhs->where.range.start < rhs->where.range.start; });

    std::string ret;
    std::size_t done = 0;
    for(const auto* x: sorted)
    {
        const auto start = std::clamp(x->where.range.start, done, source.size());
        ret += source.substr(done, start - done) + x->text;
        done = std::clamp(x->where.range.end, start, source.size());
    }
    return ret + source.substr(done);
}


void
Workspace::set_open(const std::string& file, std::string source)
{
    if(is_open(file) == false) { forget_files(); }
    open.insert_or_assign(file, std::move(source));
    forget(file);
}


void
Workspace::set_closed(const std::string& file)
{
    open.erase(file);
    forget_files();
    forget(file);
}


void
Workspace::forget(const std::string& file)
{
    std::erase_if(analyzed, [&file](const auto& x)
    {
        // a file that is missing could be the one that a import needs
        const auto& modules = x.second->program().modules;
        const auto is_missing = std::any_of(modules.begin(), modules.end(), [](const auto& module)
        {
            return std::any_of(module->imports.begin(), module->imports.end(), [](const ImportDeclaration& import) { return import.is_failed; });
        });
        return is_missing || x.second->files.contains(file);
    });
}


bool
Workspace::is_open(const std::string& file) const
{
    return open.contains(file);
}


void
Workspace::forget_files()
{
    all_files = std::nullopt;
    projects.clear();
    library_names.clear();
}


void
Workspace::forget_saved()
{
    analyzed.clear();
    forget_files();
}


void
Workspace::forget_embedded(const std::filesystem::path& file)
{
    std::erase_if(analyzed, [&file](const auto& x)
    {
        const auto& files = x.second->embedded_files;
        return std::any_of(files.begin(), files.end(), [&file](const auto& embedded) { return embedded.second->path == file; });
    });
}


const std::vector<std::string>&
Workspace::list_all() const
{
    if(all_files) { return *all_files; }
    std::set<std::string> files;
    for(const auto& [file, source]: open) { files.insert(file); }
    for(const auto& folder: folders)
    {
        for(const auto& file: list_files(folder, true))
        {
            if(files.size() < max_files) { files.insert(normalize_path(file)); }
        }
    }
    all_files = std::vector<std::string>{files.begin(), files.end()};
    return *all_files;
}


std::vector<std::filesystem::path>
Workspace::find_by_distance(const std::string& file) const
{
    const auto from = std::filesystem::path{file}.parent_path();
    std::vector<std::pair<std::ptrdiff_t, std::filesystem::path>> sorted;
    for(const auto& x: list_all())
    {
        if(x == file) { continue; }
        // the number of folders to go through
        const auto path = std::filesystem::path{x};
        const auto relative = path.parent_path().lexically_relative(from);
        sorted.emplace_back(relative.empty() ? max_files : relative == "." ? 0 : std::distance(relative.begin(), relative.end()), path);
    }
    std::stable_sort(sorted.begin(), sorted.end(), [](const auto& lhs, const auto& rhs) { return lhs.first < rhs.first; });
    std::vector<std::filesystem::path> ret;
    for(auto& x: sorted) { ret.emplace_back(std::move(x.second)); }
    return ret;
}


std::filesystem::path
Workspace::find_project(const std::string& file) const
{
    const auto start = std::filesystem::path{file}.parent_path();
    if(const auto known = projects.find(start); known != projects.end()) { return known->second; }
    std::optional<std::filesystem::path> ret;
    for(auto folder = start; ; folder = folder.parent_path())
    {
        const auto name = normalize_path(folder);
        const auto is_in_workspace = std::any_of(folders.begin(), folders.end(), [&name](const std::string& x) { return (name + "/").starts_with(x.ends_with('/') ? x : x + "/"); });
        if(is_in_workspace == false || folder == folder.parent_path()) { break; }
        if(const auto cmake = read_saved(folder / "CMakeLists.txt"))
        {
            const auto added = find_added_folder(*cmake, folder, start);
            if(added)
            {
                ret = added->folder;
                library_names.insert_or_assign(added->folder, added->library);
            }
            else if(ret.has_value() == false) { ret = folder; }
            break;
        }
        if(ret.has_value() == false && read(normalize_path(folder / "main.cz"))) { ret = folder; }
    }
    return projects.insert({start, ret.value_or(start)}).first->second;
}


ImportSearch
Workspace::make_search() const
{
    return
    {
        [this](const std::filesystem::path& importing, const std::string& name) -> std::optional<FoundImport>
        {
            const auto file = normalize_path(importing);
            const auto end = "/" + name.substr(name.rfind('/') == std::string::npos ? 0 : name.rfind('/') + 1) + ".cz";
            std::optional<FoundImport> with_same_path;
            for(const auto& path: find_by_distance(file))
            {
                if(normalize_path(path).ends_with(end) == false || is_in_standard(path)) { continue; }
                const auto project = find_project(normalize_path(path));
                const auto library = find_library_name(project);
                const auto is_file = [&](const std::string& path_in_library) { return normalize_path(project / (path_in_library + ".cz")) == normalize_path(path); };
                const auto found = FoundImport{path, project, library};
                if(name.starts_with(library + "/") && is_file(name.substr(library.size() + 1))) { return found; }
                // what is in the same project has to be relative to the file
                if(with_same_path.has_value() == false && project != find_project(file) && is_file(name)) { with_same_path = found; }
            }
            return with_same_path;
        },
        [this](const std::filesystem::path& importing)
        {
            const auto file = normalize_path(importing);
            const auto project = find_project(file);
            auto ret = find_by_distance(file);
            std::erase_if(ret, [&](const std::filesystem::path& x) { return find_project(normalize_path(x)) != project; });
            return ret;
        }
    };
}


std::optional<std::string>
Workspace::find_module(const std::string& file, const std::string& module, bool is_file) const
{
    for(const auto& place: find_import_places(file, module, is_file, std_dir, make_search()))
    {
        const auto path = normalize_path(place.path);
        if(read(path)) { return path; }
    }
    return std::nullopt;
}


std::string
Workspace::find_library_name(const std::filesystem::path& project) const
{
    // the folder is the best guess for a project without cmake
    const auto found = library_names.find(project);
    return found != library_names.end() && found->second.empty() == false ? found->second : cpp_module_name(project.filename().string());
}


bool
Workspace::is_in_standard(const std::filesystem::path& file) const
{
    return (normalize_path(file)).starts_with(normalize_path(std_dir) + "/");
}


std::string
Workspace::find_import_name(const Analysis& importing, const std::string& other) const
{
    const auto has_file = [this](const std::filesystem::path& path) { return read(normalize_path(path)).has_value(); };
    if(is_in_standard(other) && is_in_standard(importing.main_file) == false)
    {
        const auto name = std::filesystem::path{normalize_path(other)}.lexically_relative(normalize_path(std_dir)).replace_extension().generic_string();
        const auto is_hidden = has_file(std::filesystem::path{importing.main_file}.parent_path() / (name + ".cz"));
        return is_hidden ? std::string{standard_library_name} + "/" + name : name;
    }
    const auto found = importing.files.find(other);
    if(found != importing.files.end()) { return cz::find_import_name(*importing.main().module, *found->second.module, has_file); }
    return cz::find_import_name(importing.main_file, std::filesystem::path{other});
}


std::optional<std::string>
Workspace::read(const std::string& file) const
{
    const auto found = open.find(file);
    return found != open.end() ? std::optional{found->second} : read_saved(file);
}


std::unique_ptr<Analysis>
Workspace::analyze_changed(const std::string& file, const std::map<std::string, std::string>& changed) const
{
    const auto read_changed = [&](const std::filesystem::path& path)
    {
        // only code can be open, and the names of other files could have characters that aren't possible in a regular string
        if(path.extension() != ".cz") { return read_saved(path); }
        const auto name = normalize_path(path);
        const auto found = changed.find(name);
        return found != changed.end() ? std::optional{found->second} : read(name);
    };
    auto source = read_changed(file);
    return source ? analyze(file, std::move(*source), std_dir, read_changed, make_search()) : nullptr;
}


const Analysis*
Workspace::find(const std::string& file)
{
    const auto found = analyzed.find(file);
    if(found != analyzed.end()) { return found->second.get(); }
    auto analysis = analyze_changed(file, {});
    return analysis != nullptr ? analyzed.insert({file, std::move(analysis)}).first->second.get() : nullptr;
}


std::vector<const Analysis*>
Workspace::find_all()
{
    std::vector<const Analysis*> ret;
    for(const auto& file: list_all())
    {
        if(const auto* analysis = find(file)) { ret.emplace_back(analysis); }
    }
    return ret;
}


std::vector<const Analysis*>
Workspace::find_importable(const std::string& file)
{
    std::vector<const Analysis*> ret;
    const auto* main = find(file);
    std::set<std::string> known;
    if(main != nullptr)
    {
        for(const auto& [name, x]: main->files) { known.insert(find_import_name(*main, name)); }
    }
    const auto add = [&](const std::filesystem::path& path)
    {
        const auto name = normalize_path(path);
        const auto* analysis = name != file && main != nullptr ? find(name) : nullptr;
        // it can't be imported if it uses this file
        if(analysis != nullptr && analysis->files.contains(file) == false && known.insert(find_import_name(*main, name)).second) { ret.emplace_back(analysis); }
    };
    for(const auto& path: list_files(std::filesystem::path{file}.parent_path(), false)) { add(path); }
    const auto project = find_project(file);
    for(const auto& path: find_by_distance(file))
    {
        // a file in another project could be imported if it is a library, but there is no way to know that
        if(find_project(normalize_path(path)) == project) { add(path); }
    }
    for(const auto& path: list_files(std_dir, false)) { add(path); }
    return ret;
}


NameGraph
Workspace::find_graph()
{
    NameGraph ret;
    for(const auto* analysis: find_all()) { ret.add(analysis->graph); }
    return ret;
}


bool
Workspace::is_standard(const std::string& file) const
{
    // it is possible to work on the standard library too
    const auto std_folder = normalize_path(std_dir);
    const auto is_open = std::any_of(folders.begin(), folders.end(), [&std_folder](const std::string& x) { return (std_folder + "/").starts_with(x.ends_with('/') ? x : x + "/"); });
    return is_open == false && normalize_path(std::filesystem::path{file}.parent_path()) == std_folder;
}


std::optional<Diagnostic>
Workspace::find_new_error(const std::vector<TextEdit>& edits)
{
    std::map<std::string, std::string> changed;
    for(const auto& x: edits)
    {
        const auto source = changed.contains(x.where.file) ? std::nullopt : read(x.where.file);
        if(source) { changed.insert({x.where.file, apply_edits(x.where.file, *source, edits)}); }
    }

    for(const auto* before: find_all())
    {
        const auto is_affected = std::any_of(changed.begin(), changed.end(), [before](const auto& x) { return before->files.contains(x.first); });
        const auto after = is_affected ? analyze_changed(before->main_file, changed) : nullptr;
        if(after == nullptr) { continue; }
        const auto old_count = std::count_if(before->diagnostics.begin(), before->diagnostics.end(), is_error);
        const auto new_count = std::count_if(after->diagnostics.begin(), after->diagnostics.end(), is_error);
        if(new_count <= old_count) { continue; }
        std::multiset<std::string> known;
        for(const auto& x: before->diagnostics) { known.insert(x.message); }
        for(const auto& x: after->diagnostics)
        {
            const auto found = known.find(x.message);
            if(found != known.end()) { known.erase(found); }
            else if(is_error(x)) { return x; }
        }
        return *std::find_if(after->diagnostics.begin(), after->diagnostics.end(), is_error);
    }
    return std::nullopt;
}


std::variant<std::string, std::vector<TextEdit>>
Workspace::rename(const std::string& file, std::size_t offset, const std::string& new_name)
{
    const auto* analysis = find(file);
    const auto* token = analysis != nullptr ? analysis->main().find_name(offset) : nullptr;
    if(token == nullptr) { return "There is no name here"; }
    const auto place = Place{file, token->offset.start};
    const auto old_name = std::string{token->lexeme};
    if(analysis->imported_files.contains(place)) { return "A module has the same name as its file, rename the file instead"; }

    const auto graph = find_graph();
    const auto places = graph.find_same(place);
    if(places.empty()) { return fmt::format("It isn't known what '{}' is", old_name); }
    for(const auto& x: places)
    {
        if(is_standard(x.file)) { return fmt::format("'{}' is in the standard library, so it can't be changed", old_name); }
    }

    const auto is_macro = old_name.starts_with('@');
    const auto name = is_macro && new_name.starts_with('@') ? new_name.substr(1) : new_name;
    if(is_name(name) == false || is_keyword(name) || name == "_" || name == this_name || name.starts_with("cz_") || find_builtin_type(name))
    {
        return fmt::format("'{}' can't be used as a name", new_name);
    }
    if(old_name == (is_macro ? "@" + name : name)) { return std::vector<TextEdit>{}; }

    std::vector<TextEdit> edits;
    for(const auto& x: places)
    {
        edits.emplace_back(TextEdit{{x.file, {x.offset, x.offset + old_name.size()}}, is_macro ? "@" + name : name});
        const auto source = read(x.file);
        if(source.has_value() == false || source->substr(x.offset, old_name.size()) != old_name) { return fmt::format("'{}' has changed", x.file); }
    }
    if(const auto error = find_new_error(edits))
    {
        return fmt::format("'{}' can't be used here: {}", new_name, error->message);
    }
    return edits;
}


TextEdit
add_import(const Analysis& analysis, const std::string& other, const std::string& module, const std::string& name)
{
    const auto& main = analysis.main();
    const auto& source = main.source->source;
    const auto insert = [&](std::size_t offset, std::string text) { return TextEdit{{analysis.main_file, {offset, offset}}, std::move(text)}; };
    std::size_t after = 0;
    for(const auto& import: main.module->imports)
    {
        if(import.is_for_templates || (import.names.empty() && import.all.has_value() == false)) { continue; }
        const auto& last = import.all ? import.all->name_offset : import.names.back().local_offset;
        const auto file = analysis.imported_files.find(Place{analysis.main_file, import.module_offset.start});
        if(file != analysis.imported_files.end() && file->second == other && import.is_export == false && import.all.has_value() == false) { return insert(last.end, ", " + name); }
        const auto end = source.find(';', last.end);
        after = std::max(after, end != std::string::npos ? end + 1 : 0);
    }
    const auto text = fmt::format("from {} import {};", module, name);
    if(after > 0) { return insert(after, "\n" + text); }

    // before everything else, but after the documentation of the module
    const auto& tokens = main.tokens;
    const auto* const literal = std::get_if<bool>(&tokens[0].literal);
    if(tokens[0].type == TokenType::DOC_START && literal != nullptr && *literal)
    {
        const auto end = std::find_if(tokens.begin(), tokens.end(), [](const Token& x) { return x.type == TokenType::DOC_END; });
        if(end != tokens.end()) { return insert(end->offset.end, "\n\n" + text); }
    }
    return insert(0, text + "\n\n");
}


}
