#!/usr/bin/env python3
"""Measure the local digest of large changes (Phase 7, task 7.8) with gf_llm_worker.

For each commit, read as if its changes were staged, with the exact prompts and grammars of the application
(gf_ai_evidence --request-for <commit> --digest plan|<answers>):

- digest: one worker run per part, one after the other, then the message from the summaries;
- single: the message from the 3,072 token pack, as before task 7.8.

    python3 scripts/benchmarks/ai/digest_benchmark.py . --worker ~/.local/share/GitFlux/GitFlux/ai/engine/1/gf_llm_worker \\
        --model ~/models/qwen3/Qwen3-1.7B-Q8_0.gguf --commits e682c3d f6c5853 --out out/digest

--gpu auto|off|on is sent to the worker (task 7.9): each result records the device it ran on and, with a GPU,
the peak GPU memory sampled with nvidia-smi. Results with the GPU: docs/performance/phase7-gpu.md.

With --parallel the parts of the first commit run again with 1x8, 2x8, 3x8 and 4x6 workers x threads, to see whether
parallel workers finish the parts sooner. Results: docs/performance/phase7-digest.md.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess
import tempfile
import threading
import time


class GpuMemory:
    """Peak memory.used of the first NVIDIA GPU while the block runs, sampled every 100 ms; None without nvidia-smi."""

    def __enter__(self):
        self.peak, self._stop = None, threading.Event()
        self._thread = threading.Thread(target=self._sample, daemon=True)
        self._thread.start()
        return self

    def _sample(self):
        while not self._stop.is_set():
            try:
                out = subprocess.run(["nvidia-smi", "--query-gpu=memory.used", "--format=csv,noheader,nounits"],
                                     capture_output=True, text=True, timeout=5).stdout.split()
                if out:
                    self.peak = max(self.peak or 0, int(out[0]))
            except (OSError, ValueError, subprocess.TimeoutExpired):
                return
            self._stop.wait(0.1)

    def __exit__(self, *exc):
        self._stop.set()
        self._thread.join()


def tool(args, commit, *extra):
    command = [str(args.tool), str(args.repository), "--request-for", commit, *extra]
    return json.loads(subprocess.run(command, capture_output=True, check=True).stdout)


def worker(args, system, user, grammar, max_tokens, temperature, context, threads=0):
    request = {"protocol": 1, "model": str(args.model), "format": "qwen3_no_think", "system": system, "user": user,
               "grammar": grammar, "max_tokens": max_tokens, "threads": threads, "context_limit": context,
               "temperature": temperature, "seed": 0, "gpu": args.gpu}
    process = subprocess.run([str(args.worker)], input=json.dumps(request).encode(), capture_output=True, timeout=1800)
    last = json.loads(process.stdout.decode().splitlines()[-1])
    if last.get("event") != "done":
        raise SystemExit(f"worker: {last}")
    return last


def digest(args, commit):
    with GpuMemory() as memory:
        result = measure(args, commit)
    result["gpu_peak_mib"] = memory.peak
    return result


def measure(args, commit):
    plan = tool(args, commit, "--digest", "plan")
    result = {"commit": commit, "applies": plan["applies"], "catalogs": plan["catalogs"],
              "parts": [{"files": p["files"], "estimated_tokens": p["estimated_tokens"]} for p in plan["parts"]]}
    result["real_message"] = subprocess.run(["git", "-C", str(args.repository), "log", "-1", "--format=%B", commit],
                                            capture_output=True, text=True, check=True).stdout.strip()
    single = tool(args, commit)
    body = json.loads(single["body"])
    start = time.monotonic()
    done = worker(args, body["messages"][0]["content"], body["messages"][1]["content"], single["grammar"], 256, 0.2, 4608)
    result.update(single_seconds=round(time.monotonic() - start, 1), single_message=done["text"],
                  device=done.get("device", ""), single_prompt_ms=done["prompt_ms"],
                  single_generation_ms=done["generation_ms"], single_completion_tokens=done["completion_tokens"])
    if not plan["applies"]:
        result.update(digest_seconds=None, digest_message=None) # small change: one pass only, as in the app
        return result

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
    parser.add_argument("--gpu", choices=["auto", "off", "on"], default="auto")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    args.tool = args.tool.resolve()

    results = []
    for commit in args.commits:
        results.append(digest(args, commit))
        r = results[-1]
        print(f"{commit} on {r['device']}: {len(r['parts'])} parts, digest {r['digest_seconds']} s, "
              f"single {r['single_seconds']} s, GPU peak {r['gpu_peak_mib']} MiB\n"
              f"--- digest\n{r['digest_message']}\n--- single\n{r['single_message']}\n", flush=True)
        (args.out / "digest.json").write_text(json.dumps(results, indent=1, ensure_ascii=False), encoding="utf-8")
    if args.parallel:
        rows = parallel(args, args.commits[0])
        (args.out / "parallel.json").write_text(json.dumps(rows, indent=1, ensure_ascii=False), encoding="utf-8")


if __name__ == "__main__":
    main()
