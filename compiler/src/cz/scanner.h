#pragma once

#include <memory>
#include <vector>

#include "cz/token.h"


namespace cz
{

struct ErrorHandler;

struct ScanResult
{
    int errors = 0;
    std::vector<Token> tokens;
};

ScanResult
scan_tokens(std::shared_ptr<Source> source, ErrorHandler* error_handler);

}
