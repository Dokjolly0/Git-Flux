"""Check the evidence packs of the C++ engine (gf_ai_evidence) with the real Qwen3 tokenizer.

Acceptance check of Phase 7 task 7.2a. For each of the 18 annotated GitFlux commits the engine builds its pack;
this script counts the pack with the real tokenizer, then checks every annotated fact the way
context_benchmark.py --facts-only does: all of its added lines must appear in the excerpts of the right file.
It also runs the watcher probe and reports how close the engine's token estimate is to the real count.

    python3 scripts/benchmarks/ai/engine_harness.py . "$TOKENIZER" --binary build/qt-linux/gf_ai_evidence

Exits with 1 when a pack goes over the budget or fewer facts than --baseline are kept.
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import subprocess
import sys

sys.dont_write_bytecode = True
import context_benchmark as cb  # noqa: E402  (initialized by cb.init below)

WATCHER = "f5d38fa1e7ff83723884afa7a72a48807508d542"


def build(binary, repo, commit, budget):
    output = subprocess.check_output([str(binary), str(repo), "--commit", commit, "--budget", str(budget)])
    return json.loads(output)


def present_additions(pack):
    """(path, added line without marker and surrounding blanks) for every excerpt line of the pack."""
    present = set()
    for excerpt in pack["excerpts"]:
        for line in excerpt["text"].split("\n"):
            if line.startswith("+"):
                present.add((excerpt["path"], line[1:].strip()))
    return present


def check_facts(binary, repo, budget):
    folder = Path(__file__).parent
    cases = json.loads((folder / "commit-facts.json").read_text(encoding="utf-8"))
    kinds = json.loads((folder / "commit-fact-kinds.json").read_text(encoding="utf-8"))
    summary, report, tokens = Counter(), {}, []
    for oid, annotations in cases.items():
        pack = build(binary, repo, oid, budget)
        real = cb.count(pack["rendered"])
        tokens.append((oid[:7], real, pack["estimated_tokens"]))
        paths = list(cb.inventory(cb.git(*cb.DIFF, "--numstat", "-z", oid, "--")))
        additions = cb.added_lines(paths, cb.git(*cb.DIFF, "-p", "-U3", oid, "--"))
        present = present_additions(pack)
        found = []
        for (label, basename, *numbers), (kind, _) in zip(annotations, kinds[oid], strict=True):
            name, = [name for name, _ in paths if name.split("/")[-1] == basename]
            hit = {(name, additions[name, line]) for line in numbers} <= present
            found.append(hit)
            summary[kind] += hit
            summary["facts"] += hit
        summary["complete_commits"] += all(found)
        report[oid[:7]] = found
    return summary, report, tokens


def check_watcher(binary, repo):
    groups = {
        "defaults": ("git_repository_watcher_service.hpp",
                     ["quietPeriod = std::chrono::milliseconds(200)", "maxWindow = std::chrono::milliseconds(1000)"]),
        "condition": ("fs_event_debouncer.cpp", ["quietElapsed || maxWindowElapsed"]),
        "per_repo": ("fs_event_debouncer.cpp", ["event.repositoryPath.lexically_normal()", "m_pendingByRepo.find(key)"]),
        "ignore": ("fs_event_classifier.cpp", [".git/objects", ".git/logs", "FsChangeClassification::Ignored"]),
    }
    result = {}
    for budget in cb.BUDGETS:
        pack = build(binary, repo, WATCHER, budget)
        found = []
        for label, (filename, markers) in groups.items():
            path = "src/core/modules/git/bl/" + filename
            texts = [e["text"] for e in pack["excerpts"] if e["path"] == path]
            if all(any(marker in text for text in texts) for marker in markers):
                found.append(label)
        result[budget] = found
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("repo", type=Path)
    parser.add_argument("tokenizer", type=Path)
    parser.add_argument("--binary", type=Path, default=Path("build/qt-linux/gf_ai_evidence"))
    parser.add_argument("--budget", type=int, default=3072)
    parser.add_argument("--baseline", type=int, default=29, help="Facts the pack must keep (rotation, path once)")
    args = parser.parse_args()
    binary = args.binary.resolve()
    cb.init(args.repo.resolve(), args.tokenizer.resolve())

    summary, report, tokens = check_facts(binary, Path("."), args.budget)
    over = [(oid, real) for oid, real, _ in tokens if real > args.budget]
    ratio = max(real / estimated for _, real, estimated in tokens if estimated)
    output = {
        "facts": dict(summary),
        "cases": report,
        "max_real_tokens": max(real for _, real, _ in tokens),
        "max_real_to_estimate": round(ratio, 4),
        "over_budget": over,
        "watcher": check_watcher(binary, Path(".")),
    }
    print(json.dumps(output, indent=2))
    if over or summary["facts"] < args.baseline:
        raise SystemExit(1)


if __name__ == "__main__":
    main()
