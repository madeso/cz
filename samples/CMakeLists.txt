# Build a sample and check that it prints what is in expected.txt
function(add_sample folder)
    set(name "sample_${folder}")
    cz_add_executable(${name} ${folder}/main.cz ${ARGN})
    target_link_libraries(${name} PRIVATE cz_project_warnings)
    set_target_properties(${name} PROPERTIES FOLDER "Samples")
    add_test(NAME ${name}
        COMMAND ${CMAKE_COMMAND}
            -DPROGRAM=$<TARGET_FILE:${name}>
            -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/${folder}/expected.txt
            -DEXPECTED_ERROR=${CMAKE_CURRENT_SOURCE_DIR}/${folder}/expected_error.txt
            -P ${PROJECT_SOURCE_DIR}/data/cmake/CheckOutput.cmake
    )
endfunction()

add_sample(01_hello_world MODULES io)
add_sample(02_fibonacci MODULES io convert)
add_sample(03_shapes MODULES io convert shapes)
add_sample(04_modules MODULES io convert geometry vector)
add_sample(05_pipeline MODULES io convert)
add_sample(06_anonymous_structs MODULES io convert division)
add_sample(07_allow_errors MODULES io convert ALLOW_ERRORS all)
add_sample(08_use_sections MODULES io convert)
add_sample(09_extend MODULES io convert animals)
add_sample(10_typedefs MODULES io convert array)
add_sample(11_struct_functions MODULES io convert)
add_sample(12_optional MODULES io convert optional memory nullish)
add_sample(13_named_arguments MODULES io convert)
add_sample(14_pointers MODULES io convert memory DANGLING ignore)
add_sample(15_parent_pointers MODULES io convert memory)
add_sample(16_static_functions MODULES io convert memory shapes)
add_sample(17_arrays_and_dictionaries MODULES io convert array dictionary)
add_sample(18_missing_index MODULES io convert array dictionary)
add_sample(19_loops MODULES io convert memory array dictionary)
add_sample(20_traits MODULES io convert array)
add_sample(21_macros MODULES io convert array loops)
add_sample(22_string_formatting MODULES io convert template array)
add_sample(23_multiline_strings MODULES io template array)
add_sample(24_nullish MODULES io memory nullish)
add_sample(25_enums_and_switches MODULES io array)
add_sample(26_int_types MODULES io convert dictionary array template)
add_sample(27_switch_expressions MODULES io array memory)
add_sample(28_function_values MODULES io convert array)
add_sample(29_sequences MODULES io array dictionary memory nullish optional sequence)
add_sample(30_documentation MODULES io temperature)
add_sample(31_default_values MODULES io array settings template)
add_sample(32_interfaces MODULES io memory array shapes template)
add_sample(33_tuples MODULES io memory array template)
add_sample(34_tests MODULES array convert dictionary io memory nullish numbers optional random sequence)
cz_add_executable(sample_30_examples 30_documentation/temperature.cz EXAMPLES)
target_link_libraries(sample_30_examples PRIVATE cz_project_warnings)
set_target_properties(sample_30_examples PROPERTIES FOLDER "Samples")
add_test(NAME sample_30_examples COMMAND sample_30_examples)

# the #test in a program
cz_add_executable(sample_34_run_tests 34_tests/main.cz TESTS)
target_link_libraries(sample_34_run_tests PRIVATE cz_project_warnings)
set_target_properties(sample_34_run_tests PROPERTIES FOLDER "Samples")
add_test(NAME sample_34_run_tests COMMAND sample_34_run_tests)

# Another project that uses the repo as a submodule. This builds the compiler again, so it is slow, use `ctest -E external_project` to skip it.
add_test(NAME external_project
    COMMAND ${CMAKE_CTEST_COMMAND}
        --build-and-test ${CMAKE_CURRENT_SOURCE_DIR}/external_project ${CMAKE_CURRENT_BINARY_DIR}/external_project/$<CONFIG>
        --build-generator ${CMAKE_GENERATOR}
        --build-config $<CONFIG>
        --build-target guess
        --build-options
            -DCZ_DIR=${PROJECT_SOURCE_DIR}
            -DCZ_LANGUAGE_SERVER=OFF
            -DFETCHCONTENT_SOURCE_DIR_FMT=${fmt_SOURCE_DIR}
            -DCMAKE_CXX_COMPILER=${CMAKE_CXX_COMPILER}
            -DCMAKE_BUILD_TYPE=$<CONFIG>
        --test-command ${CMAKE_CTEST_COMMAND} -C $<CONFIG> --output-on-failure
)
