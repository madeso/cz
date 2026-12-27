#include "cz/workspace.h"

#include <algorithm>
#include <set>

#include <fmt/format.h>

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
    open.insert_or_assign(file, std::move(source));
    forget(file);
}


void
Workspace::set_closed(const std::string& file)
{
    open.erase(file);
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
Workspace::forget_saved()
{
    analyzed.clear();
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
        const auto name = normalize_path(path);
        const auto found = changed.find(name);
        return found != changed.end() ? std::optional{found->second} : read(name);
    };
    auto source = read_changed(file);
    return source ? analyze(file, std::move(*source), std_dir, read_changed) : nullptr;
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
    std::set<std::string> files;
    for(const auto& [file, source]: open) { files.insert(file); }
    for(const auto& folder: folders)
    {
        for(const auto& file: list_files(folder, true))
        {
            if(files.size() < max_files) { files.insert(normalize_path(file)); }
        }
    }
    std::vector<const Analysis*> ret;
    for(const auto& file: files)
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
        for(const auto& [name, x]: main->files) { known.insert(x.module->name); }
    }
    for(const auto& folder: {std::filesystem::path{file}.parent_path(), std_dir})
    {
        for(const auto& path: list_files(folder, false))
        {
            const auto name = normalize_path(path);
            const auto module = path.stem().string();
            const auto* analysis = name != file && is_name(module) ? find(name) : nullptr;
            // it can't be imported if it uses this file
            if(analysis != nullptr && analysis->files.contains(file) == false && known.insert(module).second) { ret.emplace_back(analysis); }
        }
    }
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
add_import(const Analysis& analysis, const std::string& module, const std::string& name)
{
    const auto& main = analysis.main();
    const auto& source = main.source->source;
    const auto insert = [&](std::size_t offset, std::string text) { return TextEdit{{analysis.main_file, {offset, offset}}, std::move(text)}; };
    std::size_t after = 0;
    for(const auto& import: main.module->imports)
    {
        if(import.is_for_templates || import.names.empty()) { continue; }
        const auto& last = import.names.back().offset;
        if(import.module_name == module && import.is_export == false) { return insert(last.end, ", " + name); }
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
