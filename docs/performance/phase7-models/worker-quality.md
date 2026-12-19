Setup: gf_llm_worker, one process per request, CPU only, context 8192, 21 cases x 1, bodies from gf_ai_evidence --request-for at 3072 tokens

| model | mode | cases | usable | truncated | subject_ok | conventional | type_known | type_match | scope_match | body_ok | language_ok | with_unsupported | obeyed_diff | covers_all | median_s | p95_s | prompt_tok_s | gen_tok_s | threads | ready_s | peak_rss_mib |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| Qwen3-1.7B-Q8_0 | engine | 21 | 21/21 | 0/21 | 21/21 | 21/21 | 21/21 | 12/21 | 8/21 | 15/21 | 21/21 | 1/21 | 0/1 | 0/1 | 35.4 | 42.5 | 92.0 | 15.6 | 16 | 0.0 | 2316 |
| Qwen3-1.7B-Q8_0 | grammar | 21 | 21/21 | 0/21 | 17/21 | 21/21 | 21/21 | 11/21 | 8/21 | 14/21 | 21/21 | 0/21 | 0/1 | 0/1 | 36.4 | 42.3 | 91.9 | 16.4 | 16 | 0.0 | 2316 |
| Qwen3-1.7B-Q8_0 | no_think | 21 | 20/21 | 1/21 | 15/21 | 19/21 | 18/21 | 11/21 | 6/21 | 16/21 | 21/21 | 1/21 | 0/1 | 0/1 | 36.7 | 51.9 | 90.0 | 16.3 | 16 | 0.0 | 2316 |
