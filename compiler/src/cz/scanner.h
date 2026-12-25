#pragma once

#include <memory>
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

ScanResult
scan_tokens(std::shared_ptr<Source> source, ErrorHandler* error_handler);

}
