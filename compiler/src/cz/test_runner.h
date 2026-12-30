#pragma once

#include <string_view>


namespace cz
{

/// The name of the file with the C++ code that runs the tests, it isn't a module.
constexpr std::string_view test_runner_name = "cz_test.hpp";
constexpr std::string_view test_main_name = "cz_test_main.cpp"; // with the list of all tests

std::string_view
get_test_runner();

}
