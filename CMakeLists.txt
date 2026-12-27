cmake_minimum_required(VERSION 3.31.1)
project(cz LANGUAGES C CXX)

# This can be a part of another project, for example as a git submodule. Then nothing outside of this folder is changed, and only
# what is needed to build CZ programs with cz_add_executable is included.
option(CZ_TESTS "Build the tests and samples of the cz compiler" ${PROJECT_IS_TOP_LEVEL})
option(CZ_LANGUAGE_SERVER "Build the language server, that editors use" ON)

if(PROJECT_IS_TOP_LEVEL)
    set_property(GLOBAL PROPERTY USE_FOLDERS ON)
    set_property(GLOBAL PROPERTY PREDEFINED_TARGETS_FOLDER "_cmake")
    include(data/cmake/StandardProjectSettings.cmake)
endif()
include(data/cmake/CompilerWarnings.cmake)
include(data/cmake/Sanitizers.cmake)
include(data/cmake/CzAddExecutable.cmake)

add_library(cz_project_options INTERFACE)
add_library(cz_project_warnings INTERFACE)

target_compile_features(cz_project_options INTERFACE cxx_std_20)
# someone else can't do anything about the warnings in the compiler
if(PROJECT_IS_TOP_LEVEL)
    set_project_warnings(cz_project_warnings)
    enable_sanitizers(cz_project_options)
endif()

if(CZ_TESTS)
    enable_testing()
endif()

add_subdirectory(external)
add_subdirectory(compiler)
if(CZ_TESTS)
    add_subdirectory(samples)
endif()
