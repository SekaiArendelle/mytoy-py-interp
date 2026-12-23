# Each source supplies its own main; new tests are picked up on rebuild.
file(GLOB test_sources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
foreach(test_source IN LISTS test_sources)
    get_filename_component(test_name "${test_source}" NAME_WE)
    set(test_target "mytoy-test-${test_name}")
    add_executable("${test_target}" "${test_source}")
    target_link_libraries("${test_target}" PRIVATE mytoy)
    add_test(NAME "${test_name}" COMMAND "${test_target}")
endforeach()

if(MYTOY_BUILD_CLI)
    add_test(NAME cli
        COMMAND "${CMAKE_COMMAND}"
            "-DCLI=$<TARGET_FILE:mytoy-py>"
            "-DTEST_DIR=${CMAKE_CURRENT_BINARY_DIR}/cli-fixtures"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cli.cmake")
endif()
