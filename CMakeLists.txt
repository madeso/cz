cmake_minimum_required(VERSION 3.31.1)
project(cz LANGUAGES C CXX)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)
set_property(GLOBAL PROPERTY PREDEFINED_TARGETS_FOLDER "_cmake")

include(data/cmake/StandardProjectSettings.cmake)
include(data/cmake/CompilerWarnings.cmake)
include(data/cmake/Sanitizers.cmake)
include(data/cmake/CzAddExecutable.cmake)

add_library(cz_project_options INTERFACE)
add_library(cz_project_warnings INTERFACE)

target_compile_features(cz_project_options INTERFACE cxx_std_20)
set_project_warnings(cz_project_warnings)
enable_sanitizers(cz_project_options)

enable_testing()

add_subdirectory(external)
add_subdirectory(compiler)
add_subdirectory(samples)
