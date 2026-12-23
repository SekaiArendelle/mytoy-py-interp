cmake_minimum_required(VERSION 3.25)

if(NOT DEFINED CLI OR NOT EXISTS "${CLI}")
    message(FATAL_ERROR "CLI must name the built interpreter executable")
endif()
if(NOT DEFINED TEST_DIR)
    message(FATAL_ERROR "TEST_DIR must name the CLI fixture directory")
endif()

file(MAKE_DIRECTORY "${TEST_DIR}")
# Spaces in the filename catch accidental argument splitting.
set(source_file "${TEST_DIR}/source input.py")
file(WRITE "${source_file}" "print(6 * 7)\n")
set(missing_file "${TEST_DIR}/missing.py")
file(REMOVE "${missing_file}")

function(check_cli name expected_status stdout_pattern stderr_pattern)
    execute_process(
        COMMAND "${CLI}" ${ARGN}
        INPUT_FILE "${source_file}"
        OUTPUT_VARIABLE stdout
        ERROR_VARIABLE stderr
        RESULT_VARIABLE status
        TIMEOUT 10)
    # Normalize Windows streams without masking other output differences.
    string(REPLACE "\r\n" "\n" stdout "${stdout}")
    string(REPLACE "\r\n" "\n" stderr "${stderr}")
    if(NOT "${status}" STREQUAL "${expected_status}"
       OR NOT "${stdout}" MATCHES "${stdout_pattern}"
       OR NOT "${stderr}" MATCHES "${stderr_pattern}")
        message(FATAL_ERROR
            "${name}: status=[${status}], stdout=[${stdout}], stderr=[${stderr}]")
    endif()
endfunction()

check_cli(help 0 "^Usage: mytoy-py .*--help[^\n]*\n$" "^$" --help)
check_cli(stdin_default 0 "^42\n$" "^$")
check_cli(stdin_explicit 0 "^42\n$" "^$" -)
check_cli(file 0 "^42\n$" "^$" "${source_file}")
check_cli(fibonacci 0 "^0\n1\n1\n2\n3\n5\n8\n13\n21\n34\n$" "^$"
          "${CMAKE_CURRENT_LIST_DIR}/../examples/fibonacci.py")
check_cli(command 0 "^43\n$" "^$" -c "print(43)")
check_cli(missing_command 1 "^$" "^mytoy-py: -c requires exactly one source argument\n$" -c)
check_cli(unknown_option 1 "^$" "^mytoy-py: unknown option: --unknown\n$" --unknown)
check_cli(missing_file 1 "^$" "^mytoy-py: cannot open source file: .+\n$" "${missing_file}")
check_cli(syntax_error 1 "^$" "^mytoy-py: .+\n$" -c "print(")
check_cli(runtime_error 1 "^$" "^mytoy-py: .+\n$" -c "print(undefined_name)")

# Check mode must parse all input, never execute it, and work with every selector.
check_cli(check_help 0 "^Usage: mytoy-py .*--check.*--help[^\n]*\n$" "^$" --check --help)
check_cli(check_command 0 "^$" "^$" --check -c "print(43)")
check_cli(check_lazy_import 0 "^$" "^$" --check -c "lazy import example")
check_cli(check_invalid_lazy_import 1 "^$" "^mytoy-py: .+\n$" --check -c "lazy import")
check_cli(unpack_comprehension 0 "^\\[1, 2, 3\\]\n$" "^$" -c "print([*row for row in [[1, 2], [], [3]]])")
check_cli(check_runtime_error 0 "^$" "^$" --check -c "print(undefined_name)")
check_cli(check_syntax_error 1 "^$" "^mytoy-py: .+\n$" --check -c "print(")
check_cli(check_missing_command 1 "^$" "^mytoy-py: -c requires exactly one source argument\n$" --check -c)
check_cli(check_missing_file 1 "^$" "^mytoy-py: cannot open source file: .+\n$" --check "${missing_file}")
check_cli(check_unknown_option 1 "^$" "^mytoy-py: unknown option: --unknown\n$" --check --unknown)
check_cli(check_after_selector 1 "^$" "^mytoy-py: .+\n$" -c "print(43)" --check)

# A side effect before a runtime error catches accidental execution in check mode.
file(WRITE "${source_file}" "print(42)\nprint(undefined_name)\n")
check_cli(check_stdin_default 0 "^$" "^$" --check)
check_cli(check_stdin_explicit 0 "^$" "^$" --check -)
check_cli(check_file 0 "^$" "^$" --check "${source_file}")

file(WRITE "${source_file}" "print(42)\nprint(\n")
check_cli(check_invalid_stdin_default 1 "^$" "^mytoy-py: .+\n$" --check)
check_cli(check_invalid_stdin_explicit 1 "^$" "^mytoy-py: .+\n$" --check -)
check_cli(check_invalid_file 1 "^$" "^mytoy-py: .+\n$" --check "${source_file}")
