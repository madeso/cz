# -----------------------------------------------------------------------------
# ast generator
add_executable(generate_ast src/generate_ast.cc)
target_link_libraries(generate_ast
    PRIVATE cz_project_options cz_project_warnings external::fmt external::exit_codes
)


# -----------------------------------------------------------------------------
# generate the ast
set(AST_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/generated/cz_ast.cc")
set(AST_HEADER "${CMAKE_CURRENT_BINARY_DIR}/generated/cz_ast.h")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
add_custom_command(
    OUTPUT ${AST_SOURCE} ${AST_HEADER}
    DEPENDS generate_ast
    COMMAND generate_ast ${AST_SOURCE} ${AST_HEADER}
    COMMENT "Generating ast"
)


# -----------------------------------------------------------------------------
# main library
set(cz_src
    src/cz/analysis.cc src/cz/analysis.h
    src/cz/ast.cc src/cz/ast.h
    src/cz/checker.cc src/cz/checker.h
    src/cz/completion.cc src/cz/completion.h
    src/cz/constant.cc src/cz/constant.h
    src/cz/cpp_generator.cc src/cz/cpp_generator.h
    src/cz/cpp_names.cc src/cz/cpp_names.h
    src/cz/documentation.cc src/cz/documentation.h
    src/cz/errorhandler.cc src/cz/errorhandler.h
    src/cz/file.cc src/cz/file.h
    src/cz/format.cc src/cz/format.h
    src/cz/ints.h
    src/cz/json.cc src/cz/json.h
    src/cz/language_server.cc src/cz/language_server.h
    src/cz/listener.h
    src/cz/macros.cc src/cz/macros.h
    src/cz/markdown.cc src/cz/markdown.h
    src/cz/modules.cc src/cz/modules.h
    src/cz/parser.cc src/cz/parser.h
    src/cz/printhandler.cc src/cz/printhandler.h
    src/cz/program.h
    src/cz/refactor.cc src/cz/refactor.h
    src/cz/scanner.cc src/cz/scanner.h
    src/cz/source.cc src/cz/source.h
    src/cz/source_code.cc src/cz/source_code.h
    src/cz/syntax.h
    src/cz/token.cc src/cz/token.h
    src/cz/tokentype.h
    src/cz/test_runner.cc src/cz/test_runner.h
    src/cz/type.cc src/cz/type.h
    src/cz/unnamed.cc src/cz/unnamed.h
    src/cz/workspace.cc src/cz/workspace.h
)
add_library(libcz STATIC ${cz_src} ${AST_SOURCE} ${AST_HEADER})
set_target_properties(libcz PROPERTIES PREFIX "")
target_include_directories(libcz
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_BINARY_DIR}/generated
)
target_link_libraries(libcz
    PUBLIC cz_project_options external::fmt
    PRIVATE cz_project_warnings
)
source_group("generated" FILES ${AST_SOURCE} ${AST_HEADER})
add_library(cz::libcz ALIAS libcz)


# -----------------------------------------------------------------------------
# command line
add_executable(cz_compiler src/main.cc)
target_link_libraries(cz_compiler
    PRIVATE cz::libcz cz_project_warnings external::exit_codes
)
target_compile_definitions(cz_compiler
    PRIVATE CZ_STD_DIR="${CMAKE_CURRENT_SOURCE_DIR}/std"
)

# A program of its own, so the compiler can be built while a editor is open.
if(CZ_LANGUAGE_SERVER)
    find_package(Threads REQUIRED)
    add_executable(cz_language_server src/language_server.cc)
    target_link_libraries(cz_language_server
        PRIVATE cz::libcz cz_project_warnings external::exit_codes Threads::Threads
    )
    target_compile_definitions(cz_language_server
        PRIVATE CZ_STD_DIR="${CMAKE_CURRENT_SOURCE_DIR}/std"
    )
endif()


if(NOT CZ_TESTS)
    return()
endif()


# -----------------------------------------------------------------------------
# unit test
add_executable(cz_test
    src/cz/test.cc src/cz/test.h
    src/cz/checker.test.cc
    src/cz/cpp_generator.test.cc
    src/cz/documentation.test.cc
    src/cz/file.test.cc
    src/cz/format.test.cc
    src/cz/json.test.cc
    src/cz/language_server.test.cc
    src/cz/macros.test.cc
    src/cz/modules.test.cc
    src/cz/parser.test.cc
    src/cz/printhandler.test.cc
    src/cz/scanner.test.cc
    src/cz/unnamed.test.cc
)
target_link_libraries(cz_test
    PRIVATE cz::libcz cz_project_warnings external::catch catchy::catchy
)
target_compile_definitions(cz_test
    PRIVATE CZ_STD_DIR="${CMAKE_CURRENT_SOURCE_DIR}/std"
)
add_test(NAME unit COMMAND cz_test)


# -----------------------------------------------------------------------------
# examples and documentation in the standard library

# Build the examples in the documentation of a module and run them, they stop if a #assert isn't true
function(add_std_examples module)
    set(name "examples_${module}")
    cz_add_executable(${name} std/${module}.cz EXAMPLES ${ARGN})
    target_link_libraries(${name} PRIVATE cz_project_warnings)
    set_target_properties(${name} PROPERTIES FOLDER "Examples")
    add_test(NAME ${name} COMMAND ${name})
endfunction()

add_std_examples(array)
add_std_examples(convert)
add_std_examples(dictionary MODULES array)
add_std_examples(memory)
add_std_examples(optional MODULES nullish)
add_std_examples(random MODULES array convert)
add_std_examples(sequence MODULES array dictionary memory nullish optional)
add_std_examples(template MODULES array)

file(GLOB std_files CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/std/*.cz)
set(std_pages "${PROJECT_SOURCE_DIR}/web/standard library")

# Update the pages on the site. They are in git, since the site is built without the compiler.
add_custom_target(site_documentation
    COMMAND cz_compiler --doc ${std_pages} --doc-format hugo --doc-title "Standard library" ${std_files}
    COMMENT "Generating documentation for the site"
    VERBATIM
)
add_test(NAME site_documentation
    COMMAND ${CMAKE_COMMAND}
        -DCOMPILER=$<TARGET_FILE:cz_compiler>
        "-DFILES=${std_files}"
        -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/documentation
        -DEXPECTED=${std_pages}
        -P ${PROJECT_SOURCE_DIR}/data/cmake/CheckDocumentation.cmake
)
