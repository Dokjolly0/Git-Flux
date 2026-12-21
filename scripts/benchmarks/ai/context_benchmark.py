"""Offline Phase 7 experiment. Aggregate history or check fixed GitFlux examples."""
import argparse
from collections import Counter
import hashlib
from itertools import zip_longest
import json
import math
import os
from pathlib import Path
import re
import statistics
import subprocess

from tokenizers import Tokenizer
import context_selection as selection


TOKENIZER_SHA = "aeb13307a71acd8fe81861d94ad54ab689df773318809eed3cbe794b4492dae4"
BUDGETS = (1024, 3072, 8192)
GIT = ["git", "--no-pager", "--no-optional-locks", "--no-replace-objects", "-c", "core.fsmonitor=false"]
DIFF = ["diff-tree", "--root", "--no-commit-id", "-r", "--no-color", "--no-ext-diff",
        "--no-textconv", "--find-renames=50%", "--diff-algorithm=myers", "--abbrev=7"]
CC = re.compile(r"^[a-z]+(\([^()]+\))?!?: .+")
EXTERNAL = re.compile(
    r"https?://\S+|\S+@\S+|\b[A-Z][A-Z0-9]+-\d+\b|#\d+|\b[0-9a-f]{7,64}\b"
    r"|(?i:\b(?:task|issue|ticket)\s*#?\d+(?:\.\d+)*)"
    r"|(?im:^(?:co-authored-by|signed-off-by|reviewed-by):.*$)")
WORD = re.compile(r"\b[A-Za-z][A-Za-z0-9_]{3,}\b")
SYMBOL = re.compile(r"[a-z][A-Z]|_|\d")
SKIP = re.compile(r"(?i)(?:^|/)(?:\.env(?:\..*)?|id_rsa|vendor|node_modules|generated)(?:/|$)"
                  r"|\.(?:pem|pfx|key|lock|min\.js|pb\.go|pb\.cc|pb\.h)$|(?:package-lock|yarn\.lock)\b")


def git(*args):
    return subprocess.check_output(GIT + list(args))


def inventory(raw):
    parts = iter(raw.rstrip(b"\0").split(b"\0")) if raw else iter(())
    for field in parts:
        add, remove, name = field.split(b"\t", 2)
        if not name:
            name = next(parts) + b" -> " + next(parts)
        yield name.decode(errors="replace"), sum(int(n) for n in (add, remove) if n != b"-")


def fragments(patch):
    """Keep contiguous runs of changed lines. A new hunk starts a new run."""
    run, length = [], 0
    for line in patch.splitlines():
        change = line[:1] in ("+", "-") and 1 < len(line) <= 320
        if not change or length + len(line) > 320:
            if run:
                yield "\n".join(run)
            run, length = [], 0
        if change:
            run.append(line)
            length += len(line)
    if run:
        yield "\n".join(run)


def words(text):
    return {m[0].lower() for m in WORD.finditer(text)}


def title_terms(text):
    """Broader, independent probe for short commit subjects without explicit symbols."""
    split = re.sub(r"([a-z])([A-Z])", r"\1 \2", text)
    return set(re.findall(r"[a-z]{5,}", split.lower())) - {
        "about", "after", "before", "between", "could", "della", "delle", "dello",
        "during", "first", "other", "their", "these", "through", "using",
        "which", "while", "without", "would",
    }


def candidates(paths, patch, count):
    """No subject, body, branch, issue number or historical message as input."""
    sections = re.split(rb"(?m)^diff --git ", patch)[1:]
    if len(sections) != len(paths):
        raise ValueError("File counts differ between numstat and patch")
    files = []
    for (name, _), section in zip(paths, sections):
        if SKIP.search(name):
            continue
        hunks = section.partition(b"\n@@ ")[2].decode(errors="replace")
        # Strip hunk headers, so function names outside changed lines don't affect recall.
        changes = re.sub(r"(?m)^(?:@@ )?-\d+(?:,\d+)? \+\d+(?:,\d+)? @@.*$", "", hunks)
        items = []
        for fragment in fragments(changes):
            terms = set(WORD.findall(fragment))
            pairs = "\n+" in "\n" + fragment and "\n-" in "\n" + fragment
            score = 2 * pairs + sum(bool(SYMBOL.search(term)) for term in terms)
            text = name + "\n" + fragment + "\n"
            items.append((score, count(text), {w.lower() for w in terms}, text, title_terms(fragment)))
        if items:
            files.append(items)
    return files


def by_round(files):
    return [cell for row in zip_longest(*files) for cell in row if cell is not None]


def balanced(group):
    """Alternate source order and salience. Promote decision points on priority turns."""
    def value(item):
        code = item[3].partition("\n")[2]
        guard = re.search(r"\b(?:if|switch|match|case|assert)\b|&&|\|\|", code)
        return item[0] + (6 if guard else 0)

    preferred = iter(sorted(range(len(group)), key=lambda i: -value(group[i])))
    natural = iter(range(len(group)))
    seen = set()
    for turn in range(len(group)):
        source = preferred if turn % 2 else natural
        index = next(i for i in source if i not in seen)
        seen.add(index)
        yield group[index]


def orders(files):
    ranked = [sorted(group, key=lambda x: -x[0]) for group in files]
    ranked.sort(key=lambda group: -group[0][0])
    return {"rotation": by_round(files), "ranked": by_round(ranked),
            "balanced": by_round([balanced(group) for group in files])}


def select(order, header, budget, count):
    left = budget - count(header)
    picked, prose, packet = set(), set(), [header]
    for _, size, terms, text, lexemes in order:
        if size <= left:
            left -= size
            picked.update(terms)
            prose.update(lexemes)
            packet.append(text)
        if left <= 0:
            break
    # The tokenizer may merge across adjacent fragments. Check the actual concatenation.
    if count("".join(packet)) > budget:
        raise ValueError("Packet over budget")
    return picked, prose, packet


def large_profile(oid, paths, count):
    """Measure a separate summary for mass changes. Do not emit any paths or raw inventory."""
    from heapq import nlargest
    statuses = iter(git(*DIFF, "--name-status", "-z", oid, "--").rstrip(b"\0").split(b"\0"))
    counts = Counter()
    groups = {}
    for index, status in enumerate(statuses):
        flag = status[:1].decode()
        counts[flag] += 1
        path = next(statuses)
        if flag in ("C", "R"):
            path = next(statuses)
        directory = path.split(b"/", 1)[0].decode(errors="replace") if b"/" in path else "."
        groups.setdefault(directory, []).append(paths[index])
    if sum(counts.values()) != len(paths):
        raise ValueError("File counts differ between numstat and name-status")

    def churn(entries):
        return sum(n for _, n in entries)

    summary = [f"{len(paths)} files, {churn(paths)} lines, {dict(counts)}\n"]
    for folder, entries in nlargest(8, groups.items(), key=lambda item: churn(item[1])):
        summary.append(f"{folder} {len(entries)} files {churn(entries)} lines\n")
        for path, n in nlargest(3, entries, key=lambda x: x[1]):
            summary.append(f"{n} {path}\n")
    return dict(files=len(paths), status=counts, folders=len(groups),
                busiest=max(map(len, groups.values())), tokens=count("".join(summary)))


def measure(row, count):
    oid, title, body = row
    raw = git(*DIFF, "--numstat", "-z", oid, "--")
    paths = list(inventory(raw))
    listing = raw.replace(b"\0", b"\n").decode(errors="replace")
    prefix = CC.match(title)
    r = dict(files=len(paths), lines=sum(n for _, n in paths), inv_bytes=len(raw),
             inv_tokens=count(listing), cc=bool(prefix), scope=bool(prefix and prefix[1]),
             body=bool(body.strip()), title_chars=len(title))
    if r["files"] > 1000 or r["lines"] > 50000:
        if r["files"] > 1000:
            r["profile"] = large_profile(oid, paths, count)
        r["skipped"] = "files" if r["files"] > 1000 else "lines"
        return r
    with subprocess.Popen(GIT + DIFF + ["-p", "-U3", oid, "--"], stdout=subprocess.PIPE) as proc:
        patch = proc.stdout.read(8 * 1024 * 1024 + 1)
        if len(patch) > 8 * 1024 * 1024:
            r["skipped"] = "bytes"
            proc.kill()
            return r
        if proc.wait():
            raise ValueError("Could not read patch")
    r["patch_bytes"] = len(patch)
    r["lost_8k"] = bool(re.compile(rb"(?m)^diff --git ").search(patch, 8192))
    files = candidates(paths, patch, count)
    streams = orders(files)
    # Messages participate only in evaluation. Terms already present in paths are trivial hits.
    message = EXTERNAL.sub(" ", re.sub(r"^[a-z]+(?:\([^()]+\))?!?: ", "", title) + "\n" + body)
    targets = {w.lower() for w in WORD.findall(message) if SYMBOL.search(w)}
    path_words = words("\n".join(name for name, _ in paths))
    r["mentioned"] = len(targets - path_words)
    available = set()
    title_pool = set()
    for _, _, terms, _, lexemes in streams["rotation"]:
        title_pool.update(lexemes)
        available.update(terms)
    reference = (targets - path_words) & available
    r["anchors"] = len(reference)
    subject = EXTERNAL.sub(" ", re.sub(r"^[a-z]+(?:\([^()]+\))?!?: ", "", title))
    subject_terms = title_terms(subject) - title_terms("\n".join(name for name, _ in paths))
    subject_reference = subject_terms & title_pool
    r["title_matches"] = len(subject_reference)
    r["title_words"] = len(subject_terms)
    r["fragments"] = len(streams["rotation"])
    for limit in BUDGETS:
        header = listing
        if r["inv_tokens"] > limit // 3:
            header = f"{len(paths)} files, {r['lines']} lines\n"
        for label, stream in streams.items():
            present, prose, packet = select(stream, header, limit, count)
            r[f"{label}_{limit}"] = len(reference & present)
            r[f"title_{label}_{limit}"] = len(subject_reference & prose)
            if label == "rotation":
                r[f"partial_{limit}"] = len(packet) - 1 < len(stream)
        if limit == 3072:
            variants = {"structured": selection.structured(paths, patch, SKIP),
                        "compact": selection.unpack(streams["rotation"])}
            for label, order in variants.items():
                pieces = selection.encode(order, header, limit, count)
                # Ignore paths, delimiters and function captions in both lexical scores.
                edits = "\n".join(line[1:] for piece in pieces for line in piece.split("\n")[1:]
                                  if line[:1] in ("+", "-") and line != "--")
                r[f"{label}_3072"] = len(reference & words(edits))
                r[f"title_{label}_3072"] = len(subject_reference & title_terms(edits))
    return r


def watcher_probe():
    """Check four predetermined groups of strings, only in their actual source files."""
    oid = "f5d38fa1e7ff83723884afa7a72a48807508d542"
    raw = git(*DIFF, "--numstat", "-z", oid, "--")
    header = raw.replace(b"\0", b"\n").decode()
    paths = list(inventory(raw))
    patch = git(*DIFF, "-p", "-U3", oid, "--")
    files = candidates(paths, patch, count)
    checks = {
        "defaults": ("git_repository_watcher_service.hpp",
                     ["quietPeriod = std::chrono::milliseconds(200)",
                      "maxWindow = std::chrono::milliseconds(1000)"]),
        "condition": ("fs_event_debouncer.cpp", ["quietElapsed || maxWindowElapsed"]),
        "per_repo": ("fs_event_debouncer.cpp",
                     ["event.repositoryPath.lexically_normal()", "m_pendingByRepo.find(key)"]),
        "ignore": ("fs_event_classifier.cpp",
                   [".git/objects", ".git/logs", "FsChangeClassification::Ignored"]),
    }
    out = {}
    changed = selection.filtered(files, balanced)
    blocks = selection.structured(paths, patch, SKIP)
    for limit in BUDGETS:
        streams = orders(files)
        methods = {name: select(order, header, limit, count)[2][1:] for name, order in streams.items()}
        methods["rotation_compact"] = selection.encode(selection.unpack(streams["rotation"]), header, limit, count)
        methods["filtered"] = selection.encode(changed, header, limit, count, compact=False)
        methods["compact"] = selection.encode(changed, header, limit, count)
        methods["structured"] = selection.encode(blocks, header, limit, count)
        for method, packet in methods.items():
            found = []
            for label, (filename, markers) in checks.items():
                path = "src/core/modules/git/bl/" + filename + "\n"
                pieces = [piece for piece in packet if piece.startswith(path)]
                if all(any(marker in piece for piece in pieces) for marker in markers):
                    found.append(label)
            out[f"{method}_{limit}"] = found
    return out


def added_lines(paths, patch):
    """Resolve annotations against the actual additions without reading the working tree."""
    additions = {}
    sections = re.split(rb"(?m)^diff --git ", patch)[1:]
    for (name, _), file in zip(paths, sections, strict=True):
        location = None
        for line in file.decode(errors="replace").split("\n"):
            match = re.match(r"^@@ -\d+(?:,\d+)? \+(\d+)", line)
            if match:
                location = int(match[1])
            elif location is not None and line.startswith((" ", "+")):
                if line.startswith("+"):
                    additions[name, location] = line[1:].strip()
                location += 1
    return additions


def fact_probe():
    """Only score after building packets. Each fixed fact needs all of its lines in the right file."""
    folder = Path(__file__).parent
    cases = json.loads((folder / "commit-facts.json").read_text(encoding="utf-8"))
    kinds = json.loads((folder / "commit-fact-kinds.json").read_text(encoding="utf-8"))
    if kinds.keys() != cases.keys() or any(len(kinds[o]) != len(cases[o]) for o in cases):
        raise ValueError("Fact kinds do not match the annotations")
    report = {}
    for oid, annotations in cases.items():
        raw = git(*DIFF, "--numstat", "-z", oid, "--")
        header = raw.replace(b"\0", b"\n").decode(errors="replace")
        paths = list(inventory(raw))
        if count(header) > 1024:
            header = f"{len(paths)} files, {sum(n for _, n in paths)} lines\n"
        patch = git(*DIFF, "-p", "-U3", oid, "--")
        files = candidates(paths, patch, count)
        streams = orders(files)
        packets = {name: select(order, header, 3072, count)[2][1:] for name, order in streams.items()}
        packets["rotation_compact"] = selection.encode(selection.unpack(streams["rotation"]), header, 3072, count)
        packets["structured"] = selection.encode(selection.structured(paths, patch, SKIP), header, 3072, count)
        additions = added_lines(paths, patch)
        facts = []
        for label, basename, *numbers in annotations:
            name, = [name for name, _ in paths if name.split("/")[-1] == basename]
            markers = {(name, additions[name, line]) for line in numbers}
            if not markers or any(not text for _, text in markers):
                raise ValueError(f"Invalid annotation for {oid}: {label}")
            facts.append(markers)
        found = {}
        for method, packet in packets.items():
            present = set()
            for piece in packet:
                path, _, body = piece.partition("\n")
                present.update((path, line[1:].strip()) for line in body.split("\n") if line.startswith("+"))
            found[method] = [fact <= present for fact in facts]
        report[oid[:7]] = found
    short = {oid[:7]: entries for oid, entries in kinds.items()}
    summary = {}
    for method in next(iter(report.values())):
        stat = summary.setdefault(method, Counter())
        for oid, found in report.items():
            stat["complete_commits"] += all(found[method])
            for (kind, _), hit in zip(short[oid], found[method], strict=True):
                stat[kind] += hit
                stat["facts"] += hit
    totals = Counter(kind for entries in kinds.values() for kind, _ in entries)
    return {"cases": report, "kinds": dict(totals), "summary": summary}


def quantiles(data):
    ordered = sorted(data)
    if not data:
        return None
    return dict(median=statistics.median(data), p95=ordered[math.ceil(0.95 * len(data)) - 1],
                maximum=ordered[-1])


def summarize(rows):
    measured = [r for r in rows if "anchors" in r]
    eligible = [r for r in measured if r["anchors"]]
    subjects = [r for r in measured if r["title_matches"]]
    result = {"total": len(rows), "patches": len(measured), "eligible": len(eligible),
              "without_fragments": sum(not r["fragments"] for r in measured),
              "mentioned": sum(r["mentioned"] for r in measured),
              "anchors": sum(r["anchors"] for r in eligible),
              "lost_8k": sum(r["lost_8k"] for r in measured),
              "single_file": sum(r["files"] == 1 for r in rows)}
    result["mass_changes"] = [r["profile"] for r in rows if "profile" in r]
    result["skipped"] = Counter(r["skipped"] for r in rows if "skipped" in r)
    result["title_words"] = sum(r["title_words"] for r in measured)
    for key in ("body", "cc", "scope"):
        result[key] = sum(r[key] for r in rows)
    for key in ("files", "title_chars", "inv_bytes", "inv_tokens", "lines", "patch_bytes"):
        result[key] = quantiles([r[key] for r in rows if key in r])
    result["inventory_over"] = {b: sum(r["inv_tokens"] > b for r in rows)
                                for b in (*BUDGETS, 4096)}
    for b in BUDGETS:
        partial = [r for r in eligible if r[f"partial_{b}"]]
        groups = [("all", eligible), ("partial", partial), ("titles", subjects)]
        if b == 3072:
            groups.append(("titles_partial", [r for r in subjects if r[f"partial_{b}"]]))
        for group, sample in groups:
            field = "title_matches" if group.startswith("titles") else "anchors"
            prefix = "title_" if group.startswith("titles") else ""
            stat = {"commits": len(sample), "anchors": sum(r[field] for r in sample)}
            methods = ["rotation", "ranked", "balanced"]
            if b == 3072:
                methods += ["compact", "structured"]
            for method in methods:
                key = f"{prefix}{method}_{b}"
                stat[method] = sum(r[key] for r in sample)
                stat[method + "_all"] = sum(r[key] == r[field] for r in sample)
                if method != "rotation":
                    base = f"{prefix}rotation_{b}"
                    stat[method + "_wins"] = sum(r[key] > r[base] for r in sample)
                    stat[method + "_losses"] = sum(r[key] < r[base] for r in sample)
                    stat[method + "_ties"] = sum(r[key] == r[base] for r in sample)
            result[f"{b}_{group}"] = stat
    return result


def history(revision, limit=None):
    rev = git("rev-parse", "--verify", "--end-of-options", revision + "^{commit}").decode().strip()
    if git("rev-parse", "--is-shallow-repository").strip() != b"false":
        raise ValueError("Requires a complete history")
    options = [f"-{limit}"] if limit else []
    records = git("log", "--no-merges", *options, "-z", "--format=%H%x00%s%x00%b", rev, "--")
    fields = records.decode(errors="replace").split("\0")
    if len(fields) % 3 != 1 or fields[-1]:
        raise ValueError("Unexpected log format")
    return list(zip(fields[::3], fields[1::3], fields[2::3]))


def style_backtest(rows):
    """Predict presence only, never infer or copy identifiers from neighboring commits."""
    scores = {}
    for oid, subject, body in rows[:100]:
        if not git("show", "-s", "--format=%P", oid, "--").strip():
            continue
        prior = history(oid + "^")
        for size in (20, 50, 100, None):
            if size and size > len(prior):
                continue
            stats = scores.setdefault("all" if size is None else str(size), Counter())
            window = prior[:size]
            stats["trials"] += 1
            for key, test in (("body", lambda s, b: bool(b.strip())),
                              ("scope", lambda s, b: bool(CC.match(s) and CC.match(s)[1]))):
                present = sum(test(s, b) for _, s, b in window)
                stats[key] += ((2 * present > len(window)) == test(subject, body))
    return scores


def recent_style(rows):
    """Use only the parent's history for training. Predict an exact scope before scoring it."""
    from functools import lru_cache

    @lru_cache(maxsize=512)
    def paths(oid):
        paths = git(*DIFF, "--name-only", "-z", oid, "--").rstrip(b"\0").split(b"\0")
        directories = {p.rsplit(b"/", 1)[0] for p in paths if b"/" in p}
        return set(paths), directories, {p.split(b"/", 1)[0] for p in directories}

    def scope(subject):
        prefix = CC.match(subject)
        return prefix[1] if prefix and prefix[1] else None

    def predict(target, prior):
        evidence, votes = Counter(), Counter()
        body, scoped = 0, 0
        for age, (oid, title, text) in enumerate(prior):
            weight = 50 - age
            body += weight * bool(text.strip())
            label = scope(title)
            if label:
                scoped += weight
                votes[label] += weight
                old = paths(oid)
                factor = next((w for a, b, w in zip(target, old, (8, 4, 2)) if a & b), 1)
                evidence[label] += weight * factor
        def winner(table):
            return table.most_common(1)[0][0] if table else None
        return body > 1275 / 2, scoped > 1275 / 2, winner(votes), winner(evidence), set(votes)

    results = {}
    for start in (0, 100):
        stats = Counter()
        for oid, title, text in rows[start:start+100]:
            if not git("show", "-s", "--format=%P", oid, "--").strip():
                continue
            prior = history(oid + "^", 50)
            if len(prior) != 50:
                continue
            body, present, common, by_path, known = predict(paths(oid), prior)
            expected = scope(title)
            stats["trials"] += 1
            stats["no_body"] += not text.strip()
            stats["body"] += body == bool(text.strip())
            stats["presence"] += present == bool(expected)
            stats["combined"] += (by_path if present else None) == expected
            if expected:
                stats["scoped"] += 1
                stats["seen"] += expected in known
                stats["common"] += common == expected
                stats["by_path"] += by_path == expected
                stats["path_wins"] += by_path == expected and common != expected
                stats["path_losses"] += common == expected and by_path != expected
        results[str(start)] = stats
    return results


def init(repo, tokenizer):
    global encoder
    os.chdir(repo)
    os.environ.update(GIT_OPTIONAL_LOCKS="0", GIT_NO_LAZY_FETCH="1", GIT_TERMINAL_PROMPT="0",
                      TOKENIZERS_PARALLELISM="false")
    if hashlib.sha256(tokenizer.read_bytes()).hexdigest() != TOKENIZER_SHA:
        raise ValueError("Unexpected tokenizer.json")
    encoder = Tokenizer.from_file(str(tokenizer))


def count(text):
    return len(encoder.encode(text, add_special_tokens=False).ids)


def run(row):
    return measure(row, count)


if __name__ == "__main__":
    from concurrent.futures import ProcessPoolExecutor

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("repo", type=Path)
    parser.add_argument("tokenizer", type=Path)
    parser.add_argument("--rev", default="HEAD")
    probes = parser.add_mutually_exclusive_group()
    probes.add_argument("--facts-only", action="store_true", help="Run the 18 annotated GitFlux cases only")
    probes.add_argument("--watcher-only", action="store_true", help="Run the GitFlux watcher probe only")
    parser.add_argument("--jobs", default=2, type=int)
    args = parser.parse_args()
    inputs = (args.repo.resolve(), args.tokenizer.resolve())
    init(*inputs)
    if args.facts_only or args.watcher_only:
        print(json.dumps(fact_probe() if args.facts_only else watcher_probe(), indent=2))
        raise SystemExit(0)
    commits = history(args.rev)
    with ProcessPoolExecutor(max_workers=args.jobs, initializer=init, initargs=inputs) as pool:
        results = list(pool.map(run, commits, chunksize=4))
    print(json.dumps({"history": summarize(results), "recent": summarize(results[:100]),
                      "backtest": style_backtest(commits), "weighted_style": recent_style(commits)},
                     ensure_ascii=False, indent=2))
