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
