# Transpile a cz program and build it.
#
#   cz_add_executable(name main.cz MODULES io convert)
#
# MODULES lists every module the program imports, directly or not. Cmake has to
# know which files are generated before the transpiler has run.
#
# ALLOW_ERRORS is the same as --allow-errors for the compiler: none, non-syntax or all.
# DANGLING is the same as --dangling: stop or ignore.
function(cz_add_executable name main_file)
    cmake_parse_arguments(PARSE_ARGV 2 ARG "" "ALLOW_ERRORS;DANGLING" "MODULES")
    if(NOT ARG_ALLOW_ERRORS)
        set(ARG_ALLOW_ERRORS none)
    endif()
    if(NOT ARG_DANGLING)
        set(ARG_DANGLING stop)
    endif()

    cmake_path(ABSOLUTE_PATH main_file)
    cmake_path(GET main_file PARENT_PATH source_dir)
    cmake_path(GET main_file STEM main_module)

    set(out_dir "${CMAKE_CURRENT_BINARY_DIR}/${name}.generated")
    set(std_dir "${PROJECT_SOURCE_DIR}/compiler/std")
    set(depends ${main_file})
    set(generated)
    foreach(module IN LISTS main_module ARG_MODULES)
        list(APPEND generated "${out_dir}/${module}.cpp" "${out_dir}/${module}.hpp")
        if(EXISTS "${source_dir}/${module}.cz")
            list(APPEND depends "${source_dir}/${module}.cz")
        else()
            list(APPEND depends "${std_dir}/${module}.cz")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES depends)

    # Unchanged files are not written, so their timestamps can't tell if the
    # transpiler is up to date. The stamp does that instead.
    set(stamp "${out_dir}/transpiled.stamp")
    add_custom_command(
        OUTPUT ${stamp}
        BYPRODUCTS ${generated}
        DEPENDS cz_compiler ${depends}
        COMMAND cz_compiler --allow-errors ${ARG_ALLOW_ERRORS} --dangling ${ARG_DANGLING} --std ${std_dir} -o ${out_dir} ${main_file}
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
