#include "cz/modules.h"

#include <algorithm>
#include <cassert>
#include <map>
#include <memory>
#include <set>
#include <vector>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include "cz/cpp_names.h"
#include "cz/documentation.h"
#include "cz/errorhandler.h"
#include "cz/parser.h"
#include "cz/scanner.h"


namespace cz { namespace {


bool
is_identifier(const std::string& name)
{
    const auto is_letter = [](char c)
    {
        return ('a' <= c && c <= 'z') || ('A' <= c && c <= 'Z') || c == '_';
    };
    const auto is_letter_or_number = [&](char c)
    {
        return is_letter(c) || ('0' <= c && c <= '9');
    };
    return name.empty() == false
        && is_letter(name[0])
        && std::all_of(name.begin(), name.end(), is_letter_or_number);
}


std::string
to_lower(std::string str)
{
    for(char& c: str)
    {
        if('A' <= c && c <= 'Z')
        {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return str;
}


struct IgnoreErrors : ErrorHandler
{
    void on_errors(const Offset&, const std::vector<std::string>&) override {}
    void on_warnings(const Offset&, const std::vector<std::string>&) override {}
    void on_notes(const Offset&, const std::vector<std::string>&) override {}
};


struct Loader
{
    std::filesystem::path std_dir;
    const FileReader& read_file;
    ErrorHandler* error_handler;

    const ImportSearch& search;

    /// A folder that names of modules are relative to
    struct Root
    {
        std::filesystem::path folder;
        bool is_library;
        bool is_standard;
        std::string library;
    };
    std::vector<Root> roots = {}; // the first is for the program

    LoadResult result = {};

    enum class Status { loading, loaded };
    std::map<std::string, Status> status_from_path = {};

    // from the name in C++ in lower case, since file systems may ignore the case
    std::map<std::string, std::string> path_from_name = {};

    std::map<std::string, std::shared_ptr<const Module>> module_from_name = {};

    static std::string
    make_key(const std::string& name)
    {
        return to_lower(cpp_module_name(name));
    }

    void
    add_root(const std::filesystem::path& folder, bool is_library, std::string library = "")
    {
        const auto normalize = [](const std::filesystem::path& path)
        {
            auto normal = path.lexically_normal();
            if(normal.has_filename() == false && normal.has_relative_path()) { normal = normal.parent_path(); } // it ended with a /
            return normal.empty() ? "." : normal;
        };
        auto normal = normalize(folder);
        // it is the same library when someone works on it
        const auto is_standard = normal == normalize(std_dir);
        if(is_standard) { library = standard_library_name; }
        const auto is_known = std::any_of(roots.begin(), roots.end(), [&normal](const Root& x) { return x.folder == normal; });
        if(is_known == false) { roots.emplace_back(Root{std::move(normal), is_library, is_standard, std::move(library)}); }
    }

    static bool
    is_in(const std::filesystem::path& path, const std::filesystem::path& folder)
    {
        const auto relative = path.lexically_relative(folder);
        return relative.empty() == false && *relative.begin() != "..";
    }

    /// The closest one, or the first if it isn't in any of them
    const Root&
    find_root(const std::filesystem::path& path) const
    {
        const Root* ret = nullptr;
        for(const auto& x: roots)
        {
            if(is_in(path, x.folder) && (ret == nullptr || is_in(x.folder, ret->folder))) { ret = &x; }
        }
        return ret != nullptr ? *ret : roots.front();
    }

    std::string
    find_name(const std::filesystem::path& path) const
    {
        const auto& root = find_root(path);
        const auto name = path.lexically_relative(root.folder).replace_extension().generic_string();
        return root.library.empty() ? name : root.library + "/" + name;
    }

    /// Returns false and reports a error if there already is a module with the name
    bool
    check_name(const std::filesystem::path& path, const Offset& offset)
    {
        const auto name = find_name(path);
        const auto found = path_from_name.find(make_key(name));
        if(found == path_from_name.end()) { return true; }
        const auto key = path.generic_string();
        const auto is_same = to_lower(find_name(found->second)) == to_lower(name);
        report_error(offset, is_same
            ? fmt::format("There are two modules named '{}': {} and {}", name, found->second, key)
            : fmt::format("{} and {} would have the same name in the generated C++", found->second, key));
        return false;
    }

    void
    load(const std::filesystem::path& path, std::string content)
    {
        const auto key = path.generic_string();
        const auto name = find_name(path);
        status_from_path[key] = Status::loading;
        path_from_name[make_key(name)] = key;

        const auto source = std::make_shared<Source>(key, std::move(content));
        auto scanned = scan_tokens(source, error_handler);
        auto parsed = parse_module(name, std::move(scanned.tokens), error_handler, std::move(scanned.error_list));
        result.syntax_errors += scanned.errors + parsed.errors;
        result.errors += scanned.errors + parsed.errors;

        const auto& root = find_root(path);
        parsed.module->is_in_library = root.is_library;
        parsed.module->is_standard = root.is_standard;
        parsed.module->library = root.library;

        load_imports(path, parsed.module.get());
        load_embedded(path, *parsed.module);

        status_from_path[key] = Status::loaded;
        module_from_name[name] = parsed.module;
        result.program.modules.emplace_back(std::move(parsed.module));
    }

    /// A file that is missing is reported by the checker, so what uses it is what fails if errors are allowed
    void
    load_embedded(const std::filesystem::path& path, const Module& module) const
    {
        for(std::size_t index = 0; index < module.embedded.size(); index += 1)
        {
            auto& file = *module.embedded[index];
            file.module_name = module.name;
            file.path = find_embedded_path(path, file.name);
            const auto end = module.embedded.begin() + static_cast<std::ptrdiff_t>(index);
            const auto same = std::find_if(module.embedded.begin(), end, [&file](const auto& x) { return x->path == file.path; });
            if(same != end)
            {
                file.id = (*same)->id;
                file.content = (*same)->content;
                continue;
            }
            file.id = index + 1;
            if(auto content = read_file(file.path)) { file.content = std::make_shared<const std::string>(std::move(*content)); }
        }
    }

    void
    load_imports(const std::filesystem::path& path, Module* module)
    {
        for(auto& import: module->imports)
        {
            import.is_failed = import.is_failed || load_import(path, &import) == false;
            const auto found = import.all && import.names.empty() && import.is_failed == false ? module_from_name.find(import.module_name) : module_from_name.end();
            if(found == module_from_name.end()) { continue; }
            for(const auto& name: find_exported_names(*found->second))
            {
                import.names.emplace_back(ImportedName{{}, name, import.all->offset, import.all->name.empty() ? name : import.all->name + "." + name, import.all->offset});
            }
        }
    }

    /// returns false if the module can't be used
    bool
    load_import(const std::filesystem::path& importing_path, ImportDeclaration* import)
    {
        if(import->written_name.empty() == false) { return true; }
        import->written_name = import->module_name;
        const auto& written = import->written_name;

        const auto places = import->is_for_templates
            // a t-string always uses the one from the standard library
            ? std::vector{FoundImport{std_dir / (written.substr(standard_library_name.size() + 1) + ".cz"), {}, ""}}
            : find_import_places(importing_path, written, import->is_file, std_dir, search);
        for(const auto& place: places)
        {
            if(place.root.empty() == false) { add_root(place.root, true, place.library); }
            const auto path = place.path.lexically_normal();
            const auto key = path.generic_string();
            if(const auto found = status_from_path.find(key); found != status_from_path.end())
            {
                if(found->second == Status::loading)
                {
                    report_error(import->module_offset, fmt::format("Importing '{}' creates a cycle", written));
                    return false;
                }
                import->module_name = find_name(path);
                return true;
            }

            auto content = read_file(path);
            if(content.has_value())
            {
                if(check_name(path, import->module_offset) == false) { return false; }
                import->module_name = find_name(path);
                load(path, std::move(*content));
                return true;
            }
        }

        report_error(import->module_offset, fmt::format
        (
            "Unable to find {}{}", import->is_file ? fmt::format("the file \"{}\"", written) : fmt::format("module '{}'", written),
            import->is_for_templates ? ", t-strings need it" : find_similar(importing_path, find_import_filename(written, import->is_file))
        ));
        return false;
    }

    /// Files with the correct name in the wrong folder
    std::string
    find_similar(const std::filesystem::path& importing_path, const std::string& filename) const
    {
        if(search.list_project == nullptr) { return ""; }
        constexpr std::size_t max_count = 4;
        std::vector<std::string> names;
        for(const auto& path: search.list_project(importing_path))
        {
            const auto is_similar = path != importing_path && path.filename() == std::filesystem::path{filename}.filename();
            if(is_similar && names.size() < max_count) { names.emplace_back(find_import_name(importing_path, path)); }
        }
        return names.empty() ? "" : fmt::format(", it could be {}", fmt::join(names, " or "));
    }

    /// Load a file that nothing has to import
    void
    load_file(const ProgramFile& file)
    {
        const auto path = file.path.lexically_normal();
        const auto key = path.generic_string();
        if(status_from_path.contains(key)) { return; }
        if(check_name(path, {std::make_shared<Source>(key, file.source), 0})) { load(path, file.source); }
    }

    std::shared_ptr<Module>
    find_module(const std::filesystem::path& path) const
    {
        const auto key = path.lexically_normal().generic_string();
        const auto found = std::find_if(result.program.modules.begin(), result.program.modules.end(), [&key](const auto& x) { return x->source->filename == key; });
        return found != result.program.modules.end() ? *found : nullptr;
    }

    /// The last step, when the files are loaded
    void
    finish(const std::set<const Module*>& files, ProgramKind kind)
    {
        auto& program = result.program;
        program.is_tests = kind == ProgramKind::tests;
        program.needs_main = kind == ProgramKind::main;
        program.root = roots.front().folder;

        const auto is_included = [&](const Module& module)
        {
            return files.contains(&module) || (module.is_standard == false && module.is_in_library == false);
        };
        std::set<const Module*> examples_modules;
        if(kind == ProgramKind::tests || kind == ProgramKind::examples)
        {
            const auto modules = program.modules;
            for(const auto& module: modules)
            {
                const auto is_wanted = kind == ProgramKind::tests ? is_included(*module) : files.contains(module.get());
                auto examples = is_wanted ? make_example_module(*module) : nullptr;
                if(examples == nullptr) { continue; }
                load_imports(module->source->filename, examples.get());
                load_embedded(module->source->filename, *examples);
                examples_modules.insert(examples.get());
                program.modules.emplace_back(std::move(examples));
            }
        }
        for(const auto& module: program.modules)
        {
            if(is_included(*module) == false && examples_modules.contains(module.get()) == false) { std::erase_if(module->functions, [](const FunctionDeclaration& x) { return x.test_name.has_value(); }); }
        }
    }

    void
    report_error(const Offset& where, const std::string& message)
    {
        result.errors += 1;
        error_handler->on_error(where, message);
    }
};


}}


namespace cz
{


std::string
find_import_filename(const std::string& written, bool is_file)
{
    return is_file && written.ends_with(".cz") ? written : written + ".cz";
}


std::string
find_import_name(const std::filesystem::path& importing_file, const std::filesystem::path& file)
{
    const auto folder = importing_file.parent_path();
    const auto path = file.lexically_relative(folder.empty() ? "." : folder);
    auto name = path;
    name.replace_extension();
    const auto is_regular = std::all_of(name.begin(), name.end(), [](const std::filesystem::path& x) { return is_identifier(x.string()); });
    if(is_regular) { return name.generic_string(); }
    // the extension is needed for a file like a.cz.cz
    const auto& written = name.extension() == ".cz" ? path : name;
    return fmt::format("\"{}{}\"", *path.begin() == ".." ? "" : "./", written.generic_string());
}


std::string
find_import_name(const Module& importing, const Module& module, const std::function<bool(const std::filesystem::path&)>& is_file)
{
    const auto importing_path = std::filesystem::path{importing.source->filename};
    if(module.library.empty() || module.library == importing.library) { return find_import_name(importing_path, std::filesystem::path{module.source->filename}); }
    // a file next to it is found first
    const auto name = module.short_name();
    return is_file(importing_path.parent_path() / (name + ".cz")) ? module.name : name;
}


std::vector<FoundImport>
find_import_places(const std::filesystem::path& importing_file, const std::string& written, bool is_file, const std::filesystem::path& std_dir, const ImportSearch& search)
{
    const auto filename = find_import_filename(written, is_file);
    std::vector<FoundImport> ret = {{importing_file.parent_path() / filename, {}, ""}};
    if(is_file) { return ret; }
    const auto standard = std::string{standard_library_name} + "/";
    if(written.starts_with(standard)) { ret.emplace_back(FoundImport{std_dir / filename.substr(standard.size()), {}, ""}); }
    if(search.find_in_library != nullptr)
    {
        if(auto found = search.find_in_library(importing_file, written)) { ret.emplace_back(std::move(*found)); }
    }
    ret.emplace_back(FoundImport{std_dir / filename, {}, ""});
    return ret;
}


LoadResult
load_program
(
    const std::filesystem::path& main_path,
    std::string main_source,
    const std::filesystem::path& std_dir,
    const FileReader& read_file,
    ErrorHandler* error_handler,
    ProgramKind kind,
    const ImportSearch& search
)
{
    auto loader = Loader{std_dir, read_file, error_handler, search};
    loader.add_root(main_path.lexically_normal().parent_path(), false);
    loader.add_root(std_dir, false);
    loader.load(main_path.lexically_normal(), std::move(main_source));
    const auto module = loader.result.program.modules.back();
    loader.result.program.main_module = module;
    loader.finish({module.get()}, kind);
    return std::move(loader.result);
}


LoadResult
load_project
(
    const std::vector<ProgramFile>& files,
    const std::vector<ProgramFile>& library_files,
    const std::filesystem::path& std_dir,
    const FileReader& read_file,
    ErrorHandler* error_handler,
    ProgramKind kind
)
{
    const auto is_in_library = [&library_files](const std::filesystem::path& path)
    {
        return std::any_of(library_files.begin(), library_files.end(), [&path](const ProgramFile& x) { return x.path.lexically_normal() == path; });
    };
    const auto search = ImportSearch
    {
        [&](const std::filesystem::path& importing, const std::string& name) -> std::optional<FoundImport>
        {
            const auto find = [&](const ProgramFile& file, const std::string& path_in_library) -> std::optional<FoundImport>
            {
                const auto path = (file.root / (path_in_library + ".cz")).lexically_normal();
                return file.path.lexically_normal() == path ? std::optional{FoundImport{path, file.root, file.library}} : std::nullopt;
            };
            for(const auto* list: {&files, &library_files})
            {
                for(const auto& file: *list)
                {
                    const auto has_library = file.library.empty() == false && name.starts_with(file.library + "/");
                    if(auto ret = has_library ? find(file, name.substr(file.library.size() + 1)) : std::nullopt) { return ret; }
                }
            }
            for(const auto& file: library_files)
            {
                // files in the same library have to be relative there too, or it couldn't be compiled without this program
                const auto is_same = is_in_library(importing) && Loader::is_in(importing, file.root.lexically_normal());
                if(auto ret = is_same ? std::nullopt : find(file, name)) { return ret; }
            }
            return std::nullopt;
        },
        [&](const std::filesystem::path& importing)
        {
            std::vector<std::filesystem::path> ret;
            for(const auto& file: is_in_library(importing) ? library_files : files) { ret.emplace_back(file.path.lexically_normal()); }
            return ret;
        }
    };
    auto loader = Loader{std_dir, read_file, error_handler, search};
    for(const auto& file: files) { loader.add_root(file.root, false, file.library); }
    for(const auto& file: library_files) { loader.add_root(file.root, true, file.library); }
    loader.add_root(std_dir, false);
    for(const auto* list: {&files, &library_files})
    {
        for(const auto& file: *list) { loader.load_file(file); }
    }

    auto& main_module = loader.result.program.main_module;
    std::set<const Module*> modules;
    for(const auto& file: files)
    {
        const auto module = loader.find_module(file.path);
        if(module == nullptr) { continue; } // there is a error
        modules.insert(module.get());
        const auto main = std::find_if(module->functions.begin(), module->functions.end(), [](const FunctionDeclaration& x) { return x.name == "main"; });
        if(main == module->functions.end() || kind == ProgramKind::library) { continue; }
        if(main_module == nullptr) { main_module = module; }
        else if(kind == ProgramKind::main) { loader.report_error(main->offset, fmt::format("There already is a 'main' function in {}", main_module->source->filename)); }
    }
    loader.finish(modules, kind);
    return std::move(loader.result);
}


bool
can_continue(const LoadResult& loaded, AllowedErrors allowed)
{
    switch(allowed)
    {
    case AllowedErrors::none: return loaded.errors == 0;
    case AllowedErrors::non_syntax: return loaded.syntax_errors == 0;
    case AllowedErrors::all: return true;
    default: assert(false); return false;
    }
}


void
load_not_imported
(
    Program* program,
    const std::filesystem::path& main_path,
    const std::filesystem::path& std_dir,
    const FileReader& read_file,
    const FileLister& list_files,
    bool include_sub_folders
)
{
    IgnoreErrors ignore_errors;
    const ImportSearch search;
    auto loader = Loader{std_dir, read_file, &ignore_errors, search};
    loader.add_root(program->root, false, program->main_module != nullptr ? program->main_module->library : "");
    loader.add_root(std_dir, false);
    for(const auto& module: program->modules)
    {
        loader.status_from_path[module->source->filename] = Loader::Status::loaded;
        loader.path_from_name[Loader::make_key(module->name)] = module->source->filename;
        loader.module_from_name[module->name] = module;
    }

    const auto load_file = [&](const std::filesystem::path& path)
    {
        const auto is_known = loader.status_from_path.contains(path.generic_string())
            || loader.path_from_name.contains(Loader::make_key(loader.find_name(path)));
        auto content = is_known ? std::nullopt : read_file(path);
        if(content.has_value() == false)
        {
            return;
        }

        // a file with errors, or that imports one, shouldn't affect the other files
        const auto status_from_path = loader.status_from_path;
        const auto path_from_name = loader.path_from_name;
        loader.result = {};
        loader.load(path, std::move(*content));
        if(loader.result.errors > 0)
        {
            loader.status_from_path = status_from_path;
            loader.path_from_name = path_from_name;
            return;
        }

        for(auto& module: loader.result.program.modules)
        {
            program->not_imported.emplace_back(std::move(module));
        }
    };

    const auto folders = {main_path.lexically_normal().parent_path(), std_dir.lexically_normal()};
    for(const auto& folder: folders)
    {
        for(const auto& file: list_files(folder, false))
        {
            load_file(file.lexically_normal());
        }
    }

    if(include_sub_folders == false)
    {
        return;
    }

    for(const auto& folder: folders)
    {
        for(const auto& file: list_files(folder, true)) { load_file(file.lexically_normal()); }
    }
}


}
