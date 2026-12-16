#!/usr/bin/env python3
"""Turns `gf_ai_evidence <repo> --request-for <commit>` output into one gf_llm_worker request (task 7.5d).

    gf_ai_evidence . --request-for 0ebe325 | python3 worker_request.py --model Qwen3-1.7B-Q8_0.gguf > req.json
    gf_llm_worker < req.json | tail -1      # the "done" event: prompt_ms, generation_ms, ...

A "Check the draft" request (task 7b.1) works the same way: add --draft "<message>" to gf_ai_evidence and
--max-tokens 768 here (DraftReviewer::kMaxAnswerTokens).

Greedy (temperature 0) with a fixed seed, so every build answers the same text and only the timings differ.
"""
import argparse
import json
import sys


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--model", required=True, help="path of the GGUF file")
    parser.add_argument("--threads", type=int, default=8)
    parser.add_argument("--max-tokens", type=int, default=256)
    args = parser.parse_args()

    source = json.load(sys.stdin)
    body = source["body"] if isinstance(source["body"], dict) else json.loads(source["body"])
    messages = body["messages"]
    request = {
        "protocol": 1,
        "format": "qwen3_no_think",
        "model": args.model,
        "system": next(m["content"] for m in messages if m["role"] == "system"),
        "user": next(m["content"] for m in messages if m["role"] == "user"),
        "grammar": source["grammar"],
        "max_tokens": args.max_tokens,
        "threads": args.threads,
        "context_limit": 4608,
        "temperature": 0,
        "seed": 1,
    }
    json.dump(request, sys.stdout)
    return 0


if __name__ == "__main__":
    sys.exit(main())
