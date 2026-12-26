#pragma once

#include <string>
#include <vector>

#include "cz/checker.h"


namespace cz
{

struct GeneratedFile
{
    std::string name; // without folder
    std::string content;
};

/// What a pointer that doesn't own anything does when it is used after what it points to is freed
enum class DanglingPointers
{
    stop, // stop the program, this has a cost for each time a pointer is used
    ignore // it isn't checked, so anything could happen
};

/// Generate a hpp and a cpp for each module. The program can't have any errors.
std::vector<GeneratedFile>
generate_cpp(const CheckedProgram& program, DanglingPointers dangling = DanglingPointers::stop);

}
