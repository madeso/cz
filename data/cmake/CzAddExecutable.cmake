# Transpile all cz files in a folder and build them.
#
#   cz_add_executable(name [folder])
#   cz_add_library(name [folder])
#
# The folder is the current source folder if it isn't specified. All .cz files in it and in its sub folders are included. The name of a
# module is the path from the folder, so player/utils.cz is in the namespace cz_player__utils in player__utils.hpp. In a library the name of
# the library is before that, like cz_shapes__player__utils. For a executable one of the files needs a main function. What isn't included:
#
#  - folders with a CMakeLists.txt, since they are projects of their own. That includes this repo when it is a submodule.
#  - folders that start with a dot, and the build folder
#
# CMake finds out that a file is added or removed when something is built. Visual Studio has already loaded the old project then, so the
# first build could fail with a unresolved symbol, and the second one works.
#
# A file that is used with #embed doesn't have to be mentioned here, and everything is transpiled again when one is changed.
# Ninja 1.8 is too old for this, 1.12 works.
#
# This creates 3 targets:
#
#   name        the program, or a static library
#   name-doc    writes the documentation as markdown. It isn't a part of the regular build
#   name-test   a program that runs each #test, and each #example in the documentation. It is also added to ctest, if enable_testing is
#               called before this. The arguments to it decide which tests to run, see --help.
#
# The first one is a regular target, so everything that can be done with one works: target_link_libraries for the C++ libraries that the
# cpp attributes use, target_include_directories for their headers and target_sources to add C++ code. name-test uses the same things, so
# they don't have to be added to it too.
#
# These can be added last, to both functions:
#
#   IMPORT_NAME name     only for libraries: what it is called in cz, the default is the name of the target
#   DOC_DIR folder       where name-doc writes the pages, the default is doc in the current binary folder
#   LIBRARIES a b        from cz_add_library, that the cz code can import with a path from the folder of the library. It can start
#                        with the name of the library, like shapes/player/utils. This also links to them
#   ALLOW_ERRORS level   the same as --allow-errors for the compiler: none, non-syntax or all
#   DANGLING what        the same as --dangling: stop or ignore
#
# A library can be used from C++ with target_link_libraries, where the module circle in the library shapes is in the
# namespace cz_shapes__circle in shapes__circle.hpp. But
# two of them can't be linked to the same C++ program if they use the same module, for example from the standard library. In cz use
# LIBRARIES instead. The cz code in them is compiled again for each program, since generic code depends on how it is used.

set(CZ_STD_DIR "${CMAKE_CURRENT_LIST_DIR}/../../compiler/std")
cmake_path(NORMAL_PATH CZ_STD_DIR)
# functions can be called from folders that aren't in the one with this file
set_property(GLOBAL PROPERTY CZ_STD_DIR "${CZ_STD_DIR}")

# All .cz files in a folder that belong to the same project
function(cz_find_files result folder)
    file(GLOB_RECURSE found CONFIGURE_DEPENDS LIST_DIRECTORIES false "${folder}/*.cz")
    set(files)
    foreach(file IN LISTS found)
        cmake_path(GET file PARENT_PATH parent)
        set(is_included TRUE)
        while(is_included AND NOT parent STREQUAL folder)
            cmake_path(GET parent FILENAME name)
            if(name MATCHES "^\\." OR parent STREQUAL CMAKE_BINARY_DIR OR EXISTS "${parent}/CMakeLists.txt")
                set(is_included FALSE)
            endif()
            cmake_path(GET parent PARENT_PATH parent)
        endwhile()
        if(is_included)
            list(APPEND files "${file}")
        endif()
    endforeach()
    set(${result} ${files} PARENT_SCOPE)
endfunction()

# The names of the generated files, the same as cpp_module_name in the compiler
function(cz_find_module_names result library folder)
    set(names)
    foreach(file IN LISTS ARGN)
        cmake_path(RELATIVE_PATH file BASE_DIRECTORY "${folder}" OUTPUT_VARIABLE name)
        cmake_path(REMOVE_EXTENSION name LAST_ONLY)
        if(library)
            string(PREPEND name "${library}/")
        endif()
        string(REPLACE "/" "__" name "${name}")
        string(REGEX REPLACE "[^A-Za-z0-9_]" "_" name "${name}")
        list(APPEND names "${name}")
    endforeach()
    set(${result} ${names} PARENT_SCOPE)
endfunction()

# Transpile the files to a folder, and set result to everything that has to be compiled
function(cz_transpile result name)
    cmake_parse_arguments(PARSE_ARGV 2 ARG "" "" "FLAGS;DEPENDS;MODULES")
    set(out_dir "${CMAKE_CURRENT_BINARY_DIR}/${name}.generated")
    get_property(std_dir GLOBAL PROPERTY CZ_STD_DIR)

    # All modules in the standard library are included, to not have to look for imports in the files. The ones that aren't used are empty.
    file(GLOB std_files CONFIGURE_DEPENDS "${std_dir}/*.cz")
    cz_find_module_names(std_modules std "${std_dir}" ${std_files})
    set(modules ${ARG_MODULES} ${std_modules})
    list(REMOVE_DUPLICATES modules)
    set(generated)
    foreach(module IN LISTS modules)
        list(APPEND generated "${out_dir}/${module}.cpp" "${out_dir}/${module}.hpp")
    endforeach()
    if("--tests" IN_LIST ARG_FLAGS)
        list(APPEND generated "${out_dir}/cz_test.hpp" "${out_dir}/cz_test_main.cpp")
    endif()

    # Unchanged files are not written, so their timestamps can't tell if the transpiler is up to date. The stamp does that instead.
    set(stamp "${out_dir}/transpiled.stamp")

    # in a file since there is a limit to how long a command can be
    list(JOIN modules "," module_names)
    set(arguments --modules "${module_names}" --std "${std_dir}" -o "${out_dir}" --depfile "${stamp}.d" ${ARG_FLAGS})
    list(JOIN arguments "\n" arguments)
    set(arguments_file "${out_dir}/arguments.txt")
    file(CONFIGURE OUTPUT "${arguments_file}" CONTENT "${arguments}\n" @ONLY)

    # the compiler tells which files that are embedded with #embed
    add_custom_command(
        OUTPUT ${stamp}
        BYPRODUCTS ${generated}
        DEPENDS cz_compiler ${ARG_DEPENDS} ${std_files} ${arguments_file}
        DEPFILE "${stamp}.d"
        COMMAND cz_compiler "@${arguments_file}"
        COMMAND ${CMAKE_COMMAND} -E touch ${stamp}
        COMMENT "Transpiling ${name}"
        VERBATIM
    )
    set_source_files_properties(${generated} PROPERTIES GENERATED TRUE)
    set(${result} ${generated} ${stamp} PARENT_SCOPE)
endfunction()

# What is the same for executables and libraries
macro(cz_add_targets function name)
    cmake_parse_arguments(ARG "" "ALLOW_ERRORS;DANGLING;DOC_DIR;IMPORT_NAME" "LIBRARIES" ${ARGN})
    list(LENGTH ARG_UNPARSED_ARGUMENTS folder_count)
    if(folder_count GREATER 1)
        message(FATAL_ERROR "${function}(${name}) doesn't know what this is: ${ARG_UNPARSED_ARGUMENTS}")
    endif()
    if(NOT ARG_ALLOW_ERRORS)
        set(ARG_ALLOW_ERRORS none)
    endif()
    if(NOT ARG_DANGLING)
        set(ARG_DANGLING stop)
    endif()
    if(NOT ARG_DOC_DIR)
        set(ARG_DOC_DIR doc)
    endif()

    set(folder "${CMAKE_CURRENT_SOURCE_DIR}")
    if(folder_count EQUAL 1)
        set(folder "${ARG_UNPARSED_ARGUMENTS}")
        cmake_path(ABSOLUTE_PATH folder BASE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" NORMALIZE)
        string(REGEX REPLACE "(.)/$" "\\1" folder "${folder}")
    endif()
    if(NOT IS_DIRECTORY "${folder}")
        message(FATAL_ERROR "${function}(${name}) needs a folder, and there is none at ${folder}")
    endif()
    cz_find_files(files "${folder}")
    if(NOT files)
        message(FATAL_ERROR "${function}(${name}) can't find any .cz files in ${folder}")
    endif()

    set(library_name)
    if("${function}" STREQUAL "cz_add_library")
        get_property(std_dir GLOBAL PROPERTY CZ_STD_DIR)
        if(ARG_IMPORT_NAME)
            set(library_name "${ARG_IMPORT_NAME}")
        else()
            string(MAKE_C_IDENTIFIER "${name}" library_name)
        endif()
        if("${folder}/" STREQUAL "${std_dir}/" OR "${folder}" STREQUAL "${std_dir}")
            set(library_name std)
        elseif(library_name STREQUAL "std" OR NOT library_name MATCHES "^[A-Za-z_][A-Za-z0-9_]*$")
            message(FATAL_ERROR "${function}(${name}) can't be imported as ${library_name}, use IMPORT_NAME to change it")
        endif()
    elseif(ARG_IMPORT_NAME)
        message(FATAL_ERROR "${function}(${name}) can't have a IMPORT_NAME, only a library can be imported")
    endif()

    # for the compiler, files after --root are relative to it
    set(root --root "${folder}")
    if(library_name)
        list(APPEND root --library-name "${library_name}")
    endif()
    set(flags --allow-errors ${ARG_ALLOW_ERRORS} --dangling ${ARG_DANGLING} ${root} ${files})
    set(uses)
    set(depends ${files})
    cz_find_module_names(modules "${library_name}" "${folder}" ${files})
    set(library_modules)
    foreach(library IN LISTS ARG_LIBRARIES)
        get_property(is_library GLOBAL PROPERTY "CZ_uses_${library}" SET)
        if(NOT is_library)
            message(FATAL_ERROR "${function}(${name}) can't find the library ${library}, it needs to be added with cz_add_library before this")
        endif()
        foreach(variable IN ITEMS uses depends library_modules)
            get_property(from_library GLOBAL PROPERTY "CZ_${variable}_${library}")
            list(APPEND ${variable} ${from_library})
        endforeach()
    endforeach()

    cmake_path(ABSOLUTE_PATH ARG_DOC_DIR BASE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}" NORMALIZE)
    get_property(other GLOBAL PROPERTY "CZ_DOC_${ARG_DOC_DIR}")
    if(other)
        message(FATAL_ERROR "${function}(${name}) would write its documentation to the same folder as ${other}, use DOC_DIR to change it: ${ARG_DOC_DIR}")
    endif()
    set_property(GLOBAL PROPERTY "CZ_DOC_${ARG_DOC_DIR}" ${name})
endmacro()

# The targets for documentation and tests
function(cz_add_doc_and_test name)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "DOC_DIR" "FLAGS;DEPENDS;MODULES;LIBRARY_MODULES")
    get_property(std_dir GLOBAL PROPERTY CZ_STD_DIR)

    set(arguments --std "${std_dir}" --doc "${ARG_DOC_DIR}" --doc-title "${name}" ${ARG_FLAGS})
    list(JOIN arguments "\n" arguments)
    set(arguments_file "${CMAKE_CURRENT_BINARY_DIR}/${name}.generated/doc_arguments.txt")
    file(CONFIGURE OUTPUT "${arguments_file}" CONTENT "${arguments}\n" @ONLY)
    # always runs, but it only writes the pages that are different
    add_custom_target(${name}-doc
        COMMAND cz_compiler "@${arguments_file}"
        COMMENT "Generating documentation for ${name}"
        VERBATIM
    )

    list(TRANSFORM ARG_MODULES APPEND "_examples" OUTPUT_VARIABLE examples)
    cz_transpile(sources ${name}-test FLAGS --tests ${ARG_FLAGS} DEPENDS ${ARG_DEPENDS} MODULES ${ARG_MODULES} ${ARG_LIBRARY_MODULES} ${examples})
    add_executable(${name}-test ${sources})
    # its own headers first, since they aren't the same as the ones in the other target
    target_include_directories(${name}-test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${name}-test.generated" $<TARGET_PROPERTY:${name},INCLUDE_DIRECTORIES>)
    target_sources(${name}-test PRIVATE $<FILTER:$<TARGET_PROPERTY:${name},SOURCES>,EXCLUDE,[.]generated/[^/]*$>)
    target_link_libraries(${name}-test PRIVATE $<TARGET_PROPERTY:${name},LINK_LIBRARIES>)
    target_compile_definitions(${name}-test PRIVATE $<TARGET_PROPERTY:${name},COMPILE_DEFINITIONS>)
    target_compile_options(${name}-test PRIVATE $<TARGET_PROPERTY:${name},COMPILE_OPTIONS>)
    target_link_options(${name}-test PRIVATE $<TARGET_PROPERTY:${name},LINK_OPTIONS>)
    target_compile_features(${name}-test PRIVATE cxx_std_20)
    add_test(NAME ${name}-test COMMAND ${name}-test)
endfunction()

# The cz code in the library is compiled again, so everything that the library is compiled with is needed and not only what is public. Linking
# to it is for the C++ code in it.
function(cz_link_libraries name visibility)
    foreach(library IN LISTS ARGN)
        target_link_libraries(${name} ${visibility} ${library})
        target_include_directories(${name} PRIVATE $<TARGET_PROPERTY:${library},INCLUDE_DIRECTORIES>)
        target_compile_definitions(${name} PRIVATE $<TARGET_PROPERTY:${library},COMPILE_DEFINITIONS>)
    endforeach()
endfunction()

function(cz_add_executable name)
    cz_add_targets(cz_add_executable ${name} ${ARGN})
    cz_transpile(sources ${name} FLAGS ${flags} ${uses} DEPENDS ${depends} MODULES ${modules} ${library_modules})
    add_executable(${name} ${sources})
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/${name}.generated")
    target_compile_features(${name} PRIVATE cxx_std_20)
    # f-strings and the convert module use libfmt
    target_link_libraries(${name} PRIVATE external::fmt)
    cz_link_libraries(${name} PRIVATE ${ARG_LIBRARIES})
    cz_add_doc_and_test(${name} DOC_DIR "${ARG_DOC_DIR}" FLAGS ${flags} ${uses} DEPENDS ${depends} MODULES ${modules} LIBRARY_MODULES ${library_modules})
endfunction()

function(cz_add_library name)
    cz_add_targets(cz_add_library ${name} ${ARGN})
    cz_transpile(sources ${name} FLAGS --library ${flags} ${uses} DEPENDS ${depends} MODULES ${modules} ${library_modules})
    add_library(${name} STATIC ${sources})
    target_include_directories(${name} PUBLIC "${CMAKE_CURRENT_BINARY_DIR}/${name}.generated")
    target_compile_features(${name} PUBLIC cxx_std_20)
    target_link_libraries(${name} PUBLIC external::fmt)
    cz_link_libraries(${name} PUBLIC ${ARG_LIBRARIES})
    if(MSVC)
        # about the files for modules that aren't used
        set_target_properties(${name} PROPERTIES STATIC_LIBRARY_OPTIONS /ignore:4221)
    endif()
    # also what the library uses, that is everything that is needed to compile the files
    set(own_uses ${root})
    foreach(file IN LISTS files)
        list(APPEND own_uses --uses "${file}")
    endforeach()
    set_property(GLOBAL PROPERTY "CZ_uses_${name}" ${own_uses} ${uses})
    set_property(GLOBAL PROPERTY "CZ_depends_${name}" ${depends})
    set_property(GLOBAL PROPERTY "CZ_library_modules_${name}" ${modules} ${library_modules})
    cz_add_doc_and_test(${name} DOC_DIR "${ARG_DOC_DIR}" FLAGS ${flags} ${uses} DEPENDS ${depends} MODULES ${modules} LIBRARY_MODULES ${library_modules})
endfunction()
