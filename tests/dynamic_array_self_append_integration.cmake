if(NOT DEFINED VEX_EXECUTABLE OR NOT DEFINED SOURCE_FILE OR NOT DEFINED BACKEND)
    message(FATAL_ERROR "VEX_EXECUTABLE, SOURCE_FILE, and BACKEND are required")
endif()

set(expected_output "4\n5\n10\n8\n4\n3\n9\n9\n8\n4\n11\n99\n8\n4\n77\n1\n8\n")
if(BACKEND STREQUAL "llvm")
    if(NOT DEFINED LLVM_CLANG)
        message(FATAL_ERROR "LLVM_CLANG is required for the LLVM self-append test")
    endif()
    execute_process(
        COMMAND "${CMAKE_COMMAND}" -E env "VEX_LLVM_CC=${LLVM_CLANG}"
            "${VEX_EXECUTABLE}" run-llvm "${SOURCE_FILE}"
        RESULT_VARIABLE run_status
        OUTPUT_VARIABLE run_output
        ERROR_VARIABLE run_error
    )
elseif(BACKEND STREQUAL "c")
    execute_process(
        COMMAND "${VEX_EXECUTABLE}" run-c "${SOURCE_FILE}"
        RESULT_VARIABLE run_status
        OUTPUT_VARIABLE run_output
        ERROR_VARIABLE run_error
    )
else()
    message(FATAL_ERROR "Unsupported BACKEND: ${BACKEND}")
endif()

if(NOT run_status EQUAL 0)
    message(FATAL_ERROR "${BACKEND} self-append program failed (${run_status}):\n${run_output}\n${run_error}")
endif()
if(NOT "${run_output}" STREQUAL "${expected_output}")
    message(FATAL_ERROR "${BACKEND} self-append output mismatch.\nExpected:\n${expected_output}\nActual:\n${run_output}\nError:\n${run_error}")
endif()
