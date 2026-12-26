#pragma once

#include "cz/program.h"


namespace cz
{

struct ErrorHandler;

/// Replace all macro calls with the code they generate, and check the macros. Returns the number of errors.
/// Errors in the modules that aren't imported are only stored in the module.
/// A call with a error is replaced with a ErrorStatement, so nothing that is from the macro syntax is left in the functions.
/// The names in the code from a macro have something added to them, see macro_name_separator.
int
expand_macros(const Program& program, ErrorHandler* error_handler);

}
