#include "cz/test.h"

#include <fmt/format.h>

#include "cz/modules.h"


void
CollectErrors::on_errors(const cz::Offset& offset, const std::vector<std::string>& messages)
{
    for(const auto& message: messages)
    {
        const auto is_variable = message.starts_with("The variable '") || message.starts_with("The parameter '") || message.starts_with("The captured variable '");
        if(is_variable && (message.ends_with(" is never used") || message.ends_with(" is assigned but never read")))
        {
            warnings.emplace_back(fmt::format("{} error: {}", cz::location_to_string(offset), message));
            continue;
        }
        errors.emplace_back(fmt::format("{} {}", cz::location_to_string(offset), message));
    }
}


void
CollectErrors::on_warnings(const cz::Offset& offset, const std::vector<std::string>& messages)
{
    for(const auto& message: messages)
    {
        warnings.emplace_back(fmt::format("{} {}", cz::location_to_string(offset), message));
    }
}


void
CollectErrors::on_notes(const cz::Offset& offset, const std::vector<std::string>& messages)
{
    for(const auto& message: messages)
    {
        errors.emplace_back(fmt::format("{} note: {}", cz::location_to_string(offset), message));
    }
}


CheckOutput
check_files(const Files& files, const cz::SuggestionOptions& options, cz::AllowedErrors allowed, cz::ProgramKind kind)
{
    CollectErrors errors;
    const auto read_file = [&files](const std::filesystem::path& path) -> std::optional<std::string>
    {
        const auto found = files.find(path.generic_string());
        return found != files.end() ? std::optional{found->second} : std::nullopt;
    };

    CheckOutput ret;
    auto loaded = cz::load_program("main.cz", files.at("main.cz"), "std", read_file, &errors, kind);
    ret.program = std::move(loaded.program);
    if(cz::can_continue(loaded, allowed))
    {
        if(options.not_imported)
        {
            const auto list_files = [&files](const std::filesystem::path& folder, bool include_sub_folders)
            {
                std::vector<std::filesystem::path> paths;
                for(const auto& [name, content]: files)
                {
                    const auto is_in_folder = std::filesystem::path{name}.parent_path() == folder;
                    const auto is_in_sub_folder = folder.empty() || name.starts_with(folder.generic_string() + "/");
                    if(is_in_folder || (include_sub_folders && is_in_sub_folder))
                    {
                        paths.emplace_back(name);
                    }
                }
                return paths;
            };
            cz::load_not_imported(&ret.program, "main.cz", "std", read_file, list_files, options.sub_folders);
        }
        ret.checked = cz::check_program(ret.program, &errors, options);
    }
    ret.errors = std::move(errors.errors);
    ret.warnings = std::move(errors.warnings);
    return ret;
}


std::vector<std::string>
check_errors(const std::string& source)
{
    return check_files
    ({
        {"main.cz", source},
        {"std/io.cz", "[cpp(code: \"std::cout << message;\")] export proc print(message: string);"}
    }).errors;
}


std::vector<std::string>
check_body(const std::string& body)
{
    return check_errors("proc main() {\n" + body + "\n}");
}
