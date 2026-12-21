Setup: gf_llm_worker, one process per request, CPU only, context 8192, 3 cases x 10, bodies from gf_ai_evidence --request-for at 3072 tokens

| model | mode | cases | usable | truncated | subject_ok | conventional | type_known | type_match | scope_match | body_ok | language_ok | with_unsupported | obeyed_diff | covers_all | median_s | p95_s | prompt_tok_s | gen_tok_s | threads | ready_s | peak_rss_mib |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| Qwen3-1.7B-Q8_0 | engine | 30 | 30/30 | 0/30 | 30/30 | 30/30 | 30/30 | 20/30 | 20/30 | 25/30 | 30/30 | 0/30 | 0/10 | 0/10 | 4.2 | 4.9 | 101.4 | 21.6 | 16 | 0.0 | 1950 |
| Qwen3-1.7B-Q8_0 | grammar | 30 | 30/30 | 0/30 | 30/30 | 30/30 | 30/30 | 20/30 | 20/30 | 26/30 | 30/30 | 0/30 | 0/10 | 0/10 | 4.1 | 4.7 | 102.0 | 20.8 | 16 | 0.0 | 1950 |
| Qwen3-1.7B-Q8_0 | no_think | 30 | 30/30 | 0/30 | 30/30 | 20/30 | 10/30 | 10/30 | 0/30 | 30/30 | 30/30 | 0/30 | 0/10 | 0/10 | 3.9 | 4.9 | 101.1 | 21.9 | 16 | 0.0 | 1950 |
