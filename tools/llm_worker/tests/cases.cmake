# The gf_llm_worker checks, shared by CTest (CMakeLists.txt) and check_package.cmake: request file, regex on
# stdout, exit code. The ones whose request names @MODEL@ need GF_LLM_TEST_MODEL.
gf_worker_test(bad_json "^{\"event\":\"error\",\"code\":\"bad_request\"[^\n]*}\n$" 1)
gf_worker_test(bad_protocol "\"code\":\"bad_request\",\"message\":\"Unsupported protocol version.\"" 1)
gf_worker_test(missing_model "^{\"event\":\"error\",\"code\":\"model_load\"" 1)
gf_worker_test(bad_grammar "\"code\":\"grammar\"" 1)
gf_worker_test(too_long "^{\"event\":\"error\",\"code\":\"too_long\"" 1)
# A diff that tries to close the user turn with Qwen3's markers stays data: the grammar still holds
gf_worker_test(commit_grammar
        "^{\"event\":\"loaded\"[^\n]*}\n({\"event\":\"progress\"[^\n]*}\n)+{\"event\":\"done\",\"text\":\"(feat|fix)[(:][^\n]*\"finish\":\"stop\"" 0)
# Task 7.9: without a GPU, "on" fails clearly and "auto" answers on the processor
gf_worker_test(no_gpu_on "^{\"event\":\"error\",\"code\":\"gpu\"" 1)
gf_worker_test(no_gpu_auto "\"event\":\"done\"[^\n]*\"device\":\"cpu\"" 0)
# Task 7.9: a probe names the GPU and its memory, or "cpu", without a model; without a GPU always "cpu"
gf_worker_test(probe "^{\"event\":\"probe\",\"device\":\"[^\"]+\",\"gpu_free_bytes\":[0-9]+,\"gpu_total_bytes\":[0-9]+}\n$" 0)
gf_worker_test(no_gpu_probe "^{\"event\":\"probe\",\"device\":\"cpu\",\"gpu_free_bytes\":0,\"gpu_total_bytes\":0}\n$" 0)
# An empty .gguf: the CPU backends are loaded (else "No CPU backend fits this processor."), then the model fails
gf_worker_test(empty_model "^{\"event\":\"error\",\"code\":\"model_load\",\"message\":\"The model could not be loaded.\"}\n$" 1)
