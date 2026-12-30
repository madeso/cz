#pragma once

#include <string_view>


namespace cz
{

/// The name of the file with the C++ code that runs the tests, it isn't a module.
constexpr std::string_view test_runner_name = "cz_test.hpp";

std::string_view
get_test_runner();

}
