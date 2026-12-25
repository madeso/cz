#include "cz/printhandler.h"

#include <algorithm>

#include <fmt/format.h>


namespace cz { namespace
{


void
print_message(PrintHandler* print, std::string_view type, const Offset& offset, const std::vector<std::string>& messages)
{
    for(const auto& message: messages)
    {
        print->on_line(fmt::format("{}: {}: {}", location_to_string(offset), type, message));
    }

    const std::string_view source = offset.source->source;
    const auto line = offset.source->get_or_create_map().get_line_from_offset(offset.start);

    auto text = source.substr(line.offset.start, line.offset.end - line.offset.start);
    if(text.ends_with('\r'))
    {
        text.remove_suffix(1);
    }

    // only the first line is shown, so stop the underline when the line ends
    const auto start = std::min(offset.start - line.offset.start, text.size());
    const auto end = std::min(offset.end - line.offset.start, text.size());
    const auto length = std::max<std::size_t>(1, end > start ? end - start : 0);

    const auto gutter = fmt::format("   {} | ", line.line + 1);

    // keep tabs so the underline lines up with the source
    std::string indent;
    for(const char c: text.substr(0, start))
    {
        indent += c == '\t' ? '\t' : ' ';
    }

    print->on_line(fmt::format("{}{}", gutter, text));
    print->on_line(fmt::format("{}{}{}", std::string(gutter.size(), ' '), indent, std::string(length, '^')));
}


}}


namespace cz
{


void
PrintHandler::on_errors(const Offset& offset, const std::vector<std::string>& messages)
{
    print_message(this, "error", offset, messages);
}


void
PrintHandler::on_warnings(const Offset& offset, const std::vector<std::string>& messages)
{
    print_message(this, "warning", offset, messages);
}


void
PrintHandler::on_notes(const Offset& offset, const std::vector<std::string>& messages)
{
    print_message(this, "note", offset, messages);
}


std::string
location_to_string(const Offset& offset)
{
    const auto line = offset.source->get_or_create_map().get_line_from_offset(offset.start);
    return fmt::format("{}:{}:{}", offset.source->filename, line.line + 1, offset.start - line.offset.start + 1);
}


std::string
describe_error(const Offset& offset, const std::string& message)
{
    return fmt::format("{}: {}", location_to_string(offset), message);
}


}
