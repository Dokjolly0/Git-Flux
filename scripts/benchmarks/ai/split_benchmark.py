#!/usr/bin/env python3
"""Measure "Assess two commits" (Phase 7, task 7b.4) with gf_llm_worker and local models.

Two kinds of cases, each read as if its changes were staged together, with the exact prompt and grammar of the
application (gf_ai_evidence --split-for <head> [--split-base <base>]):

- pair: two consecutive GitFlux commits with different purposes and no file in common (PAIRS), staged together
  from the first one's parent. The right answer is a split into the two commits' files.
- single: one annotated commit (scripts/benchmarks/ai/commit-facts.json) with at least two files. The expected
  answer is "together"; a split there is counted as an alarm (some real commits could be split: read the answers).

Answers are read with the application's CommitSplitter (gf_ai_evidence --split-answer), so labels the staging lacks
and files placed twice are already dropped, as in the app.

    python3 scripts/benchmarks/ai/split_benchmark.py . --worker build/llm-worker/gf_llm_worker \\
        --models ~/models/qwen3/Qwen3-1.7B-Q8_0.gguf ~/models/qwen3/Qwen3-4B-Q8_0.gguf --out out/split

With --rescore <results.json> no model runs: the saved answers are read again with the current gf_ai_evidence.
Greedy decoding with a fixed seed: the same build answers the same text. Results: docs/performance/phase7-split.md.
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys

FOLDER = Path(__file__).resolve().parent
# (first, second): the second is the first's child; both change other files and have other purposes
PAIRS = [
    ("742e156", "5259c52"), ("90838e2", "ac12ef3"), ("83abac3", "c016b97"), ("7fe0659", "040483c"),
    ("bba7707", "bf4580e"), ("f1c8c6c", "d692a2e"), ("1dc91d5", "42f3004"), ("6298ab3", "1dc91d5"),
    ("c4b4f6e", "391e38a"), ("b3419b2", "04a9cf8"), ("ecbc478", "57a37df"), ("466e2f0", "1ac0e02"),
    ("794418f", "33c2827"), ("1ee3ac1", "b7a4583"),
]
SINGLES = 8


def git(repo: str, *args: str) -> str:
    return subprocess.check_output(["git", "-C", repo, *args], text=True)


def files_of(repo: str, commit: str) -> list:
    return git(repo, "diff-tree", "--no-commit-id", "-r", "--name-only", "--no-renames", commit).split()


def tool(args, head: str, base: str, *extra: str) -> dict:
    command = [args.binary, args.repo, "--split-for", head]
    if base:
        command += ["--split-base", base]
    return json.loads(subprocess.check_output(command + list(extra)))


def read_split(args, head: str, base: str, answer: str) -> dict:
    answer_file = Path(args.out) / "answer.txt"
    answer_file.write_text(answer, encoding="utf-8")
    return tool(args, head, base, "--split-answer", str(answer_file))


def run_case(args, model: Path, head: str, base: str) -> dict:
    source = tool(args, head, base)
    body = json.loads(source["body"])
    request = {
        "protocol": 1,
        "format": "qwen3_no_think",
        "model": str(model),
        "system": next(m["content"] for m in body["messages"] if m["role"] == "system"),
        "user": next(m["content"] for m in body["messages"] if m["role"] == "user"),
        "grammar": source["grammar"],
        "max_tokens": body.get("max_tokens", 384),
        "threads": args.threads,
        "context_limit": 4608 + source["extra_context"],  # the model's context plus CommitSplitter::extraContextTokens
        "temperature": 0,
        "seed": 1,
    }
    done = subprocess.run([args.worker], input=json.dumps(request), capture_output=True, text=True, check=False)
    last = json.loads(done.stdout.strip().splitlines()[-1])
    answer = last.get("text", "")
    return {"event": last.get("event"), "finish": last.get("finish"), "prompt_ms": last.get("prompt_ms"),
            "generation_ms": last.get("generation_ms"), "answer": answer, "split": read_split(args, head, base, answer)}


def score(kind: str, truth: list, split: dict) -> str:
    """pair: exact (the two commits), pure (each group from one commit, files left out), together, mixed.
    single: together, alarm (a split), unclear."""
    verdict = split.get("verdict", "error")
    if kind == "single":
        return {"together": "together", "split": "alarm"}.get(verdict, "unclear")
    if verdict != "split":
        return "together" if verdict == "together" else "unclear"
    groups = [set(g["paths"]) for g in split["groups"]]
    sides = [set(t) for t in truth]
    if sorted(map(sorted, groups)) == sorted(map(sorted, sides)):
        return "exact"
    owners = [{i for i, side in enumerate(sides) if group & side} for group in groups]
    if all(len(o) == 1 for o in owners) and owners[0] != owners[1]:
        return "pure"
    return "mixed"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("repo")
    parser.add_argument("--worker")
    parser.add_argument("--binary", default="build/core-linux/gf_ai_evidence")
    parser.add_argument("--models", nargs="+", default=[])
    parser.add_argument("--rescore", help="results.json of an earlier run: read its answers again, run no model")
    parser.add_argument("--threads", type=int, default=8)
    parser.add_argument("--out", default="out/split")
    args = parser.parse_args()
    Path(args.out).mkdir(parents=True, exist_ok=True)
    if not args.rescore and (not args.worker or not args.models):
        parser.error("--worker and --models are needed, unless --rescore is given")
    earlier = json.loads(Path(args.rescore).read_text(encoding="utf-8")) if args.rescore else None

    cases = []
    for first, second in PAIRS:
        base = git(args.repo, "rev-parse", first + "^").strip()
        cases.append({"kind": "pair", "id": f"{first}+{second}", "head": second, "base": base,
                      "truth": [files_of(args.repo, first), files_of(args.repo, second)]})
    singles = [c for c in sorted(json.loads((FOLDER / "commit-facts.json").read_text(encoding="utf-8")))
               if len(files_of(args.repo, c)) >= 2][:SINGLES]
    for commit in singles:
        cases.append({"kind": "single", "id": commit[:7], "head": commit, "base": "", "truth": [files_of(args.repo, commit)]})

    results = []
    models = list(dict.fromkeys(r["model"] for r in earlier)) if earlier else args.models
    for model in map(Path, models):
        for case in cases:
            if earlier:
                saved = next((r for r in earlier if r["model"] == model.name and r["id"] == case["id"]), None)
                if saved is None:
                    continue
                result = {k: saved[k] for k in ("event", "finish", "prompt_ms", "generation_ms", "answer")}
                result["split"] = read_split(args, case["head"], case["base"], saved["answer"])
            else:
                result = run_case(args, model, case["head"], case["base"])
            row = {"model": model.name, "kind": case["kind"], "id": case["id"], **result,
                   "outcome": score(case["kind"], case["truth"], result["split"])}
            results.append(row)
            print(json.dumps({k: row[k] for k in ("model", "kind", "id", "outcome", "prompt_ms", "generation_ms")}),
                  flush=True)
    (Path(args.out) / "results.json").write_text(json.dumps(results, indent=1, ensure_ascii=False), encoding="utf-8")

    print("\n| Model | Pairs: exact | pure, files left out | together | mixed or unclear | "
          "Singles: together | split (alarm) | of which tests alone | unclear | Discarded | Time |")
    print("|:--|--:|--:|--:|--:|--:|--:|--:|--:|--:|--:|")
    for model in dict.fromkeys(r["model"] for r in results):
        rows = [r for r in results if r["model"] == model]
        pairs = [r["outcome"] for r in rows if r["kind"] == "pair"]
        singles = [r["outcome"] for r in rows if r["kind"] == "single"]
        seconds = sum((r["prompt_ms"] or 0) + (r["generation_ms"] or 0) for r in rows) / 1000 / len(rows)
        discarded = sum(r["split"].get("discarded", 0) for r in rows)
        # Alarms GitFlux points out by itself: a group of test files alone
        tests_alone = sum(r["kind"] == "single" and r["outcome"] == "alarm"
                          and any(g.get("only_tests") for g in r["split"].get("groups", [])) for r in rows)
        print(f"| {model} | {pairs.count('exact')}/{len(pairs)} | {pairs.count('pure')} | {pairs.count('together')} | "
              f"{pairs.count('mixed') + pairs.count('unclear')} | {singles.count('together')}/{len(singles)} | "
              f"{singles.count('alarm')} | {tests_alone} | {singles.count('unclear')} | {discarded} | {seconds:.0f} s |")
    return 0


if __name__ == "__main__":
    sys.exit(main())
