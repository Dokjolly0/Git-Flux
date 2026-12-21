# gf_llm_worker: GitFlux's local inference process (Phase 7, task 7.5), built on a pinned llama.cpp.
#
# A project of its own: the desktop build never downloads or compiles llama.cpp. The release workflow builds
# it per platform and publishes it apart from the application (tag llm-worker-v*); GitFlux pins URL, size and
# SHA-256 of each package in its catalog.
#
#   cmake -S tools/llm_worker -B build/llm-worker -G Ninja -DCMAKE_BUILD_TYPE=Release
#   cmake --build build/llm-worker -j4
#
# Offline or with a local checkout: -DFETCHCONTENT_SOURCE_DIR_LLAMA_CPP=/path/to/llama.cpp (same commit).
cmake_minimum_required(VERSION 3.24)
project(gf_llm_worker LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# No C++ modules here or in llama.cpp: without this CMake scans every source with clang-scan-deps, which is a
# separate package on Linux distributions and slows every build
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
if(CMAKE_C_COMPILER_ID MATCHES "Clang" AND WIN32)
    # clang 22 makes this an error in C; ggml's x86 code passes block pointers to _mm_prefetch, whose Windows
    # declaration takes const char* (llama.cpp b8681)
    string(APPEND CMAKE_C_FLAGS " -Wno-error=incompatible-pointer-types")
endif()
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# llama.cpp tag b8681, the version measured in task 7.4a (docs/performance/phase7-models.md)
set(GF_LLAMA_CPP_COMMIT 506200cf8b5c8419ce97d16dc8c50f4634e21ebe)

option(GF_LLM_CPU_VARIANTS "Build every x86 CPU variant as a module loaded at run time (release packages)" OFF)
# ggml's own thread pool, not OpenMP: on an idle machine it read the prompt 13-19% faster than LLVM's libomp and
# also beat GCC's libgomp; OpenMP won only on a busy machine (tasks 7.5d and 7.6). It also keeps the packages free
# of an extra runtime. A cache default: -DGGML_OPENMP=ON still builds with OpenMP for measurements.
set(GGML_OPENMP OFF CACHE BOOL "Use OpenMP for ggml's CPU threads")

# Only the library: no server, tools, examples, tests or network code
set(LLAMA_BUILD_COMMON OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_TOOLS OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(LLAMA_BUILD_SERVER OFF CACHE BOOL "" FORCE)
set(LLAMA_OPENSSL OFF CACHE BOOL "" FORCE)
# GPU (task 7.9): Vulkan on Linux and Windows, Metal on macOS. With GF_LLM_CPU_VARIANTS Vulkan is one more module
# next to the CPU ones: without a Vulkan driver or loader it does not load and the processor remains. CUDA is
# never built: its libraries would weigh hundreds of MB for NVIDIA cards only.
option(GF_LLM_GPU "Build the GPU backend: Vulkan, or Metal on macOS" OFF)
set(GGML_CUDA OFF CACHE BOOL "" FORCE)
if(GF_LLM_GPU AND APPLE)
    set(GGML_VULKAN OFF CACHE BOOL "" FORCE)
    set(GGML_METAL ON CACHE BOOL "" FORCE)
    set(GGML_METAL_EMBED_LIBRARY ON CACHE BOOL "" FORCE) # the shaders inside the binary: one file to ship
elseif(GF_LLM_GPU)
    set(GGML_VULKAN ON CACHE BOOL "" FORCE)
    set(GGML_METAL OFF CACHE BOOL "" FORCE)
else()
    set(GGML_VULKAN OFF CACHE BOOL "" FORCE)
    set(GGML_METAL OFF CACHE BOOL "" FORCE)
endif()
if(GF_LLM_CPU_VARIANTS)
    set(BUILD_SHARED_LIBS ON CACHE BOOL "" FORCE)
    set(GGML_BACKEND_DL ON CACHE BOOL "" FORCE)
    set(GGML_CPU_ALL_VARIANTS ON CACHE BOOL "" FORCE)
    set(GGML_NATIVE OFF CACHE BOOL "" FORCE)
    # Every library finds the others next to itself, also in the build folder: a RUNPATH to the build folder
    # would hide a library missing from the package while that folder exists (task 7.5d)
    set(CMAKE_BUILD_WITH_INSTALL_RPATH ON)
    if(APPLE)
        set(CMAKE_INSTALL_RPATH "@loader_path")
    else()
        set(CMAKE_INSTALL_RPATH "$ORIGIN")
    endif()
else()
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
endif()

include(FetchContent)
FetchContent_Declare(llama_cpp
        GIT_REPOSITORY https://github.com/ggml-org/llama.cpp.git
        GIT_TAG ${GF_LLAMA_CPP_COMMIT}
)
FetchContent_MakeAvailable(llama_cpp)

set(GF_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../..)
add_executable(gf_llm_worker
        main.cpp
        ${GF_ROOT}/src/core/modules/ai/bl/local_engine_protocol.cpp
)
target_include_directories(gf_llm_worker PRIVATE ${GF_ROOT}/src)
target_link_libraries(gf_llm_worker PRIVATE llama ggml)
if(GF_LLM_CPU_VARIANTS)
    target_compile_definitions(gf_llm_worker PRIVATE GF_LLM_BACKEND_DL)
    # Next to libllama, libggml and the libggml-cpu-* variants, as in the package
    set_target_properties(gf_llm_worker PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)
endif()
if(MSVC)
    target_compile_options(gf_llm_worker PRIVATE /W4 /utf-8)
else()
    target_compile_options(gf_llm_worker PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Checks: `ctest --test-dir build/llm-worker`. The ones that load a model run when GF_LLM_TEST_MODEL names a
# Qwen3 GGUF (docs/performance/phase7-models.md) and are skipped otherwise.
include(CTest)
if(BUILD_TESTING)
    set(GF_WORKER_TESTS ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    function(gf_worker_test name expect exit_code)
        add_test(NAME worker.${name}
                COMMAND ${CMAKE_COMMAND} -DWORKER=$<TARGET_FILE:gf_llm_worker> -DREQUEST=${GF_WORKER_TESTS}/${name}.json
                        "-DEXPECT=${expect}" -DEXIT=${exit_code} -P ${GF_WORKER_TESTS}/worker_test.cmake)
        set_tests_properties(worker.${name} PROPERTIES SKIP_RETURN_CODE 77)
    endfunction()
    include(${GF_WORKER_TESTS}/cases.cmake)
endif()
