#pragma once

#include <memory>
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

ScanResult
scan_tokens(std::shared_ptr<Source> source, ErrorHandler* error_handler);

}
