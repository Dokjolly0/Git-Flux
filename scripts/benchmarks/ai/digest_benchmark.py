#!/usr/bin/env python3
"""Measure the local digest of large changes (Phase 7, task 7.8) with gf_llm_worker.

For each commit, read as if its changes were staged, with the exact prompts and grammars of the application
(gf_ai_evidence --request-for <commit> --digest plan|<answers>):

- digest: one worker run per part, one after the other, then the message from the summaries;
- single: the message from the 3,072 token pack, as before task 7.8.

    python3 scripts/benchmarks/ai/digest_benchmark.py . --worker ~/.local/share/GitFlux/GitFlux/ai/engine/1/gf_llm_worker \\
        --model ~/models/qwen3/Qwen3-1.7B-Q8_0.gguf --commits e682c3d f6c5853 --out out/digest

With --parallel the parts of the first commit run again with 1x8, 2x8, 3x8 and 4x6 workers x threads, to see whether
parallel workers finish the parts sooner. Results: docs/performance/phase7-digest.md.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess
import tempfile
import time


def tool(args, commit, *extra):
    command = [str(args.tool), str(args.repository), "--request-for", commit, *extra]
    return json.loads(subprocess.run(command, capture_output=True, check=True).stdout)


def worker(args, system, user, grammar, max_tokens, temperature, context, threads=0):
    request = {"protocol": 1, "model": str(args.model), "format": "qwen3_no_think", "system": system, "user": user,
               "grammar": grammar, "max_tokens": max_tokens, "threads": threads, "context_limit": context,
               "temperature": temperature, "seed": 0}
    process = subprocess.run([str(args.worker)], input=json.dumps(request).encode(), capture_output=True, timeout=1800)
    last = json.loads(process.stdout.decode().splitlines()[-1])
    if last.get("event") != "done":
        raise SystemExit(f"worker: {last}")
    return last


def digest(args, commit):
    plan = tool(args, commit, "--digest", "plan")
    result = {"commit": commit, "applies": plan["applies"], "catalogs": plan["catalogs"],
              "parts": [{"files": p["files"], "estimated_tokens": p["estimated_tokens"]} for p in plan["parts"]]}
    start = time.monotonic()
    answers = []
    for index, part in enumerate(plan["parts"]):
        done = worker(args, part["system"], part["user"], plan["grammar"], 160, 0.0, 4608)
        answers.append(done["text"])
        result["parts"][index].update(prompt_tokens=done["prompt_tokens"], prompt_ms=done["prompt_ms"],
                                      generation_ms=done["generation_ms"])
    with tempfile.NamedTemporaryFile("w", delete=False, suffix=".txt", encoding="utf-8") as answers_file:
        answers_file.write("\n\x1e\n".join(answers))
    final = tool(args, commit, "--digest", answers_file.name)
    Path(answers_file.name).unlink()
    done = worker(args, final["system"], final["user"], final["grammar"], 384, 0.2, 4608 + 1024)
    result.update(digest_seconds=round(time.monotonic() - start, 1), summaries=final["summaries"],
                  final_prompt_tokens=done["prompt_tokens"], digest_message=done["text"])

    single = tool(args, commit)
    body = json.loads(single["body"])
    start = time.monotonic()
    done = worker(args, body["messages"][0]["content"], body["messages"][1]["content"], single["grammar"], 256, 0.2, 4608)
    result.update(single_seconds=round(time.monotonic() - start, 1), single_message=done["text"])
    result["real_message"] = subprocess.run(["git", "-C", str(args.repository), "log", "-1", "--format=%B", commit],
                                            capture_output=True, text=True, check=True).stdout.strip()
    return result


def parallel(args, commit):
    plan = tool(args, commit, "--digest", "plan")
    rows = []
    for workers, threads in [(1, 8), (2, 8), (3, 8), (4, 6)]:
        start = time.monotonic()
        with ThreadPoolExecutor(workers) as pool:
            done = list(pool.map(lambda p: worker(args, p["system"], p["user"], plan["grammar"], 160, 0.0, 4608, threads),
                                 plan["parts"]))
        rows.append({"workers": workers, "threads": threads, "seconds": round(time.monotonic() - start, 1),
                     "texts": [d["text"] for d in done]})
        print(f"{workers}x{threads}: {rows[-1]['seconds']} s", flush=True)
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("repository", type=Path)
    parser.add_argument("--worker", type=Path, required=True)
    parser.add_argument("--model", type=Path, required=True)
    parser.add_argument("--tool", type=Path, default=Path("build/core-linux/gf_ai_evidence"))
    parser.add_argument("--commits", nargs="+", required=True)
    parser.add_argument("--parallel", action="store_true")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    args.tool = args.tool.resolve()

    results = []
    for commit in args.commits:
        results.append(digest(args, commit))
        r = results[-1]
        print(f"{commit}: {len(r['parts'])} parts, digest {r['digest_seconds']} s, single {r['single_seconds']} s\n"
              f"--- digest\n{r['digest_message']}\n--- single\n{r['single_message']}\n", flush=True)
        (args.out / "digest.json").write_text(json.dumps(results, indent=1, ensure_ascii=False), encoding="utf-8")
    if args.parallel:
        rows = parallel(args, args.commits[0])
        (args.out / "parallel.json").write_text(json.dumps(rows, indent=1, ensure_ascii=False), encoding="utf-8")


if __name__ == "__main__":
    main()
