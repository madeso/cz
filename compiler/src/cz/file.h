#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>


namespace cz
{

/// returns nullopt if the file can't be read
std::optional<std::string>
read_file(const std::filesystem::path& path);


/// All .cz files in the folder, sorted. Sub folders that start with a dot, like .git, are never included.
std::vector<std::filesystem::path>
list_cz_files(const std::filesystem::path& folder, bool include_sub_folders);


/// A rule for make, that says which files the target is made from. Several build systems can read it.
std::string
generate_depfile(const std::filesystem::path& target, const std::vector<std::filesystem::path>& files);


enum class WriteResult
{
    written, unchanged, failed
};

/// Only writes if the file is missing or has a different content, to keep the timestamp of unchanged files.
WriteResult
write_file_if_different(const std::filesystem::path& path, const std::string& content);

}
