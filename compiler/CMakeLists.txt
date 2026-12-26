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
    src/cz/ast.cc src/cz/ast.h
    src/cz/checker.cc src/cz/checker.h
    src/cz/constant.cc src/cz/constant.h
    src/cz/cpp_generator.cc src/cz/cpp_generator.h
    src/cz/cpp_names.cc src/cz/cpp_names.h
    src/cz/errorhandler.cc src/cz/errorhandler.h
    src/cz/file.cc src/cz/file.h
    src/cz/format.cc src/cz/format.h
    src/cz/ints.h
    src/cz/macros.cc src/cz/macros.h
    src/cz/modules.cc src/cz/modules.h
    src/cz/parser.cc src/cz/parser.h
    src/cz/printhandler.cc src/cz/printhandler.h
    src/cz/program.h
    src/cz/scanner.cc src/cz/scanner.h
    src/cz/source.cc src/cz/source.h
    src/cz/syntax.h
    src/cz/token.cc src/cz/token.h
    src/cz/tokentype.h
    src/cz/type.cc src/cz/type.h
    src/cz/unnamed.cc src/cz/unnamed.h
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


# -----------------------------------------------------------------------------
# unit test
add_executable(cz_test
    src/cz/test.cc src/cz/test.h
    src/cz/checker.test.cc
    src/cz/cpp_generator.test.cc
    src/cz/file.test.cc
    src/cz/format.test.cc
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
add_test(NAME unit COMMAND cz_test)
