# gf_llm_worker

GitFlux's local inference process for the managed local engine (Phase 7, task 7.5). It links
[llama.cpp](https://github.com/ggml-org/llama.cpp) (MIT) at a pinned commit, runs on the CPU, and answers one
request per process. It is not part of the desktop build: GitFlux downloads it on demand from its GitHub releases
(`llm-worker-v*`), verified by size and SHA-256 against the catalog compiled into the app.

## Contract

- **Input:** one JSON object on stdin, then end of input (at most 8 MiB). Never on the command line, never a file.
- **Output:** one JSON event per line on stdout, then the process exits.
  - `{"event":"loaded","prompt_tokens":3161,"context_tokens":3584,"load_ms":286}`
  - `{"event":"progress","processed":1024,"prompt_tokens":3161}` while the prompt is read
  - `{"event":"done","text":"…","finish":"stop"|"length","prompt_tokens":…,"completion_tokens":…,"prompt_ms":…,"generation_ms":…}`
  - or `{"event":"error","code":"bad_request"|"model_load"|"context"|"too_long"|"grammar"|"decode","message":"…"}`
    with exit code 1.
- **Nothing else:** no socket, no file written, stderr sent to the null device (llama.cpp prints some errors with
  `fprintf`, and they can quote the prompt). Cancelling means ending the process.
- The request is described by `gf::ai::bl::LocalEngineProtocol` (`src/core/modules/ai/bl/local_engine_protocol.hpp`),
  shared by GitFlux and the worker:

  ```json
  {"protocol":1,"model":"/abs/path/Qwen3-1.7B-Q8_0.gguf","format":"qwen3_no_think",
   "system":"…","user":"…","grammar":"root ::= …","max_tokens":256,"threads":0,
   "context_limit":4608,"temperature":0.2,"seed":0}
  ```

  `threads: 0` means min(8, hardware threads / 2). The context allocated is prompt + `max_tokens`, never more than
  `context_limit` or the model's training context.
- **Prompt:** Qwen3's chat template with thinking off (an empty `<think>` block). Template markers are tokenized
  as special tokens; system text and repository data never are, so a diff containing `<|im_end|>` stays text.
- **Sampling:** grammar first (GBNF), then top-k 40, top-p 0.95, min-p 0.05 and the temperature, as llama-server
  measured in task 7.4a; temperature 0 is greedy.
- **CPU variants:** the release build (`GF_LLM_CPU_VARIANTS=ON`) ships `libggml-cpu-*` modules next to the worker
  and loads the best one for the processor, from that folder only. `GGML_BACKEND_PATH`, which names any library
  to load, is removed at start.

## Build and test

```bash
cmake -S tools/llm_worker -B build/llm-worker -G Ninja          # local build, -march=native
cmake --build build/llm-worker -j4
GF_LLM_TEST_MODEL=~/models/qwen3/Qwen3-1.7B-Q8_0.gguf ctest --test-dir build/llm-worker

# Release layout: libllama, libggml and every x86 CPU variant in build/…/bin
cmake -S tools/llm_worker -B build/llm-worker-release -G Ninja -DGF_LLM_CPU_VARIANTS=ON
```

Without `GF_LLM_TEST_MODEL` the tests that load a model are skipped. With a local llama.cpp checkout of the
same commit, add `-DFETCHCONTENT_SOURCE_DIR_LLAMA_CPP=/path/to/llama.cpp`.

Quality against llama-server: `scripts/benchmarks/ai/model_benchmark.py … --worker build/llm-worker/gf_llm_worker`
(modes `no_think`, `grammar`, `engine`; see `docs/performance/phase7-models.md`).

## Release packages

`.github/workflows/llm-worker.yml` builds, checks and publishes the worker on a tag `llm-worker-v<version>` (or by
hand, with `dry_run` off). The version must be the one `LocalEngineCatalog` declares.

| Package | Runner | Build |
|:--|:--|:--|
| `gf_llm_worker-<v>-linux-x64.tar.gz` | ubuntu-24.04 (glibc 2.39) | clang 18 with LLVM's OpenMP (`libomp.so.5` in the package), every x86-64 CPU variant as a module |
| `gf_llm_worker-<v>-windows-x64.zip` | windows-2025 | clang for the MSVC ABI with LLVM's OpenMP (`libomp.dll`), every x86-64 CPU variant, the C++ runtime DLLs next to the worker |
| `gf_llm_worker-<v>-macos-arm64.tar.gz` | macos-14 | one static binary, macOS 13 or newer, no OpenMP (Apple clang has none) |

OpenMP reads the prompt about 25% faster than ggml's own thread pool (3,161 tokens on 8 threads: 54 s against
71 s), so the Linux and Windows packages carry LLVM's runtime, Apache-2.0 with LLVM exception. Clang is used
there because GCC's `libgomp` is GPLv3 with the runtime exception, which would add obligations to the package.
The worker sets `KMP_BLOCKTIME=0` at start: libomp's default 200 ms of spinning between ggml's steps took cores
from the busy threads and made it slower than no OpenMP at all (details in the phase 7 plan, "Stato di 7.5d").

Each job:

1. builds with `GGML_NATIVE=OFF` (and `GF_LLM_REQUIRE_OPENMP=ON` on Linux and Windows) and runs CTest with Qwen3 0.6B Q8_0, downloaded at a pinned revision and checked
   by SHA-256 (`tests/fetch_model.cmake`);
2. packs with `package.cmake`: a flat archive of regular files, libraries under the name the loader asks for, the
   MIT notices of GitFlux and llama.cpp; on Linux it refuses a library whose RUNPATH is not `$ORIGIN`;
3. moves the build folder away, extracts the archive into an empty folder and runs every check again on it
   (`tests/check_package.cmake`), so a library missing from the package cannot hide behind the build.

The Linux package is then started on Ubuntu 24.04, Debian 13, Fedora and Arch containers with an empty `.gguf`:
the answer "The model could not be loaded." proves that the libraries and a CPU variant were loaded. The release
job writes `SHA256SUMS` and, in the run summary, the `LocalWorkerPackage` entries to paste into
`LocalEngineCatalog`. Packages are not signed yet, like the application's.

Locally:

```bash
cmake -S tools/llm_worker -B build/llm-worker-release -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
      -DGF_LLM_CPU_VARIANTS=ON -DGF_LLM_REQUIRE_OPENMP=ON      # needs libomp-<version>-dev
cmake --build build/llm-worker-release -j8
cp -L "$(clang -print-file-name=libomp.so.5)" build/llm-worker-release/bin/
cmake -DBIN=build/llm-worker-release/bin -DOUT=dist -DPLATFORM=linux-x64 -DVERSION=1 \
      -DLLAMA_LICENSE=build/llm-worker-release/_deps/llama_cpp-src/LICENSE -P tools/llm_worker/package.cmake
mkdir check && tar -xzf dist/gf_llm_worker-1-linux-x64.tar.gz -C check
cmake -DWORKER=$PWD/check/gf_llm_worker -DMODEL=~/models/qwen3/Qwen3-0.6B-Q8_0.gguf \
      -P tools/llm_worker/tests/check_package.cmake
```
