#include "cz/source.h"

#include <cassert>
#include <utility>


namespace cz
{


Offset::Offset(std::shared_ptr<Source> src, std::size_t s, std::size_t e)
    : source(std::move(src))
    , start(s)
    , end(e)
{
}


Offset::Offset(std::shared_ptr<Source> src, std::size_t where)
    : source(std::move(src))
    , start(where)
    , end(where)
{
}


Source::Source(std::string a_filename, std::string a_source)
    : filename(std::move(a_filename))
    , source(std::move(a_source))
{
}


StringMap&
Source::get_or_create_map()
{
    if(map.has_value() == false)
    {
        map = StringMap{source};
    }
    return *map;
}


StringMap::StringMap(std::string_view source)
{
    std::size_t start = 0;

    for(std::size_t index = 0; index < source.size(); index += 1)
    {
        if(source[index] == '\n')
        {
            lines.emplace_back(LineData{lines.size(), OffsetNoSource{start, index}});
            start = index + 1;
        }
    }

    lines.emplace_back(LineData{lines.size(), OffsetNoSource{start, source.size()}});
}


LineData
StringMap::get_line_from_offset(std::size_t offset) const
{
    assert(lines.empty() == false);

    for(const auto& line: lines)
    {
        if(offset <= line.offset.end)
        {
            return line;
        }
    }

    return lines.back();
}


}
