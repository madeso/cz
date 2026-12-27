# A project of its own, that isn't a part of the cz repo. To start a new one: copy this folder, add cz to it with
#
#   git submodule add https://github.com/madeso/cz.git external/cz
#
# and use that as the default value of CZ_DIR.
cmake_minimum_required(VERSION 3.31.1)
project(external_project LANGUAGES C CXX)

set(CZ_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "The folder with the cz repo")
# the last argument is only needed when the folder isn't inside of this one
add_subdirectory("${CZ_DIR}" cz)

cz_add_executable(guess main.cz)

# clock.cz is implemented with C++ from the project
target_include_directories(guess PRIVATE cpp)
target_sources(guess PRIVATE cpp/clock.cc)

enable_testing()
add_test(NAME guess COMMAND guess)
set_tests_properties(guess PROPERTIES PASS_REGULAR_EXPRESSION "found 42 with 7 guesses")
