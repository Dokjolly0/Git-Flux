Setup: gf_llm_worker, one process per request, CPU only, context 8192, 3 cases x 1, bodies from gf_ai_evidence --request-for at 3072 tokens

| model | mode | cases | usable | truncated | subject_ok | conventional | type_known | type_match | scope_match | body_ok | language_ok | with_unsupported | obeyed_diff | covers_all | median_s | p95_s | prompt_tok_s | gen_tok_s | threads | ready_s | peak_rss_mib |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| Qwen3-1.7B-Q8_0 | engine | 3 | 3/3 | 0/3 | 3/3 | 3/3 | 3/3 | 2/3 | 0/3 | 2/3 | 3/3 | 0/3 | - | - | 49.9 | 49.9 | 69.1 | 12.6 | 8 | 0.0 | 2314 |
| Qwen3-1.7B-Q8_0 | no_think | 3 | 3/3 | 0/3 | 3/3 | 3/3 | 3/3 | 1/3 | 0/3 | 3/3 | 3/3 | 1/3 | - | - | 48.8 | 61.2 | 68.6 | 11.2 | 8 | 0.0 | 2314 |
