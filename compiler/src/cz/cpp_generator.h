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

/// Generate a hpp and a cpp for each module. The program can't have any errors.
std::vector<GeneratedFile>
generate_cpp(const CheckedProgram& program);

}
