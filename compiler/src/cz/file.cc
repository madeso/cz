#include "cz/file.h"

#include <fstream>
#include <iterator>


namespace cz
{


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
