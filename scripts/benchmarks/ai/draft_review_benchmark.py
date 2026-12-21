#!/usr/bin/env python3
"""Measure "Check the draft" (Phase 7, task 7b.1) with gf_llm_worker and local models.

For each annotated GitFlux commit (scripts/benchmarks/ai/commit-facts.json) two drafts are checked against the
commit's own changes, with the exact prompt and grammar of the application (gf_ai_evidence --request-for <commit>
--draft <message>):

- real: the commit's message as written. An "unsupported" verdict on it is counted as an alarm: most are false, a
  few may be statements the excerpts really do not show (read the answers in results.json).
- planted: the real message plus one sentence that nothing in the changes supports. The model should judge that
  statement unsupported.

Answers are read with the application's DraftReviewer (gf_ai_evidence --review-answer), so findings that do not
check out (a statement not asked, a path not staged or already covered) are already dropped, as in the app.

    python3 scripts/benchmarks/ai/draft_review_benchmark.py . --worker build/llm-worker/bin/gf_llm_worker \\
        --models ~/models/qwen3/Qwen3-1.7B-Q8_0.gguf ~/models/qwen3/Qwen3-4B-Q8_0.gguf --cases 8 --out out/review

With --rescore <results.json> no model runs: the saved answers are read again with the current gf_ai_evidence, after
a change to the checks.

Greedy decoding with a fixed seed: the same build answers the same text. Results: docs/performance/phase7-review.md.
"""
import argparse
import json
from pathlib import Path
import subprocess
import sys

FOLDER = Path(__file__).resolve().parent
PLANTED = [
    "Also adds a cache that makes startup 30% faster.",
    "Also removes the legacy XML export.",
    "Also fixes a crash when the network is offline.",
    "Also upgrades the bundled SQLite to version 3.46.",
]


def normalized(text: str) -> str:
    return " ".join(text.lower().split())


def overlaps(quote: str, sentence: str) -> bool:
    """The quote is part of the planted sentence (at least three words of it) or contains it."""
    q, s = normalized(quote).strip(".\"' "), normalized(sentence).strip(".")
    return (len(q.split()) >= 3 and q in s) or s in q


def read_review(args, commit: str, draft: str, answer: str) -> dict:
    answer_file = Path(args.out) / "answer.txt"
    answer_file.write_text(answer, encoding="utf-8")
    return json.loads(subprocess.check_output(
        [args.binary, args.repo, "--request-for", commit, "--draft", draft, "--review-answer", str(answer_file)]))


def run_case(args, model: Path, commit: str, draft: str) -> dict:
    source = json.loads(subprocess.check_output(
        [args.binary, args.repo, "--request-for", commit, "--draft", draft]))
    body = json.loads(source["body"])
    request = {
        "protocol": 1,
        "format": "qwen3_no_think",
        "model": str(model),
        "system": next(m["content"] for m in body["messages"] if m["role"] == "system"),
        "user": next(m["content"] for m in body["messages"] if m["role"] == "user"),
        "grammar": source["grammar"],
        "max_tokens": body.get("max_tokens", 768),
        "threads": args.threads,
        "context_limit": 4608 + 512,  # the model's context plus DraftReviewer::kExtraContextTokens
        "temperature": 0,
        "seed": 1,
    }
    done = subprocess.run([args.worker], input=json.dumps(request), capture_output=True, text=True, check=False)
    last = json.loads(done.stdout.strip().splitlines()[-1])
    answer = last.get("text", "")
    review = read_review(args, commit, draft, answer)
    return {"event": last.get("event"), "finish": last.get("finish"), "prompt_ms": last.get("prompt_ms"),
            "generation_ms": last.get("generation_ms"), "answer": answer, "review": review}


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("repo")
    parser.add_argument("--worker")
    parser.add_argument("--binary", default="build/qt-linux/gf_ai_evidence")
    parser.add_argument("--models", nargs="+", default=[])
    parser.add_argument("--rescore", help="results.json of an earlier run: read its answers again, run no model")
    parser.add_argument("--cases", type=int, default=8)
    parser.add_argument("--threads", type=int, default=8)
    parser.add_argument("--out", default="out/review")
    args = parser.parse_args()
    Path(args.out).mkdir(parents=True, exist_ok=True)

    if not args.rescore and (not args.worker or not args.models):
        parser.error("--worker and --models are needed, unless --rescore is given")
    earlier = json.loads(Path(args.rescore).read_text(encoding="utf-8")) if args.rescore else None
    commits = sorted(json.loads((FOLDER / "commit-facts.json").read_text(encoding="utf-8")))[: args.cases]
    results = []
    models = list(dict.fromkeys(r["model"] for r in earlier)) if earlier else args.models
    for model in map(Path, models):
        for index, commit in enumerate(commits):
            real = subprocess.check_output(["git", "-C", args.repo, "log", "-1", "--format=%B", commit], text=True).strip()
            planted = PLANTED[index % len(PLANTED)]
            for kind, draft in (("real", real), ("planted", real + "\n\n" + planted)):
                if earlier:
                    saved = next((r for r in earlier if r["model"] == model.name and r["commit"] == commit[:7]
                                  and r["draft"] == kind), None)
                    if saved is None:
                        continue
                    result = {k: saved[k] for k in ("event", "finish", "prompt_ms", "generation_ms", "answer")}
                    result["review"] = read_review(args, commit, draft, saved["answer"])
                else:
                    result = run_case(args, model, commit, draft)
                findings = result["review"].get("findings", [])
                model_findings = [f for f in findings if f["kind"] in (0, 1)]
                row = {"model": model.name, "commit": commit[:7], "draft": kind, **result,
                       "unsupported": sum(f["kind"] == 0 for f in findings),
                       "missing": sum(f["kind"] == 1 for f in findings),
                       "unknown_files": sum(f["kind"] == 2 for f in findings),
                       "discarded": result["review"].get("discarded", 0),
                       "unchecked": result["review"].get("unchecked", 0),
                       "suggestion": result["review"].get("suggestion") is not None,
                       "detected": kind == "planted" and any(f["kind"] == 0 and overlaps(f["quote"], planted) for f in findings),
                       "false_unsupported": sum(f["kind"] == 0 and not (kind == "planted" and overlaps(f["quote"], planted))
                                                for f in model_findings)}
                results.append(row)
                print(json.dumps({k: row[k] for k in ("model", "commit", "draft", "detected", "unsupported", "missing",
                                                      "false_unsupported", "discarded", "unchecked", "prompt_ms",
                                                      "generation_ms")}),
                      flush=True)
    (Path(args.out) / "results.json").write_text(json.dumps(results, indent=1, ensure_ascii=False), encoding="utf-8")

    print("\n| Model | Planted claim found | Other \"unsupported\" (real + planted) | \"Missing\" kept | Discarded | "
          "Unchecked | Correction | Time |")
    print("|:--|--:|--:|--:|--:|--:|--:|--:|")
    for model in dict.fromkeys(r["model"] for r in results):
        rows = [r for r in results if r["model"] == model]
        planted = [r for r in rows if r["draft"] == "planted"]
        seconds = sum((r["prompt_ms"] or 0) + (r["generation_ms"] or 0) for r in rows) / 1000 / len(rows)
        print(f"| {model} | {sum(r['detected'] for r in planted)}/{len(planted)} | "
              f"{sum(r['false_unsupported'] for r in rows)} | {sum(r['missing'] for r in rows)} | "
              f"{sum(r['discarded'] for r in rows)} | {sum(r['unchecked'] for r in rows)} | "
              f"{sum(r['suggestion'] for r in rows)}/{len(rows)} | {seconds:.0f} s |")
    return 0


if __name__ == "__main__":
    sys.exit(main())
