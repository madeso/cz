# Transpile a cz program and build it.
#
#   cz_add_executable(name main.cz)
#
# The target is a regular executable, so everything that can be done with one works: target_link_libraries for the C++ libraries that
# the cpp attributes use, target_include_directories for their headers and target_sources to add C++ code.
#
# Imported modules are found next to the main file and then in the standard library. Which ones there are is found when cmake
# runs, so it runs again when any of them has changed. To avoid that, list all of them, also the ones that other modules import:
#
#   cz_add_executable(name main.cz MODULES io convert)
#
# ALLOW_ERRORS is the same as --allow-errors for the compiler: none, non-syntax or all.
# DANGLING is the same as --dangling: stop or ignore.
# With EXAMPLES it is the examples in the documentation of the file that are built.
# With TESTS it is a program that runs each #test in the file and in what it imports, except for the standard library. Add it to ctest with
#
#   cz_add_executable(name_test main.cz TESTS)
#   add_test(NAME name_test COMMAND name_test)
#
# The arguments to it decide which tests to run, see --help.

set(CZ_STD_DIR "${CMAKE_CURRENT_LIST_DIR}/../../compiler/std")
cmake_path(NORMAL_PATH CZ_STD_DIR)
# functions can be called from folders that aren't in the one with this file
set_property(GLOBAL PROPERTY CZ_STD_DIR "${CZ_STD_DIR}")

# Finds everything that looks like a import, also in comments and examples. So there can be modules that aren't used.
function(cz_find_modules result main_file)
    get_property(std_dir GLOBAL PROPERTY CZ_STD_DIR)
    cmake_path(GET main_file PARENT_PATH source_dir)
    set(modules)
    set(files "${main_file}")
    while(files)
        list(POP_FRONT files file)
        if(NOT EXISTS "${file}")
            continue()
        endif()
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${file}")
        file(READ "${file}" source)

        string(REGEX MATCHALL "from[ \t\r\n]+[A-Za-z_][A-Za-z0-9_]*[ \t\r\n]+(import|export)" imports "${source}")
        list(TRANSFORM imports REPLACE "from[ \t\r\n]+([A-Za-z_][A-Za-z0-9_]*).*" "\\1")
        # a t-string needs it without a import
        if(source MATCHES "(t|rt|tr)[\"']")
            list(APPEND imports template)
        endif()
        foreach(module IN LISTS imports)
            if(module IN_LIST modules)
                continue()
            endif()
            list(APPEND modules ${module})
            if(EXISTS "${source_dir}/${module}.cz")
                list(APPEND files "${source_dir}/${module}.cz")
            else()
                list(APPEND files "${std_dir}/${module}.cz")
            endif()
        endforeach()
    endwhile()
    cmake_path(GET main_file STEM main_module)
    list(REMOVE_ITEM modules ${main_module})
    set(${result} ${modules} PARENT_SCOPE)
endfunction()

function(cz_add_executable name main_file)
    cmake_parse_arguments(PARSE_ARGV 2 ARG "EXAMPLES;TESTS" "ALLOW_ERRORS;DANGLING" "MODULES")
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "cz_add_executable(${name}) doesn't know what this is: ${ARG_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT ARG_ALLOW_ERRORS)
        set(ARG_ALLOW_ERRORS none)
    endif()
    if(NOT ARG_DANGLING)
        set(ARG_DANGLING stop)
    endif()

    cmake_path(ABSOLUTE_PATH main_file NORMALIZE)
    cmake_path(GET main_file PARENT_PATH source_dir)
    cmake_path(GET main_file STEM main_module)
    if(NOT EXISTS "${main_file}")
        message(FATAL_ERROR "cz_add_executable(${name}) can't find ${main_file}")
    endif()
    if(NOT ARG_MODULES)
        cz_find_modules(ARG_MODULES "${main_file}")
    endif()

    set(flags)
    if(ARG_EXAMPLES AND ARG_TESTS)
        message(FATAL_ERROR "cz_add_executable(${name}) can't have both EXAMPLES and TESTS")
    endif()
    if(ARG_TESTS)
        set(flags --tests)
    endif()
    if(ARG_EXAMPLES)
        set(flags --examples)
        list(APPEND ARG_MODULES ${main_module})
        set(main_module "${main_module}_examples")
    endif()

    set(out_dir "${CMAKE_CURRENT_BINARY_DIR}/${name}.generated")
    get_property(std_dir GLOBAL PROPERTY CZ_STD_DIR)
    set(modules ${main_module} ${ARG_MODULES})
    list(REMOVE_DUPLICATES modules)
    set(depends "${main_file}")
    set(generated)
    foreach(module IN LISTS modules)
        list(APPEND generated "${out_dir}/${module}.cpp" "${out_dir}/${module}.hpp")
        if(EXISTS "${source_dir}/${module}.cz")
            list(APPEND depends "${source_dir}/${module}.cz")
        elseif(EXISTS "${std_dir}/${module}.cz")
            list(APPEND depends "${std_dir}/${module}.cz")
        endif()
    endforeach()
    if(ARG_TESTS)
        list(APPEND generated "${out_dir}/cz_test.hpp")
    endif()
    list(REMOVE_DUPLICATES depends)
    list(JOIN modules "," module_names)

    # Unchanged files are not written, so their timestamps can't tell if the
    # transpiler is up to date. The stamp does that instead.
    set(stamp "${out_dir}/transpiled.stamp")
    add_custom_command(
        OUTPUT ${stamp}
        BYPRODUCTS ${generated}
        DEPENDS cz_compiler ${depends}
        COMMAND cz_compiler ${flags} --allow-errors ${ARG_ALLOW_ERRORS} --dangling ${ARG_DANGLING} --modules ${module_names} --std ${std_dir} -o ${out_dir} ${main_file}
        COMMAND ${CMAKE_COMMAND} -E touch ${stamp}
        COMMENT "Transpiling ${name}"
        VERBATIM
    )

    add_executable(${name} ${generated} ${stamp})
    set_source_files_properties(${generated} PROPERTIES GENERATED TRUE)
    target_include_directories(${name} PRIVATE ${out_dir})
    target_compile_features(${name} PRIVATE cxx_std_20)
    # f-strings and the convert module use libfmt
    target_link_libraries(${name} PRIVATE external::fmt)
endfunction()
