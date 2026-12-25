#pragma once

#include <memory>
#include <string>
#include <vector>

#include "cz/program.h"
#include "cz/token.h"


namespace cz
{

struct ErrorHandler;

struct ParseResult
{
    int errors;
    std::shared_ptr<Module> module;
};

/// tokens need to end with a EOF token
ParseResult
parse_module(const std::string& name, std::vector<Token> tokens, ErrorHandler* error_handler);

}
