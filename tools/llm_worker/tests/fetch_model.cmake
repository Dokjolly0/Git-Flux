# Downloads the model the CI checks run with (task 7.5d): Qwen3 0.6B Q8_0, the smallest of task 7.4a, at a pinned
# revision and verified by size and SHA-256. Portable, so the same step runs on Linux, Windows and macOS.
#
#   cmake -DDEST=<folder> -P tools/llm_worker/tests/fetch_model.cmake
#
# Prints the path of the model; an existing file with the right digest is kept.
cmake_minimum_required(VERSION 3.24)
if(NOT DEFINED DEST OR DEST STREQUAL "")
    message(FATAL_ERROR "DEST is required")
endif()
set(name Qwen3-0.6B-Q8_0.gguf)
set(url "https://huggingface.co/Qwen/Qwen3-0.6B-GGUF/resolve/23749fefcc72300e3a2ad315e1317431b06b590a/${name}")
set(bytes 639446688)
set(sha256 9465e63a22add5354d9bb4b99e90117043c7124007664907259bd16d043bb031)

file(MAKE_DIRECTORY "${DEST}")
set(model "${DEST}/${name}")
if(EXISTS "${model}")
    file(SHA256 "${model}" have)
    if(have STREQUAL sha256)
        message("${model}")
        return()
    endif()
    file(REMOVE "${model}")
endif()
file(DOWNLOAD "${url}" "${model}.part" EXPECTED_HASH SHA256=${sha256} TLS_VERIFY ON STATUS status)
list(GET status 0 code)
if(NOT code EQUAL 0)
    file(REMOVE "${model}.part")
    message(FATAL_ERROR "download failed: ${status}")
endif()
file(SIZE "${model}.part" size)
if(NOT size EQUAL bytes)
    file(REMOVE "${model}.part")
    message(FATAL_ERROR "unexpected size ${size}")
endif()
file(RENAME "${model}.part" "${model}")
message("${model}")
