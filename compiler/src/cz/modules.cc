#include "cz/modules.h"

#include <algorithm>
#include <cassert>
#include <map>
#include <vector>

#include <fmt/format.h>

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

    LoadResult result;

    enum class Status { loading, loaded };
    std::map<std::string, Status> status_from_path;

    // lower case, since file systems may ignore the case
    std::map<std::string, std::string> path_from_name;

    void
    load(const std::filesystem::path& path, std::string content)
    {
        const auto key = path.generic_string();
        const auto name = path.stem().string();
        status_from_path[key] = Status::loading;
        path_from_name[to_lower(name)] = key;

        const auto source = std::make_shared<Source>(key, std::move(content));
        auto scanned = scan_tokens(source, error_handler);
        auto parsed = parse_module(name, std::move(scanned.tokens), error_handler, std::move(scanned.error_list));
        result.syntax_errors += scanned.errors + parsed.errors;
        result.errors += scanned.errors + parsed.errors;

        if(is_identifier(name) == false)
        {
            report_error({source, 0}, fmt::format("The filename '{}' can't be used as a module name", name));
        }

        load_imports(path, parsed.module.get());

        status_from_path[key] = Status::loaded;
        result.program.modules.emplace_back(std::move(parsed.module));
    }

    void
    load_imports(const std::filesystem::path& path, Module* module)
    {
        for(auto& import: module->imports)
        {
            import.is_failed = load_import(path, import) == false;
        }
    }

    /// returns false if the module can't be used
    bool
    load_import(const std::filesystem::path& importing_path, const ImportDeclaration& import)
    {
        const auto filename = import.module_name + ".cz";
        const std::vector<std::filesystem::path> paths =
        {
            (importing_path.parent_path() / filename).lexically_normal(),
            (std_dir / filename).lexically_normal()
        };

        for(const auto& path: paths)
        {
            if(import.is_for_templates && path != paths.back())
            {
                // it always is the one from the standard library
                continue;
            }
            const auto key = path.generic_string();
            if(const auto found = status_from_path.find(key); found != status_from_path.end())
            {
                if(found->second == Status::loading)
                {
                    report_error(import.module_offset, fmt::format("Importing '{}' creates a cycle", import.module_name));
                    return false;
                }
                return true;
            }

            auto content = read_file(path);
            if(content.has_value())
            {
                if(const auto found = path_from_name.find(to_lower(import.module_name)); found != path_from_name.end())
                {
                    report_error
                    (
                        import.module_offset,
                        fmt::format("There are two modules named '{}': {} and {}", import.module_name, found->second, key)
                    );
                    return false;
                }

                load(path, std::move(*content));
                return true;
            }
        }

        report_error(import.module_offset, fmt::format("Unable to find module '{}'{}", import.module_name, import.is_for_templates ? ", t-strings need it" : ""));
        return false;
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


LoadResult
load_program
(
    const std::filesystem::path& main_path,
    std::string main_source,
    const std::filesystem::path& std_dir,
    const FileReader& read_file,
    ErrorHandler* error_handler,
    ProgramKind kind
)
{
    auto loader = Loader{std_dir, read_file, error_handler, {}, {}, {}};
    loader.load(main_path.lexically_normal(), std::move(main_source));
    auto& program = loader.result.program;
    program.is_tests = kind == ProgramKind::tests;
    for(const auto& module: program.modules)
    {
        const auto is_std = module != program.modules.back() && std::filesystem::path{module->source->filename}.parent_path() == std_dir.lexically_normal();
        if(is_std) { std::erase_if(module->functions, [](const FunctionDeclaration& x) { return x.test_name.has_value(); }); }
    }
    if(kind == ProgramKind::examples)
    {
        if(auto module = make_example_module(*loader.result.program.modules.back()))
        {
            loader.load_imports(main_path.lexically_normal(), module.get());
            loader.result.program.modules.emplace_back(std::move(module));
        }
    }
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
    auto loader = Loader{std_dir, read_file, &ignore_errors, {}, {}, {}};
    for(const auto& module: program->modules)
    {
        loader.status_from_path[module->source->filename] = Loader::Status::loaded;
        loader.path_from_name[to_lower(module->name)] = module->source->filename;
    }

    const auto load_file = [&](const std::filesystem::path& path)
    {
        const auto is_known = loader.status_from_path.contains(path.generic_string())
            || loader.path_from_name.contains(to_lower(path.stem().string()));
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

    // after all files that can be imported, since those are preferred if the names are the same
    for(const auto& folder: folders)
    {
        const auto first_new = program->not_imported.size();
        for(const auto& file: list_files(folder, true))
        {
            const auto path = file.lexically_normal();
            if(std::find(folders.begin(), folders.end(), path.parent_path()) == folders.end())
            {
                load_file(path);
            }
        }

        for(std::size_t index = first_new; index < program->not_imported.size(); index += 1)
        {
            auto& module = *program->not_imported[index];
            const auto path = std::filesystem::path{module.source->filename};
            module.sub_folder_path = path.lexically_relative(folder.empty() ? "." : folder).generic_string();
        }
    }
}


}
