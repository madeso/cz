#pragma once

#include <map>
#include <string>
#include <vector>

#include "cz/checker.h"
#include "cz/errorhandler.h"
#include "cz/modules.h"
#include "cz/printhandler.h"


/// Unused variables are errors, but they are added to the warnings with a "error: " before the message.
/// Most tests have some, and don't care about them.
/// Collects errors and warnings as `file:line:column message`, notes have a "note: " before the message.
struct CollectErrors : cz::ErrorHandler
{
    std::vector<std::string> errors;
    std::vector<std::string> warnings;

    void
    on_errors(const cz::Offset& offset, const std::vector<std::string>& messages) override;

    void
    on_warnings(const cz::Offset& offset, const std::vector<std::string>& messages) override;

    void
    on_notes(const cz::Offset& offset, const std::vector<std::string>& messages) override;
};


/// From path to content. The program starts with main.cz and the standard modules are in std/
using Files = std::map<std::string, std::string>;

struct CheckOutput
{
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
    cz::Program program;
    cz::CheckedProgram checked; // only valid if there are no errors, or they are allowed
};

CheckOutput
check_files(const Files& files, const cz::SuggestionOptions& options = {}, cz::AllowedErrors allowed = cz::AllowedErrors::none, cz::ProgramKind kind = cz::ProgramKind::main);

/// Check a single file and ignore the warnings and unused variables, it can import print from io
std::vector<std::string>
check_errors(const std::string& source);

/// Check the content of a function, that is on line 2.
std::vector<std::string>
check_body(const std::string& body);
