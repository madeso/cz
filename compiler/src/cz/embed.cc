#include "cz/embed.h"

#include <cstdint>


namespace cz { namespace {


/// The number of bytes in the character at the index, or 0 if it isn't valid
std::size_t
find_character_size(const std::string& text, std::size_t index)
{
    const auto first = static_cast<unsigned char>(text[index]);
    if(first < 0x80) { return 1; }
    const std::size_t size = (first & 0xe0) == 0xc0 ? 2 : (first & 0xf0) == 0xe0 ? 3 : (first & 0xf8) == 0xf0 ? 4 : 0;
    if(size == 0 || index + size > text.size()) { return 0; }

    auto code = static_cast<std::uint32_t>(first & (0x7f >> size));
    for(std::size_t at = 1; at < size; at += 1)
    {
        const auto next = static_cast<unsigned char>(text[index + at]);
        if((next & 0xc0) != 0x80) { return 0; }
        code = (code << 6) | (next & 0x3fu);
    }
    // a character can only be written in one way, and half of a utf-16 pair isn't a character
    const auto smallest = size == 2 ? 0x80u : size == 3 ? 0x800u : 0x10000u;
    const auto is_surrogate = 0xd800 <= code && code <= 0xdfff;
    return code < smallest || code > 0x10ffff || is_surrogate ? 0 : size;
}


}}


namespace cz
{


std::optional<std::string>
find_path_error(const std::string& name)
{
    if(name.find('\\') != std::string::npos) { return "Use / and not \\ in the path to a file"; }
    if(name.starts_with('/') || name.find(':') != std::string::npos) { return "The path to a file needs to be relative to this file, like \"./name\""; }
    return std::nullopt;
}


std::filesystem::path
find_embedded_path(const std::filesystem::path& file, const std::string& name)
{
    return (file.parent_path() / std::filesystem::path{std::u8string{name.begin(), name.end()}}).lexically_normal();
}


std::optional<std::string>
text_from_bytes(const std::string& bytes)
{
    std::string ret;
    ret.reserve(bytes.size());
    for(std::size_t index = bytes.starts_with("\xef\xbb\xbf") ? 3 : 0; index < bytes.size();)
    {
        const auto size = find_character_size(bytes, index);
        if(size == 0) { return std::nullopt; }
        const auto is_line_ending = bytes[index] == '\r' && index + 1 < bytes.size() && bytes[index + 1] == '\n';
        if(is_line_ending == false) { ret.append(bytes, index, size); }
        index += size;
    }
    return ret;
}


}
