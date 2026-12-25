#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <vector>

#include <fmt/format.h>

#include "exit_codes/exit_codes.h"

#include "cz/ast.h"
#include "cz/checker.h"
#include "cz/cpp_generator.h"
#include "cz/file.h"
#include "cz/modules.h"
#include "cz/parser.h"
#include "cz/printhandler.h"
#include "cz/scanner.h"


namespace
{


struct PrintErrors : cz::PrintHandler
{
    void
    on_line(std::string_view line) override
    {
        std::cerr << line << "\n";
    }
};


enum class Mode
{
    generate, print_tokens, print_ast
};

struct Arguments
{
    Mode mode = Mode::generate;
    std::filesystem::path std_dir = CZ_STD_DIR;
    std::optional<std::filesystem::path> output_dir;
    std::filesystem::path file;
};


void
print_usage(std::ostream& stream)
{
    stream
        << "Usage: cz_compiler [flags] file.cz\n"
        << "\n"
        << "Generates a .hpp and a .cpp for the file and each module it imports.\n"
        << "\n"
        << "FLAGS:\n"
        << "  -o dir     write the generated files to this folder instead of printing them\n"
        << "  --std dir  folder with the standard modules\n"
        << "  -t         only print the tokens in the file\n"
        << "  -a         only print the syntax tree of the file\n"
        << "  -h         print this help\n"
        ;
}


/// prints a error and returns nullopt if the arguments are invalid
std::optional<Arguments>
parse_arguments(const std::vector<std::string>& args)
{
    const auto fail = [](const std::string& message) -> std::optional<Arguments>
    {
        std::cerr << "ERROR: " << message << "\n\n";
        print_usage(std::cerr);
        return std::nullopt;
    };

    Arguments ret;
    for(std::size_t index = 0; index < args.size(); index += 1)
    {
        const auto& arg = args[index];
        if(arg == "-o" || arg == "--std")
        {
            index += 1;
            if(index >= args.size())
            {
                return fail(fmt::format("missing folder after {}", arg));
            }
            if(arg == "-o") { ret.output_dir = args[index]; }
            else { ret.std_dir = args[index]; }
        }
        else if(arg == "-t") { ret.mode = Mode::print_tokens; }
        else if(arg == "-a") { ret.mode = Mode::print_ast; }
        else if(arg.starts_with("-")) { return fail(fmt::format("unknown flag {}", arg)); }
        else if(ret.file.empty() == false) { return fail("only one file can be compiled at a time"); }
        else { ret.file = arg; }
    }

    if(ret.file.empty())
    {
        return fail("no input file");
    }
    return ret;
}


int
print_tokens(const std::shared_ptr<cz::Source>& source, cz::ErrorHandler* errors)
{
    const auto scanned = cz::scan_tokens(source, errors);
    for(const auto& token: scanned.tokens)
    {
        std::cout << token.to_debug_string() << "\n";
    }
    return scanned.errors == 0 ? exit_codes::no_error : exit_codes::bad_input;
}


int
print_ast(const std::string& name, const std::shared_ptr<cz::Source>& source, cz::ErrorHandler* errors)
{
    auto scanned = cz::scan_tokens(source, errors);
    const auto parsed = cz::parse_module(name, std::move(scanned.tokens), errors);
    if(scanned.errors > 0 || parsed.errors > 0)
    {
        return exit_codes::bad_input;
    }
    std::cout << cz::print_ast(*parsed.module) << "\n";
    return exit_codes::no_error;
}


int
write_files(const std::filesystem::path& dir, const std::vector<cz::GeneratedFile>& files)
{
    std::error_code error;
    std::filesystem::create_directories(dir, error);
    if(error)
    {
        std::cerr << "ERROR: unable to create " << dir.string() << ": " << error.message() << "\n";
        return exit_codes::cant_create_output;
    }

    for(const auto& file: files)
    {
        const auto path = dir / file.name;
        if(cz::write_file_if_different(path, file.content) == cz::WriteResult::failed)
        {
            std::cerr << "ERROR: unable to write " << path.string() << "\n";
            return exit_codes::cant_create_output;
        }
    }
    return exit_codes::no_error;
}


int
run(const Arguments& arguments)
{
    auto content = cz::read_file(arguments.file);
    if(content.has_value() == false)
    {
        std::cerr << "ERROR: unable to read " << arguments.file.string() << "\n";
        return exit_codes::missing_input;
    }

    PrintErrors errors;

    if(arguments.mode != Mode::generate)
    {
        const auto source = std::make_shared<cz::Source>(arguments.file.generic_string(), std::move(*content));
        return arguments.mode == Mode::print_tokens
            ? print_tokens(source, &errors)
            : print_ast(arguments.file.stem().string(), source, &errors);
    }

    const auto loaded = cz::load_program
    (
        std::filesystem::absolute(arguments.file), std::move(*content),
        std::filesystem::absolute(arguments.std_dir), cz::read_file, &errors
    );
    if(loaded.errors > 0)
    {
        return exit_codes::bad_input;
    }

    const auto checked = cz::check_program(loaded.program, &errors);
    if(checked.errors > 0)
    {
        return exit_codes::bad_input;
    }

    const auto files = cz::generate_cpp(checked);
    if(arguments.output_dir)
    {
        return write_files(*arguments.output_dir, files);
    }

    for(const auto& file: files)
    {
        std::cout << "// ---- " << file.name << "\n" << file.content << "\n";
    }
    return exit_codes::no_error;
}


}


int
main(int argc, char** argv)
{
    const auto args = std::vector<std::string>(argv + 1, argv + argc);
    if(args.size() == 1 && (args[0] == "-h" || args[0] == "--help"))
    {
        print_usage(std::cout);
        return exit_codes::no_error;
    }

    const auto arguments = parse_arguments(args);
    if(arguments.has_value() == false)
    {
        return exit_codes::incorrect_usage;
    }
    return run(*arguments);
}
