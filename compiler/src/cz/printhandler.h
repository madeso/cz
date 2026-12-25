#pragma once

#include <string_view>

#include "cz/errorhandler.h"


namespace cz
{


/// Formats errors as lines of text, with the source code they refer to.
struct PrintHandler : ErrorHandler
{
    virtual void
    on_line(std::string_view line) = 0;

    void
    on_errors(const Offset& offset, const std::vector<std::string>& messages) override;

    void
    on_warnings(const Offset& offset, const std::vector<std::string>& messages) override;

    void
    on_notes(const Offset& offset, const std::vector<std::string>& messages) override;
};


/// Location of the start of the offset, as `file:line:column` where line and column are 1-based.
std::string
location_to_string(const Offset& offset);


}
