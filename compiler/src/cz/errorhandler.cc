#include "cz/errorhandler.h"

namespace cz
{


void
ErrorHandler::on_error(const Offset& where, const std::string& message)
{
    on_errors(where, {message});
}


void
ErrorHandler::on_warning(const Offset& where, const std::string& message)
{
    on_warnings(where, {message});
}


void
ErrorHandler::on_note(const Offset& where, const std::string& message)
{
    on_notes(where, {message});
}


}
