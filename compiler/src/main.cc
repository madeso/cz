#include <algorithm>
#include <filesystem>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <fmt/format.h>

#include "exit_codes/exit_codes.h"

#include "cz/ast.h"
#include "cz/checker.h"
#include "cz/cpp_generator.h"
#include "cz/documentation.h"
#include "cz/file.h"
#include "cz/markdown.h"
#include "cz/modules.h"
#include "cz/parser.h"
#include "cz/printhandler.h"
#include "cz/scanner.h"
#include "cz/test_runner.h"


namespace
{


struct PrintErrors : cz::PrintHandler
{
    bool is_allowed = false;

    void
    on_errors(const cz::Offset& offset, const std::vector<std::string>& messages) override
    {
        if(is_allowed == false)
        {
            PrintHandler::on_errors(offset, messages);
            return;
        }

        // build systems look for errors in the output, and would stop even if the exit code is ok
        std::vector<std::string> warnings;
        for(const auto& message: messages)
        {
            warnings.emplace_back("(allowed error) " + message);
        }
        PrintHandler::on_warnings(offset, warnings);
    }

    void
    on_line(std::string_view line) override
    {
        std::cerr << line << "\n";
    }
};


/// Saves everything, since it isn't known if the errors are allowed until everything is parsed
struct SavedErrors : cz::ErrorHandler
{
    std::vector<std::function<void(cz::ErrorHandler*)>> saved;

    void
    on_errors(const cz::Offset& offset, const std::vector<std::string>& messages) override
    {
        saved.emplace_back([=](cz::ErrorHandler* to) { to->on_errors(offset, messages); });
    }

    void
    on_warnings(const cz::Offset& offset, const std::vector<std::string>& messages) override
    {
        saved.emplace_back([=](cz::ErrorHandler* to) { to->on_warnings(offset, messages); });
    }

    void
    on_notes(const cz::Offset& offset, const std::vector<std::string>& messages) override
    {
        saved.emplace_back([=](cz::ErrorHandler* to) { to->on_notes(offset, messages); });
    }
};


enum class Mode
{
    generate, generate_examples, generate_tests, generate_documentation, print_tokens, print_ast
};

struct Arguments
{
    Mode mode = Mode::generate;
    std::filesystem::path std_dir = CZ_STD_DIR;
    std::optional<std::filesystem::path> output_dir;
    std::vector<std::string> modules = {}; // that the build system expects, or empty if it can be any
    cz::SuggestionOptions suggestions;
    cz::AllowedErrors allowed_errors = cz::AllowedErrors::none;
    cz::DanglingPointers dangling = cz::DanglingPointers::stop;
    cz::MarkdownFormat documentation_format = cz::MarkdownFormat::plain;
    std::string documentation_title = "Modules";
    std::vector<std::filesystem::path> files; // only one, except for documentation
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
        << "  --examples generate a program that runs the examples in the documentation of the file\n"
        << "  --tests    generate a program that runs each #test in the file and in what it imports, except for the standard library\n"
        << "  --doc dir  write a markdown page with the documentation of each file to this folder, any number of files can be used\n"
        << "  -h         print this help\n"
        << "\n"
        << "  --allow-errors none|non-syntax|all\n"
        << "             generate the program even if there are errors, it stops if it reaches code with a error\n"
        << "               none        never (default)\n"
        << "               non-syntax  only if everything can be parsed, for example with type errors\n"
        << "               all         also if there are syntax errors, the compiler guesses where the broken code ends\n"
        << "\n"
        << "  --dangling stop|ignore\n"
        << "             what happens if a T* is used after what it points to is freed\n"
        << "               stop        stop the program and print where it was used (default)\n"
        << "               ignore      nothing is checked, this is faster but anything could happen like in C++\n"
        << "\n"
        << "  --modules a,b,c\n"
        << "             only for -o: files are written for exactly these modules, for build systems that need to know them before. The ones that\n"
        << "             aren't used are empty, and it is a error if one is missing\n"
        << "\n"
        << "  --doc-format plain|hugo\n"
        << "               plain       only markdown (default)\n"
        << "               hugo        with front matter and shortcodes, for a site made with hugo\n"
        << "\n"
        << "  --doc-title title\n"
        << "             the title of the page with links to all modules\n"
        << "\n"
        << "SUGGESTIONS for unnamed calls, .(a, b) and .name(a, b). Use --no-suggest-... to turn off:\n"
        << "  --suggest-impure        functions that can't be called from a func, and what to change to make it possible (default on)\n"
        << "  --suggest-not-imported  functions that need to be imported, also from files that the program doesn't use (default on)\n"
        << "  --suggest-sub-folders   also search in sub folders for functions that need to be imported (default off)\n"
        << "  --suggest-pipeline      use the next step in a pipeline to only find functions that return the correct type (default on)\n"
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
        if(arg == "-o" || arg == "--std" || arg == "--doc")
        {
            index += 1;
            if(index >= args.size())
            {
                return fail(fmt::format("missing folder after {}", arg));
            }
            if(arg == "--doc") { ret.mode = Mode::generate_documentation; }
            if(arg != "--std") { ret.output_dir = args[index]; }
            else { ret.std_dir = args[index]; }
        }
        else if(arg == "--allow-errors")
        {
            index += 1;
            const auto value = index < args.size() ? args[index] : "";
            if(value == "none") { ret.allowed_errors = cz::AllowedErrors::none; }
            else if(value == "non-syntax") { ret.allowed_errors = cz::AllowedErrors::non_syntax; }
            else if(value == "all") { ret.allowed_errors = cz::AllowedErrors::all; }
            else { return fail("--allow-errors needs to be followed by none, non-syntax or all"); }
        }
        else if(arg == "--dangling")
        {
            index += 1;
            const auto value = index < args.size() ? args[index] : "";
            if(value == "stop") { ret.dangling = cz::DanglingPointers::stop; }
            else if(value == "ignore") { ret.dangling = cz::DanglingPointers::ignore; }
            else { return fail("--dangling needs to be followed by stop or ignore"); }
        }
        else if(arg == "--doc-format")
        {
            index += 1;
            const auto value = index < args.size() ? args[index] : "";
            if(value == "plain") { ret.documentation_format = cz::MarkdownFormat::plain; }
            else if(value == "hugo") { ret.documentation_format = cz::MarkdownFormat::hugo; }
            else { return fail("--doc-format needs to be followed by plain or hugo"); }
        }
        else if(arg == "--modules")
        {
            index += 1;
            if(index >= args.size()) { return fail("missing names after --modules"); }
            auto names = std::stringstream{args[index]};
            for(std::string name; std::getline(names, name, ',');) { ret.modules.emplace_back(name); }
        }
        else if(arg == "--doc-title")
        {
            index += 1;
            if(index >= args.size()) { return fail("missing title after --doc-title"); }
            ret.documentation_title = args[index];
        }
        else if(arg == "--suggest-impure") { ret.suggestions.impure = true; }
        else if(arg == "--no-suggest-impure") { ret.suggestions.impure = false; }
        else if(arg == "--suggest-not-imported") { ret.suggestions.not_imported = true; }
        else if(arg == "--no-suggest-not-imported") { ret.suggestions.not_imported = false; }
        else if(arg == "--suggest-sub-folders") { ret.suggestions.sub_folders = true; }
        else if(arg == "--no-suggest-sub-folders") { ret.suggestions.sub_folders = false; }
        else if(arg == "--suggest-pipeline") { ret.suggestions.narrow_pipelines = true; }
        else if(arg == "--no-suggest-pipeline") { ret.suggestions.narrow_pipelines = false; }
        else if(arg == "--examples") { ret.mode = Mode::generate_examples; }
        else if(arg == "--tests") { ret.mode = Mode::generate_tests; }
        else if(arg == "-t") { ret.mode = Mode::print_tokens; }
        else if(arg == "-a") { ret.mode = Mode::print_ast; }
        else if(arg.starts_with("-")) { return fail(fmt::format("unknown flag {}", arg)); }
        else { ret.files.emplace_back(arg); }
    }

    if(ret.files.empty())
    {
        return fail("no input file");
    }
    if(ret.files.size() > 1 && ret.mode != Mode::generate_documentation)
    {
        return fail("only one file can be compiled at a time");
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


/// A build system needs to know the files before they are generated. Modules that aren't used get empty files, and the ones that are missing are errors.
bool
add_expected_files(const std::vector<std::string>& modules, std::vector<cz::GeneratedFile>* files)
{
    const auto is_generated = [files](const std::string& name) { return std::any_of(files->begin(), files->end(), [&name](const auto& x) { return x.name == name; }); };
    std::vector<std::string> missing;
    for(const auto& file: *files)
    {
        if(file.name == cz::test_runner_name) { continue; } // the build system knows about it from --tests
        const auto name = std::filesystem::path{file.name}.stem().string();
        const auto is_known = std::find(modules.begin(), modules.end(), name) != modules.end() || std::find(missing.begin(), missing.end(), name) != missing.end();
        if(is_known == false) { missing.emplace_back(name); }
    }
    for(const auto& name: missing) { std::cerr << "ERROR: the module '" << name << "' is imported but isn't in --modules, with cz_add_executable it needs to be added after MODULES\n"; }

    for(const auto& module: modules)
    {
        for(const auto* extension: {".hpp", ".cpp"})
        {
            if(is_generated(module + extension) == false) { files->emplace_back(cz::GeneratedFile{module + extension, "// this module isn't used\n"}); }
        }
    }
    return missing.empty();
}


/// The examples need to compile, but they are only run by the program from --examples
int
write_documentation(const Arguments& arguments)
{
    PrintErrors errors;
    const auto std_dir = std::filesystem::absolute(arguments.std_dir);
    std::vector<std::unique_ptr<cz::Program>> programs;
    std::vector<cz::DocumentedModule> modules;
    auto error_count = 0;
    for(const auto& file: arguments.files)
    {
        auto content = cz::read_file(file);
        if(content.has_value() == false)
        {
            std::cerr << "ERROR: unable to read " << file.string() << "\n";
            return exit_codes::missing_input;
        }
        auto loaded = cz::load_program(std::filesystem::absolute(file), std::move(*content), std_dir, cz::read_file, &errors, cz::ProgramKind::examples);
        error_count += loaded.errors;
        if(loaded.errors > 0) { continue; }

        const auto name = file.stem().string();
        programs.emplace_back(std::make_unique<cz::Program>(std::move(loaded.program)));
        const auto& program = *programs.back();
        const auto module = std::find_if(program.modules.begin(), program.modules.end(), [&name](const auto& x) { return x->name == name; });
        const auto has_examples = *module != program.modules.back();
        // without examples it doesn't have to be a complete program
        error_count += has_examples ? cz::check_program(program, &errors, arguments.suggestions).errors : cz::check_documentation(program, &errors);
        modules.emplace_back(cz::DocumentedModule{&program, module->get()});
    }
    if(error_count > 0)
    {
        return exit_codes::bad_input;
    }
    return write_files(*arguments.output_dir, cz::generate_markdown(modules, arguments.documentation_title, arguments.documentation_format));
}


int
run(const Arguments& arguments)
{
    if(arguments.mode == Mode::generate_documentation)
    {
        return write_documentation(arguments);
    }

    const auto& input = arguments.files.front();
    auto content = cz::read_file(input);
    if(content.has_value() == false)
    {
        std::cerr << "ERROR: unable to read " << input.string() << "\n";
        return exit_codes::missing_input;
    }

    PrintErrors errors;

    if(arguments.mode == Mode::print_tokens || arguments.mode == Mode::print_ast)
    {
        const auto source = std::make_shared<cz::Source>(input.generic_string(), std::move(*content));
        return arguments.mode == Mode::print_tokens
            ? print_tokens(source, &errors)
            : print_ast(input.stem().string(), source, &errors);
    }

    const auto main_file = std::filesystem::absolute(input);
    const auto std_dir = std::filesystem::absolute(arguments.std_dir);
    const auto kind = arguments.mode == Mode::generate_examples ? cz::ProgramKind::examples : arguments.mode == Mode::generate_tests ? cz::ProgramKind::tests : cz::ProgramKind::main;
    SavedErrors load_errors;
    auto loaded = cz::load_program(main_file, std::move(*content), std_dir, cz::read_file, &load_errors, kind);
    const auto can_continue = cz::can_continue(loaded, arguments.allowed_errors);
    errors.is_allowed = can_continue && arguments.allowed_errors != cz::AllowedErrors::none;
    for(const auto& replay: load_errors.saved)
    {
        replay(&errors);
    }
    if(can_continue == false)
    {
        return exit_codes::bad_input;
    }

    if(arguments.mode == Mode::generate_examples && loaded.program.modules.back()->name == input.stem().string())
    {
        std::cerr << "ERROR: there are no examples in " << input.string() << "\n";
        return exit_codes::bad_input;
    }

    const auto has_tests = std::any_of(loaded.program.modules.begin(), loaded.program.modules.end(), [](const auto& module)
    {
        return std::any_of(module->functions.begin(), module->functions.end(), [](const auto& function) { return function.test_name.has_value(); });
    });
    if(arguments.mode == Mode::generate_tests && has_tests == false)
    {
        std::cerr << "ERROR: there are no tests in " << input.string() << " or in what it imports\n";
        return exit_codes::bad_input;
    }

    const auto has_unnamed_calls = std::any_of(loaded.program.modules.begin(), loaded.program.modules.end(), [](const auto& module)
    {
        return module->has_unnamed_calls;
    });
    if(has_unnamed_calls && arguments.suggestions.not_imported)
    {
        cz::load_not_imported
        (
            &loaded.program, main_file, std_dir, cz::read_file, cz::list_cz_files, arguments.suggestions.sub_folders
        );
    }

    const auto checked = cz::check_program(loaded.program, &errors, arguments.suggestions);
    const auto error_count = loaded.errors + checked.errors;
    if(error_count > 0 && errors.is_allowed == false)
    {
        return exit_codes::bad_input;
    }
    if(error_count > 0)
    {
        std::cerr << "WARNING: " << error_count << " error(s) were allowed, the program stops if it reaches code that doesn't work\n";
    }

    auto files = cz::generate_cpp(checked, arguments.dangling);
    if(arguments.modules.empty() == false && add_expected_files(arguments.modules, &files) == false)
    {
        return exit_codes::incorrect_usage;
    }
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
