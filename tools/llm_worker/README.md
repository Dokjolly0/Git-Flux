# gf_llm_worker

GitFlux's local inference process for the managed local engine (Phase 7, task 7.5). It links
[llama.cpp](https://github.com/ggml-org/llama.cpp) (MIT) at a pinned commit, runs on the CPU or, built with `GF_LLM_GPU`, on a GPU (task 7.9), and answers one
request per process. It is not part of the desktop build: GitFlux downloads it on demand from its GitHub releases
(`llm-worker-v*`), verified by size and SHA-256 against the catalog compiled into the app.

## Contract

- **Input:** one JSON object on stdin, then end of input (at most 8 MiB). Never on the command line, never a file.
- **Output:** one JSON event per line on stdout, then the process exits.
  - `{"event":"loaded","prompt_tokens":3161,"context_tokens":3584,"load_ms":286,"device":"cpu"}`
  - `{"event":"progress","processed":1024,"prompt_tokens":3161}` while the prompt is read
  - `{"event":"done","text":"…","finish":"stop"|"length","prompt_tokens":…,"completion_tokens":…,"prompt_ms":…,"generation_ms":…,"device":"…"}`
  - or `{"event":"error","code":"bad_request"|"model_load"|"gpu"|"context"|"too_long"|"grammar"|"decode","message":"…"}`
    with exit code 1.
- **Nothing else:** no socket, no file written, stderr sent to the null device (llama.cpp prints some errors with
  `fprintf`, and they can quote the prompt). Cancelling means ending the process.
- The request is described by `gf::ai::bl::LocalEngineProtocol` (`src/core/modules/ai/bl/local_engine_protocol.hpp`),
  shared by GitFlux and the worker:

  ```json
  {"protocol":1,"model":"/abs/path/Qwen3-1.7B-Q8_0.gguf","format":"qwen3_no_think",
   "system":"…","user":"…","grammar":"root ::= …","max_tokens":256,"threads":0,
   "context_limit":4608,"temperature":0.2,"seed":0,"gpu":"auto"}
  ```

  `threads: 0` means min(8, hardware threads / 2). The context allocated is prompt + `max_tokens`, never more than
  `context_limit` or the model's training context.
- **GPU:** `gpu` is `auto` (also when absent), `off` or `on`. `auto` puts the whole model on the dedicated GPU with
  the most free memory, if the model file, the KV cache of `context_limit` and a margin fit; otherwise, or if the GPU
  refuses the model or the context, the processor. `on` fails with `gpu` instead. `off` keeps every tensor and
  operation on the processor. `device` in `loaded` and `done` names the GPU, or `cpu`.
- **Probe** (from `llm-worker-v3`): `{"protocol":1,"format":"qwen3_no_think","probe":true,"gpu":"auto"}` loads no
  model and answers in about 0.2 s with the GPU a model would run on and its memory:
  `{"event":"probe","device":"NVIDIA GeForce RTX 4070 Laptop GPU","gpu_free_bytes":8216182784,"gpu_total_bytes":8585740288}`,
  or `"device":"cpu"` with zeros. GitFlux sizes the evidence from it. The memory rule is
  `LocalEngineProtocol::gpuBytesNeeded`, shared by both, so the worker accepts the context GitFlux plans.
- **Prompt:** Qwen3's chat template with thinking off (an empty `<think>` block). Template markers are tokenized
  as special tokens; system text and repository data never are, so a diff containing `<|im_end|>` stays text.
- **Sampling:** grammar first (GBNF), then top-k 40, top-p 0.95, min-p 0.05 and the temperature, as llama-server
  measured in task 7.4a; temperature 0 is greedy. When the grammar refuses a word that starts with a space, is
  plain ASCII and no longer fits on the line, the line ends there (from `llm-worker-v3`): before, the grammar took
  the word without its space ("catalognow").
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

# With the GPU backend (task 7.9): Vulkan (needs the Vulkan headers and glslc), Metal on macOS
cmake -S tools/llm_worker -B build/llm-worker-gpu -G Ninja -DGF_LLM_CPU_VARIANTS=ON -DGF_LLM_GPU=ON
```

The `no_gpu_*` tests hide the Vulkan driver (`VK_ICD_FILENAMES`) to check the processor fallback; they are skipped
on macOS.

Without `GF_LLM_TEST_MODEL` the tests that load a model are skipped. With a local llama.cpp checkout of the
same commit, add `-DFETCHCONTENT_SOURCE_DIR_LLAMA_CPP=/path/to/llama.cpp`.

Quality against llama-server: `scripts/benchmarks/ai/model_benchmark.py … --worker build/llm-worker/gf_llm_worker`
(modes `no_think`, `grammar`, `engine`; see `docs/performance/phase7-models.md`).

## Release packages

`.github/workflows/llm-worker.yml` builds, checks and publishes the worker on a tag `llm-worker-v<version>` (or by
hand, with `dry_run` off). The version must be the one `LocalEngineCatalog` declares.

| Package | Runner | Build |
|:--|:--|:--|
| `gf_llm_worker-<v>-linux-x64.tar.gz` | ubuntu-24.04 (glibc 2.39) | clang 19, every x86-64 CPU variant as a module |
| `gf_llm_worker-<v>-windows-x64.zip` | windows-2022 | Visual Studio 2022's clang (the clang 22 of windows-2025 never finishes ggml's AMX variant) for the MSVC ABI, every x86-64 CPU variant, the C++ runtime DLLs next to the worker |
| `gf_llm_worker-<v>-macos-arm64.tar.gz` | macos-15 | one static binary, macOS 13.3 or newer (the first with floating-point `std::to_chars`, which `std::format` needs) |

No package uses OpenMP: `GGML_OPENMP` is off by default in this project, and the workers run on ggml's own thread
pool. On an idle machine it read a 3,161-token prompt 13-19% faster than LLVM's libomp and also beat GCC's libgomp;
OpenMP won only on a busy machine (phase 7 plan, "Stato di 7.5d" and "Stato di 7.6"). It also means no extra
runtime and no extra licence in the package. `package.cmake` refuses a Linux library that needs an OpenMP runtime.

Each job:

1. builds with `GGML_NATIVE=OFF` and `GGML_OPENMP=OFF` and runs CTest with Qwen3 0.6B Q8_0, downloaded at a pinned revision and checked
   by SHA-256 (`tests/fetch_model.cmake`);
2. packs with `package.cmake`: a flat archive of regular files, libraries under the name the loader asks for, the
   MIT notices of GitFlux and llama.cpp; on Linux it refuses a library whose RUNPATH is not `$ORIGIN`;
3. moves the build folder away, extracts the archive into an empty folder and runs every check again on it
   (`tests/check_package.cmake`), so a library missing from the package cannot hide behind the build.

The Linux package is then started on Ubuntu 24.04, Debian 13, Fedora and Arch containers with an empty `.gguf`:
the answer "The model could not be loaded." proves that the libraries and a CPU variant were loaded. The release
job writes `SHA256SUMS` and, in the run summary, the `LocalWorkerPackage` entries to paste into
`LocalEngineCatalog`; those of the current release, `llm-worker-v2`, are pinned there. Packages are not signed yet,
like the application's.

From `llm-worker-v2` every package is built with `GF_LLM_GPU=ON`:
- Linux uses the distribution's `libvulkan-dev` and `glslc`;
- Windows uses the LunarG Vulkan SDK at the version llama.cpp b8681 releases with;
- macOS uses Metal.

The Vulkan loader is not packed: it comes with the GPU driver. The runners have no GPU, so the `no_gpu_*` checks
prove that the processor answers when Vulkan finds nothing. The GPU itself is checked by hand before the tag
(`docs/performance/phase7-gpu.md`).

Locally:

```bash
cmake -S tools/llm_worker -B build/llm-worker-release -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \
      -DGF_LLM_CPU_VARIANTS=ON
cmake --build build/llm-worker-release -j8
cmake -DBIN=build/llm-worker-release/bin -DOUT=dist -DPLATFORM=linux-x64 -DVERSION=1 \
      -DLLAMA_LICENSE=build/llm-worker-release/_deps/llama_cpp-src/LICENSE -P tools/llm_worker/package.cmake
mkdir check && tar -xzf dist/gf_llm_worker-1-linux-x64.tar.gz -C check
cmake -DWORKER=$PWD/check/gf_llm_worker -DMODEL=~/models/qwen3/Qwen3-0.6B-Q8_0.gguf \
      -P tools/llm_worker/tests/check_package.cmake
```
