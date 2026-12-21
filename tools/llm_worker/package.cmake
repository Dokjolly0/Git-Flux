# Packs a gf_llm_worker build as LocalEngineInstaller installs it (task 7.5d): one flat archive, plain file names,
# regular files only (no links), the worker and the libraries it loads.
#
#   cmake -DBIN=<build>/bin -DOUT=<folder> -DPLATFORM=linux-x64 -DVERSION=1 -P tools/llm_worker/package.cmake
#
# BIN is the folder with gf_llm_worker (the build folder itself for a static build). Writes
# OUT/gf_llm_worker-<VERSION>-<PLATFORM>.tar.gz (.zip for windows-*) and prints its size and SHA-256.
#
# Kept: gf_llm_worker[.exe]; on Linux each shared library under its SONAME (libllama.so.0, copied from the file
# the link points to) and the libggml-cpu-*.so variants; on Windows the DLLs; on macOS the dylibs, if any.
# Dropped: the development links (libllama.so) and the fully versioned names, which nothing loads.
cmake_minimum_required(VERSION 3.24)

foreach(var BIN OUT PLATFORM VERSION)
    if(NOT DEFINED ${var} OR "${${var}}" STREQUAL "")
        message(FATAL_ERROR "${var} is required")
    endif()
endforeach()
if(NOT VERSION MATCHES "^[0-9a-z.-]+$" OR NOT PLATFORM MATCHES "^(linux|windows|macos)-(x64|arm64)$")
    message(FATAL_ERROR "VERSION or PLATFORM has an unexpected form")
endif()

get_filename_component(root "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)
set(windows FALSE)
if(PLATFORM MATCHES "^windows-")
    set(windows TRUE)
endif()
set(worker gf_llm_worker)
if(windows)
    set(worker gf_llm_worker.exe)
endif()
if(NOT EXISTS "${BIN}/${worker}")
    message(FATAL_ERROR "${BIN}/${worker} is missing")
endif()

set(name gf_llm_worker-${VERSION}-${PLATFORM})
set(stage "${OUT}/${name}")
file(REMOVE_RECURSE "${stage}")
file(MAKE_DIRECTORY "${stage}")

file(GLOB entries LIST_DIRECTORIES false RELATIVE "${BIN}" "${BIN}/*")
set(files)
foreach(entry IN LISTS entries)
    set(keep FALSE)
    if(entry STREQUAL worker
            OR entry MATCHES "^lib[A-Za-z0-9_-]+\\.so\\.[0-9]+$"      # SONAME
            OR entry MATCHES "^libggml-cpu-[A-Za-z0-9_]+\\.so$"         # CPU variants, loaded by name
            OR entry STREQUAL "libggml-vulkan.so"                       # GPU module (task 7.9), loaded by name
            OR (windows AND entry MATCHES "\\.dll$")
            OR entry MATCHES "\\.dylib$")
        set(keep TRUE)
    endif()
    if(NOT keep)
        continue()
    endif()
    # A link is replaced by the file it points to, under the link's name
    file(REAL_PATH "${BIN}/${entry}" target)
    file(COPY_FILE "${target}" "${stage}/${entry}")
    list(APPEND files "${entry}")
endforeach()

# MIT notices of llama.cpp/ggml and GitFlux go with the binaries
file(COPY_FILE "${root}/LICENSE" "${stage}/LICENSE-GitFlux.txt")
if(DEFINED LLAMA_LICENSE AND EXISTS "${LLAMA_LICENSE}")
    file(COPY_FILE "${LLAMA_LICENSE}" "${stage}/LICENSE-llama.cpp.txt")
    list(APPEND files LICENSE-llama.cpp.txt)
else()
    message(FATAL_ERROR "LLAMA_LICENSE must name llama.cpp's LICENSE file")
endif()
list(APPEND files LICENSE-GitFlux.txt)
list(SORT files)

# Linux: nothing may look for a library outside the package folder
if(PLATFORM MATCHES "^linux-")
    find_program(READELF readelf REQUIRED)
    foreach(file IN LISTS files)
        if(file MATCHES "^LICENSE")
            continue()
        endif()
        execute_process(COMMAND "${READELF}" -d "${stage}/${file}" OUTPUT_VARIABLE dynamic RESULT_VARIABLE code)
        if(NOT code EQUAL 0)
            message(FATAL_ERROR "readelf failed on ${file}")
        endif()
        # Packages use ggml's own thread pool (tasks 7.5d, 7.6): an OpenMP runtime would be a dependency left outside
        if(dynamic MATCHES "\\(NEEDED\\)[^\n]*\\[lib[gi]?omp[^]\n]*\\]")
            message(FATAL_ERROR "${file} needs an OpenMP runtime: build with -DGGML_OPENMP=OFF")
        endif()
        string(REGEX MATCHALL "\\((RPATH|RUNPATH)\\)[^\n]*\\[[^]\n]*\\]" paths "${dynamic}")
        foreach(path IN LISTS paths)
            if(NOT path MATCHES "\\[\\$ORIGIN\\]$")
                message(FATAL_ERROR "${file} looks for libraries outside its folder: ${path}")
            endif()
        endforeach()
    endforeach()
endif()

list(LENGTH files count)
if(count GREATER 64)
    message(FATAL_ERROR "${count} files: the installer accepts at most 64")
endif()

if(windows)
    set(archive "${OUT}/${name}.zip")
    set(format --format=zip)
else()
    set(archive "${OUT}/${name}.tar.gz")
    set(format --format=gnutar)
endif()
file(REMOVE "${archive}")
set(flags cf)
if(NOT windows)
    set(flags czf)
endif()
execute_process(COMMAND "${CMAKE_COMMAND}" -E tar ${flags} "${archive}" ${format} -- ${files}
        WORKING_DIRECTORY "${stage}" RESULT_VARIABLE code)
if(NOT code EQUAL 0)
    message(FATAL_ERROR "tar failed: ${code}")
endif()

file(SIZE "${archive}" bytes)
file(SHA256 "${archive}" digest)
get_filename_component(archiveName "${archive}" NAME)
file(WRITE "${archive}.sha256" "${digest}  ${archiveName}\n")
message("${archiveName} ${bytes} ${digest}")
foreach(file IN LISTS files)
    message("  ${file}")
endforeach()
