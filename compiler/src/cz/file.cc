#include "cz/file.h"

#include <algorithm>
#include <fstream>
#include <system_error>
#include <iterator>


namespace cz
{


std::string
generate_depfile(const std::filesystem::path& target, const std::vector<std::filesystem::path>& files)
{
    const auto escape = [](const std::filesystem::path& path)
    {
        std::string ret;
        for(const auto c: path.generic_u8string())
        {
            if(c == u8' ' || c == u8'#') { ret += '\\'; }
            if(c == u8'$') { ret += '$'; }
            ret += static_cast<char>(c);
        }
        return ret;
    };
    auto ret = escape(target) + ":";
    for(const auto& x: files) { ret += " \\\n  " + escape(x); }
    return ret + "\n";
}


std::optional<std::string>
read_file(const std::filesystem::path& path)
{
    std::error_code error;
    if(std::filesystem::is_regular_file(path, error) == false)
    {
        return std::nullopt;
    }

    std::ifstream stream(path, std::ios::binary);
    if(stream.good() == false)
    {
        return std::nullopt;
    }

    return std::string{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}


std::vector<std::filesystem::path>
list_cz_files(const std::filesystem::path& folder, bool include_sub_folders)
{
    using Iterator = std::filesystem::recursive_directory_iterator;

    std::vector<std::filesystem::path> ret;
    std::error_code error;
    auto file = Iterator{folder, std::filesystem::directory_options::skip_permission_denied, error};
    for(; !error && file != Iterator{}; file.increment(error))
    {
        const auto& path = file->path();
        if(include_sub_folders == false || path.filename().native().front() == '.')
        {
            file.disable_recursion_pending();
        }
        if(path.extension() != ".cz")
        {
            continue;
        }

        try
        {
            // paths are used as strings, but on windows not all of them can be converted
            static_cast<void>(path.string());
            ret.emplace_back(path);
        }
        catch(const std::system_error&)
        {
            continue;
        }
    }
    std::sort(ret.begin(), ret.end());
    return ret;
}


WriteResult
write_file_if_different(const std::filesystem::path& path, const std::string& content)
{
    if(read_file(path) == content)
    {
        return WriteResult::unchanged;
    }

    std::ofstream stream(path, std::ios::binary);
    stream << content;
    stream.close();
    return stream.good() ? WriteResult::written : WriteResult::failed;
}


}
