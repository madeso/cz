#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include "cz/program.h"


namespace cz
{

struct ErrorHandler;

/// returns nullopt if the file doesn't exist
using FileReader = std::function<std::optional<std::string>(const std::filesystem::path&)>;

struct LoadResult
{
    int errors = 0;
    Program program;
};

/// Parse a file and everything it imports, directly or not.
/// Imports are searched for next to the importing file and then in std_dir.
/// `main_source` is the content of main_path.
LoadResult
load_program
(
    const std::filesystem::path& main_path,
    std::string main_source,
    const std::filesystem::path& std_dir,
    const FileReader& read_file,
    ErrorHandler* error_handler
);

}
