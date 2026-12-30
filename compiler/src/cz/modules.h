#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "cz/program.h"


namespace cz
{

struct ErrorHandler;

/// returns nullopt if the file doesn't exist
using FileReader = std::function<std::optional<std::string>(const std::filesystem::path&)>;

/// Errors that don't stop the program from being generated. The program stops if it reaches something with a error.
enum class AllowedErrors
{
    none,
    non_syntax, // everything can be parsed
    all // also when some of the code was skipped, since it couldn't be parsed
};

enum class ProgramKind
{
    main, examples, tests
};

struct LoadResult
{
    int errors = 0;
    int syntax_errors = 0; // also included in errors
    Program program;
};

/// Parse a file and everything it imports, directly or not.
/// Imports are searched for next to the importing file and then in std_dir.
/// `main_source` is the content of main_path.
/// With `ProgramKind::examples` the last module is instead one that runs the examples in the documentation of the main file. If there
/// are no examples then the program is the same as for `main`.
/// With `ProgramKind::tests` it is a program that runs all tests. The ones in the standard library are never included, unless it is the main file.
LoadResult
load_program
(
    const std::filesystem::path& main_path,
    std::string main_source,
    const std::filesystem::path& std_dir,
    const FileReader& read_file,
    ErrorHandler* error_handler,
    ProgramKind kind = ProgramKind::main
);

/// Can the program be checked, or are there errors that aren't allowed?
bool
can_continue(const LoadResult& loaded, AllowedErrors allowed);

/// returns the .cz files in a folder, the second argument is if sub folders should be included
using FileLister = std::function<std::vector<std::filesystem::path>(const std::filesystem::path&, bool)>;

/// Load everything the main file could have imported, to find suggestions for unnamed calls.
/// Files with errors are ignored. If two files have the same name, only the first is used.
void
load_not_imported
(
    Program* program,
    const std::filesystem::path& main_path,
    const std::filesystem::path& std_dir,
    const FileReader& read_file,
    const FileLister& list_files,
    bool include_sub_folders
);

}
