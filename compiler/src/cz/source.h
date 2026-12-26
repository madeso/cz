#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>


namespace cz
{

/// A range in a source, end is not included.
struct OffsetNoSource
{
    std::size_t start;
    std::size_t end;
};


struct LineData
{
    std::size_t line; // 0-based
    OffsetNoSource offset;
};


struct StringMap
{
    std::vector<LineData> lines; // never empty

    explicit StringMap(std::string_view source);

    LineData
    get_line_from_offset(std::size_t offset) const;
};


struct Source
{
    explicit Source(std::string a_filename, std::string a_source);

    std::string filename;
    std::string source;
    std::optional<StringMap> map;

    StringMap& get_or_create_map();
};


struct MacroUse;


struct Offset
{
    std::shared_ptr<Source> source;
    std::size_t start;
    std::size_t end;
    std::shared_ptr<const MacroUse> macro; // null if this isn't from a macro

    Offset(std::shared_ptr<Source> src, std::size_t s, std::size_t e);
    Offset(std::shared_ptr<Source> src, std::size_t where);
};


/// Where the code in a macro ended up
struct MacroUse
{
    std::string name; // starts with @
    Offset call; // this could also be from a macro
};


}
