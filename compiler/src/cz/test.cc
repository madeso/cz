#include "cz/test.h"

#include <fmt/format.h>

#include "cz/modules.h"


void
CollectErrors::on_errors(const cz::Offset& offset, const std::vector<std::string>& messages)
{
    for(const auto& message: messages)
    {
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
check_files(const Files& files)
{
    CollectErrors errors;
    const auto read_file = [&files](const std::filesystem::path& path) -> std::optional<std::string>
    {
        const auto found = files.find(path.generic_string());
        return found != files.end() ? std::optional{found->second} : std::nullopt;
    };

    CheckOutput ret;
    auto loaded = cz::load_program("main.cz", files.at("main.cz"), "std", read_file, &errors);
    ret.program = std::move(loaded.program);
    if(loaded.errors == 0)
    {
        ret.checked = cz::check_program(ret.program, &errors);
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
