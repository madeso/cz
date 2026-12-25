#pragma once

#include <filesystem>
#include <optional>
#include <string>


namespace cz
{

/// returns nullopt if the file can't be read
std::optional<std::string>
read_file(const std::filesystem::path& path);


enum class WriteResult
{
    written, unchanged, failed
};

/// Only writes if the file is missing or has a different content, to keep the timestamp of unchanged files.
WriteResult
write_file_if_different(const std::filesystem::path& path, const std::string& content);

}
