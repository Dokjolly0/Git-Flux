"""Experimental selectors for the offline Phase 7 benchmark, never called by the app."""
from collections import defaultdict
import re

PREAMBLE = re.compile(r'^.\s*(?:#\s*(?:include\b|pragma\s+once\b)|(?:inline\s+)?namespace\b)')


def weight(name):
    name = name.lower()
    if name.endswith((".md", ".rst", ".cmake", "cmakelists.txt", ".txt", ".yml", ".yaml", ".json")):
        return 1
    if re.search(r'(?:^|/)(?:test[s]?|spec)(?:/|_)|(?:[._]tests?|_spec)\.', name):
        return 2
    if name.endswith((".h", ".hpp", ".hh", ".hxx")):
        return 3
    return 4


def filtered(files, balanced):
    timeline = []
    for group in files:
        kept = []
        for item in group:
            name, _, data = item[3].partition("\n")
            body = "\n".join(line for line in data.splitlines() if not PREAMBLE.match(line))
            if body.strip():
                kept.append((*item[:3], name + "\n" + body + "\n", item[4]))
        if kept:
            for i, item in enumerate(balanced(kept)):
                path, _, text = item[3].partition("\n")
                timeline.append(((i + 0.5) / weight(path), path, text))
    return [(path, '', body) for _, path, body in sorted(timeline, key=lambda x: x[0])]

HUNK = re.compile(r'^@@ -\d+(?:,\d+)? \+\d+(?:,\d+)? @@(.*)$', re.M)
DECISION = re.compile(r'\b(?:if|switch|match|case|assert|unless|when|while)\b')
WORDS = re.compile(r"\w+")
RESULT = re.compile(r'\b(?:return|throw|break|continue|yield)\b')


def runs(section):
    """Only +/- lines can serve as evidence. Hunk context is an optional caption."""
    caption = ""
    items = []
    for line in section.decode(errors="replace").split("\n"):
        match = HUNK.match(line)
        if not match and line[:1] in ("+", "-") and len(line) <= 320:
            if not PREAMBLE.match(line) and line[1:].strip():
                items.append(line[0] + line[1:].strip())
            continue
        if items:
            yield caption, items
            items = []
        if match:
            caption = match[1].strip()[:96]


def statements(lines):
    """Group continuations, adjacent replacements, declarations and guard/return pairs."""
    start = 0
    for i, line in enumerate(lines):
        here = line[1:]
        nxt = lines[i+1] if i+1 < len(lines) else ""
        if nxt and sum(len(s) for s in lines[start:i+2]) < 380:
            body = nxt[1:]
            if (here.endswith((",", "||", "&&", "=", "(", "\\"))
                    or (line.startswith("-") and nxt.startswith("+"))
                    or (DECISION.search(here) and (RESULT.search(body) or here.endswith("{")))
                    or here.startswith(("//", "/*", "*", "# "))
                    or body in ("}", "};") or here in ("{", "else", "else {")):
                continue
            # Keep a definition next to a use in a guard, even across a second definition.
            binding = re.search(r"\b([A-Za-z_]\w*)\s*=(?!=)", here)
            if binding and not DECISION.search(here) and "for (" not in here:
                if any(binding[1] in WORDS.findall(other) for other in lines[i+1:i+3]):
                    continue
        yield "\n".join(lines[start:i+1])
        start = i+1


def priority(block):
    key = "\n" + block
    return (5 * bool(DECISION.search(block))
            + 4 * bool("&&" in block or "||" in block)
            + 4 * bool("\n+" in key and "\n-" in key)
            + 3 * bool(RESULT.search(block))
            + 3 * bool(re.search(r'\b\d+\b|["\x27].+?["\x27]', block))
            + 3 * bool(re.search(r'(?<![=<>!])=(?!=)', block))
            + min(4, len(set(re.findall(r'\w+\s*\(', block)))))


def structured(paths, patch, skip):
    sections = re.split(rb"(?m)^diff --git ", patch)[1:]
    if len(sections) != len(paths):
        raise ValueError("File counts differ between numstat and patch")
    timeline = []
    for (name, _), section in zip(paths, sections):
        if skip.search(name):
            continue
        offset = section.find(b"\n@@ ")
        if offset < 0:
            continue
        units = [(priority(body), caption, body)
                 for caption, lines in runs(section[offset+1:])
                 for body in statements(lines)]
        if not units:  # Keep a change consisting only of includes or a namespace declaration.
            units = [(0, "", line) for line in section[offset+1:].decode(errors="replace").split("\n")
                     if line[:1] in ("+", "-") and len(line) <= 320 and PREAMBLE.match(line)]
        for idx, (_, caption, body) in enumerate(sorted(units, key=lambda x: -x[0])):
            timeline.append(((idx + 0.5) / weight(name), name, caption, body))
    return [(name, caption, body) for _, name, caption, body in sorted(timeline, key=lambda x: x[0])]


def unpack(order):
    """Turn benchmark fragments into (path, caption, text) without changing their order."""
    return [(path, "", text.rstrip("\n"))
            for path, _, text in (item[3].partition("\n") for item in order)]


def encode(order, header, limit, count, compact=True):
    selected = defaultdict(list)
    left = limit - count(header)
    for name, caption, text in order:
        once = compact and name in selected
        prefix = ("--\n" if once else name + "\n") + ("@@ " + caption + "\n" if caption else "")
        data = prefix + text + "\n"
        size = count(data)
        if size <= left:
            left -= size
            selected[name].append(data)
        if left <= 3:
            break
    pieces = (["".join(blocks) for blocks in selected.values()] if compact
              else [item for blocks in selected.values() for item in blocks])
    if count(header + "".join(pieces)) > limit:
        raise ValueError("Packet over budget")
    return pieces
