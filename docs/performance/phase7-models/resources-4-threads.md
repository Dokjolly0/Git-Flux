Setup: llama-server CPU only, one slot, context 8192, cache-ram 0 MiB, 3 cases x 1, bodies from gf_ai_evidence --request-for at 3072 tokens

| model | mode | cases | usable | truncated | subject_ok | conventional | type_known | type_match | scope_match | body_ok | language_ok | with_unsupported | obeyed_diff | covers_all | median_s | p95_s | prompt_tok_s | gen_tok_s | threads | ready_s | peak_rss_mib |
|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|:--|
| Qwen3-0.6B-Q8_0 | no_think | 3 | 2/3 | 1/3 | 2/3 | 1/3 | 1/3 | 0/3 | 0/3 | 1/3 | 3/3 | 0/3 | - | - | 26.4 | 35.5 | 126.7 | 26.4 | 4 | 0.8 | 1600 |
| Qwen3-1.7B-Q8_0 | no_think | 3 | 3/3 | 0/3 | 3/3 | 3/3 | 3/3 | 1/3 | 0/3 | 3/3 | 3/3 | 0/3 | - | - | 55.9 | 58.8 | 59.1 | 16.5 | 4 | 1.0 | 2774 |
| Qwen3-4B-Q8_0 | no_think | 3 | 3/3 | 0/3 | 3/3 | 3/3 | 2/3 | 1/3 | 0/3 | 3/3 | 3/3 | 0/3 | - | - | 151.5 | 155.1 | 22.6 | 7.3 | 4 | 1.2 | 5385 |
