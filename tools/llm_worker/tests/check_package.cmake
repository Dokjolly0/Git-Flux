# Runs the checks of cases.cmake against a packaged worker (task 7.5d), without configuring the build:
#
#   cmake -DWORKER=<extracted folder>/gf_llm_worker[.exe] [-DMODEL=<Qwen3 GGUF>] -P tools/llm_worker/tests/check_package.cmake
#
# Without MODEL the checks that load a model are skipped; the release workflow always gives one.
cmake_minimum_required(VERSION 3.24)
if(NOT DEFINED WORKER OR NOT EXISTS "${WORKER}")
    message(FATAL_ERROR "WORKER must name the packaged gf_llm_worker")
endif()
if(DEFINED MODEL AND NOT MODEL STREQUAL "")
    set(ENV{GF_LLM_TEST_MODEL} "${MODEL}")
else()
    unset(ENV{GF_LLM_TEST_MODEL})
endif()

set(GF_WORKER_TESTS "${CMAKE_CURRENT_LIST_DIR}")
set(failed 0)
set(skipped 0)
function(gf_worker_test name expect exit_code)
    execute_process(COMMAND "${CMAKE_COMMAND}" "-DWORKER=${WORKER}" "-DREQUEST=${GF_WORKER_TESTS}/${name}.json"
                            "-DEXPECT=${expect}" "-DEXIT=${exit_code}" -P "${GF_WORKER_TESTS}/worker_test.cmake"
                    RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(code EQUAL 77)
        message("skip ${name}")
        math(EXPR skipped "${skipped} + 1")
        set(skipped ${skipped} PARENT_SCOPE)
    elseif(code EQUAL 0)
        message("ok   ${name}")
    else()
        message("FAIL ${name}\n${out}${err}")
        math(EXPR failed "${failed} + 1")
        set(failed ${failed} PARENT_SCOPE)
    endif()
endfunction()
include("${GF_WORKER_TESTS}/cases.cmake")
if(failed GREATER 0)
    message(FATAL_ERROR "${failed} check(s) failed")
endif()
message("all checks passed (${skipped} skipped)")
