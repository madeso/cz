# Build a sample and check that it prints what is in expected.txt
function(add_sample folder)
    string(REPLACE "/" "_" name "sample_${folder}")
    cz_add_executable(${name} ${folder} DOC_DIR doc/${name} ${ARGN})
    target_link_libraries(${name} PRIVATE cz_project_warnings)
    set_target_properties(${name} ${name}-doc ${name}-test PROPERTIES FOLDER "Samples")
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND}
            -DPROGRAM=$<TARGET_FILE:${name}>
            -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/${folder}/expected.txt
            -DEXPECTED_ERROR=${CMAKE_CURRENT_SOURCE_DIR}/${folder}/expected_error.txt
            -P ${PROJECT_SOURCE_DIR}/data/cmake/CheckOutput.cmake
    )
endfunction()

add_sample(01_hello_world)
add_sample(02_fibonacci)
add_sample(03_shapes)
add_sample(04_modules)
add_sample(05_pipeline)
add_sample(06_anonymous_structs)
add_sample(07_allow_errors ALLOW_ERRORS all)
add_sample(08_use_sections)
add_sample(09_extend)
add_sample(10_typedefs)
add_sample(11_struct_functions)
add_sample(12_optional)
add_sample(13_named_arguments)
add_sample(14_pointers DANGLING ignore)
add_sample(15_parent_pointers)
add_sample(16_static_functions)
add_sample(17_arrays_and_dictionaries)
add_sample(18_missing_index)
add_sample(19_loops)
add_sample(20_traits)
add_sample(21_macros)
add_sample(22_string_formatting)
add_sample(23_multiline_strings)
add_sample(24_nullish)
add_sample(25_enums_and_switches)
add_sample(26_int_types)
add_sample(27_switch_expressions)
add_sample(28_function_values)
add_sample(29_sequences)
add_sample(30_documentation)
add_sample(31_default_values)
add_sample(32_interfaces)
add_sample(33_tuples)
add_sample(34_tests)
add_sample(36_imports)
add_sample(37_number_types)
add_sample(38_overloads)
add_sample(39_embed)

# A library with C++ code in it, that is used from both cz and C++. The tests of it are run by sample_35_shapes-test.
cz_add_library(sample_35_shapes 35_library/shapes IMPORT_NAME shapes DOC_DIR doc/sample_35_shapes)
target_sources(sample_35_shapes PRIVATE 35_library/shapes/cpp/round.cc)
target_include_directories(sample_35_shapes PRIVATE 35_library/shapes/cpp)
target_link_libraries(sample_35_shapes PRIVATE cz_project_warnings)
set_target_properties(sample_35_shapes sample_35_shapes-doc sample_35_shapes-test PROPERTIES FOLDER "Samples")
add_sample(35_library/program LIBRARIES sample_35_shapes)

add_executable(sample_35_from_cpp 35_library/from_cpp.cc)
target_link_libraries(sample_35_from_cpp PRIVATE sample_35_shapes cz_project_warnings)
set_target_properties(sample_35_from_cpp PROPERTIES FOLDER "Samples")
add_test(NAME sample_35_from_cpp COMMAND sample_35_from_cpp)
set_tests_properties(sample_35_from_cpp PROPERTIES PASS_REGULAR_EXPRESSION "the area is 13")

# The documentation isn't built with everything else
add_test(NAME sample_35_documentation COMMAND ${CMAKE_COMMAND} --build ${PROJECT_BINARY_DIR} --config $<CONFIG> --target sample_35_shapes-doc)
set_tests_properties(sample_35_documentation PROPERTIES RUN_SERIAL TRUE)

# Another project that uses the repo as a submodule. This builds the compiler again, so it is slow, use `ctest -E external_project` to skip it.
add_test(NAME external_project
    COMMAND ${CMAKE_CTEST_COMMAND}
        --build-and-test ${CMAKE_CURRENT_SOURCE_DIR}/external_project ${CMAKE_CURRENT_BINARY_DIR}/external_project/$<CONFIG>
        --build-generator ${CMAKE_GENERATOR}
        --build-config $<CONFIG>
        --build-options
            -DCZ_DIR=${PROJECT_SOURCE_DIR}
            -DCZ_LANGUAGE_SERVER=OFF
            -DFETCHCONTENT_SOURCE_DIR_FMT=${fmt_SOURCE_DIR}
            -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
            -DCMAKE_BUILD_TYPE=$<CONFIG>
        --test-command ${CMAKE_CTEST_COMMAND} -C $<CONFIG> --output-on-failure
)
