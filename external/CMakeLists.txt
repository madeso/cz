include(FetchContent)

# fmt, that a project with this as a submodule could have already
if(NOT TARGET fmt::fmt)
    FetchContent_Declare(fmt
        GIT_REPOSITORY https://github.com/fmtlib/fmt
        GIT_TAG        407c905e45ad75fc29bf0f9bb7c5c2fd3475976f # https://github.com/fmtlib/fmt/releases/tag/12.1.0
    )
    FetchContent_MakeAvailable(fmt)
    set_target_properties(fmt PROPERTIES FOLDER "External")
endif()
add_library(external_fmt INTERFACE)
target_link_libraries(external_fmt INTERFACE fmt::fmt)
add_library(external::fmt ALIAS external_fmt)

# exit codes
add_library(exit_codes INTERFACE)
target_include_directories(exit_codes INTERFACE exit_codes)
add_library(external::exit_codes ALIAS exit_codes)

if(NOT CZ_TESTS)
    return()
endif()

# catch
FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG        v3.7.1
)
FetchContent_MakeAvailable(Catch2)
set_target_properties(Catch2 PROPERTIES FOLDER "External")
set_target_properties(Catch2WithMain PROPERTIES FOLDER "External")
add_library(catch_main INTERFACE)
target_link_libraries(catch_main INTERFACE Catch2::Catch2WithMain)
add_library(external::catch ALIAS catch_main)

# catchy, needs external::catch and fmt::fmt
FetchContent_Declare(catchy
    GIT_REPOSITORY https://github.com/madeso/catchy.git
    GIT_TAG        fc3b583afe5a406b50d08ece29558be966e6c70a
)
FetchContent_MakeAvailable(catchy)
