#pragma once

#include <memory>
#include <string>
#include <vector>

#include "cz/errorhandler.h"
#include "cz/program.h"
#include "cz/token.h"


namespace cz
{

struct ParseResult
{
    int errors;
    std::shared_ptr<Module> module;
};

/// tokens need to end with a EOF token
/// If there are errors, then the module has what could be parsed. Statements that are missing are replaced by a error
/// statement, and so are statements with a scan error.
ParseResult
parse_module(const std::string& name, std::vector<Token> tokens, ErrorHandler* error_handler, std::vector<ReportedError> scan_errors = {});

}
