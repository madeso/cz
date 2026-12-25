#pragma once

#include <string>
#include <vector>

#include "cz/source.h"


namespace cz
{

/// A error that already is reported
struct ReportedError
{
    Offset where;
    std::string message;
};


struct ErrorHandler
{
    virtual ~ErrorHandler() = default;

    virtual void on_errors(const Offset& where, const std::vector<std::string>& messages) = 0;
    virtual void on_warnings(const Offset& where, const std::vector<std::string>& messages) = 0;
    virtual void on_notes(const Offset& where, const std::vector<std::string>& messages) = 0;

    void on_error(const Offset& where, const std::string& message);
    void on_warning(const Offset& where, const std::string& message);
    void on_note(const Offset& where, const std::string& message);
};


}
