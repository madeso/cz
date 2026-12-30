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
    main, // starts with the main function
    library, // there is no main function
    tests, // runs all tests, and the examples in the documentation
    examples // like a library, but the examples are checked too
};

struct ProgramFile
{
    std::filesystem::path path;
    std::string source;
    std::filesystem::path root = {}; // the folder that the name of the module is relative to
    std::string library = {}; // what the name of the module starts with, empty if it isn't in a library
};

struct FoundImport
{
    std::filesystem::path path;
    std::filesystem::path root; // the folder of the library
    std::string library;
};

/// How to find modules that aren't next to the importing file or in the standard library
struct ImportSearch
{
    /// A file in a library, from the importing file and a name like `folder/name`. The name could start with the name of the library, and that is
    /// better than a file that only has the same path. Returns nullopt if there is none.
    std::function<std::optional<FoundImport>(const std::filesystem::path&, const std::string&)> find_in_library = nullptr;

    /// All files in the same project as the importing file, to be able to say what it could have been
    std::function<std::vector<std::filesystem::path>(const std::filesystem::path&)> list_project = nullptr;
};

/// The file for what is written after `from`, relative to where it is searched for. The extension is optional if it is written as a string.
std::string
find_import_filename(const std::string& written, bool is_file);

/// What to write after `from` to import a file, either `folder/name` or `"../folder/name"`
std::string
find_import_name(const std::filesystem::path& importing_file, const std::filesystem::path& file);

/// The same, but a module in another library is found by its name. The name of the library is only included if it is needed.
std::string
find_import_name(const Module& importing, const Module& module, const std::function<bool(const std::filesystem::path&)>& is_file);

/// Where the file for a import could be, the first one that exists is used. The root is only set for libraries.
std::vector<FoundImport>
find_import_places(const std::filesystem::path& importing_file, const std::string& written, bool is_file, const std::filesystem::path& std_dir, const ImportSearch& search);

struct LoadResult
{
    int errors = 0;
    int syntax_errors = 0; // also included in errors
    Program program;
};

/// Parse a file and everything it imports, directly or not.
/// Imports are relative to the importing file, and if there is no such file then to the libraries and last to std_dir. `from "./a"` is only
/// relative to the importing file.
/// `main_source` is the content of main_path.
/// The examples in the documentation are in modules of their own, that are named after the module with the documentation and are last. With
/// `ProgramKind::examples` it is only for the main file.
/// The tests and examples in the standard library are never included, unless it is the main file.
LoadResult
load_program
(
    const std::filesystem::path& main_path,
    std::string main_source,
    const std::filesystem::path& std_dir,
    const FileReader& read_file,
    ErrorHandler* error_handler,
    ProgramKind kind = ProgramKind::main,
    const ImportSearch& search = {}
);

/// A program with all of the files, also the ones that nothing imports. The main function can be in any of them.
/// The files from libraries are the same, except that their tests and examples aren't included.
LoadResult
load_project
(
    const std::vector<ProgramFile>& files,
    const std::vector<ProgramFile>& library_files,
    const std::filesystem::path& std_dir,
    const FileReader& read_file,
    ErrorHandler* error_handler,
    ProgramKind kind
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
