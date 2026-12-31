#pragma once

// Files that are a part of the program, from `#embed "file"`

#include <filesystem>
#include <memory>
#include <optional>
#include <string>

#include "cz/source.h"


namespace cz
{

struct EmbeddedFile
{
    std::string name; // the path as it is written
    Offset offset; // of the path

    // these are set when the module is loaded
    std::string module_name = {}; // with the generated function that returns the content
    std::size_t id = 0; // unique in the module, but the same if the file is used several times
    std::filesystem::path path = {};
    std::shared_ptr<const std::string> content = nullptr; // every byte in it, or null if the file can't be read
};

/// Why it can't be the path to a file, or nullopt if it could be one
std::optional<std::string>
find_path_error(const std::string& name);

/// The path to a file that is written in another file, where the name is in UTF-8
std::filesystem::path
find_embedded_path(const std::filesystem::path& file, const std::string& name);

/// The content as a string: without a byte order mark and with \n as the only line ending. Returns nullopt if it isn't valid UTF-8.
std::optional<std::string>
text_from_bytes(const std::string& bytes);

}
