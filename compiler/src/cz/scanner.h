#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "cz/errorhandler.h"
#include "cz/token.h"


namespace cz
{

struct ScanResult
{
    int errors = 0;
    std::vector<ReportedError> error_list;
    std::vector<Token> tokens;
};

/// Keywords can only be used as the names of arguments
bool
is_keyword(std::string_view name);

/// Text that can have several lines, without the indentation that all lines have and the empty lines around it. The first
/// line can start after something else, so the indentation of it is ignored.
std::string
remove_indentation(std::string_view text);

ScanResult
scan_tokens(std::shared_ptr<Source> source, ErrorHandler* error_handler);

}
