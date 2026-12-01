#!/usr/bin/env python3
"""Sort the functions of a stripped binary into library, runtime and application code.

    classify_functions.py <features.jsonl> <ranges.json> <out.jsonl> [--dec-dir <dir of <ea>.c files> | --dec-file <dec_all.c>]

features.jsonl comes from ida_function_features.py. ranges.json is written by hand per binary from
what the binary's own strings show (a library's error strings or module names mark where it sits,
because a linker lays one library's objects out together):

    {
      "ranges": [{"lo": "0x14028af20", "hi": "0x1402ef000", "class": "crt", "why": "operator new .. UCRT"}, ...],
      "seed_strings": [{"class": "wuffs", "re": "wuffs|^#[a-z0-9]+: "}, ...],
      "thrower_strings": "too long|invalid .* key|bad allocation|invalid string position|...",
      "neutral_callers": 100,
      "trivial_size": 48
    }

Rules, first match wins, the reason is kept per function:
  range     the function lies in a hand made range
  seed      one of its strings matches a seed pattern, or a seed's helper: every caller of the function
            is already in that class and it is not a shared helper (neutral_callers or more callers)
  stl       a throw helper, a function whose only strings are STL throw messages (hash table rehash and
            the like), or, with --dec-dir, a small one whose decompile names a std:: type
  (older wording, kept for the seed rules:) calls an STL throw helper (a function whose strings match thrower_strings: the _Xlength_error
            style shims) or, with --dec-dir, its decompile names a std:: type
  trivial   no strings or imports, at most trivial_size bytes, calls only shared helpers (accessors,
            comparators, global getters: nothing to read)
  stl-likely  no evidence of its own and either every call goes to shared helpers or stl functions (a
            throw helper counts as stl), or, with --dec-dir, it touches no globals or constants, no vtable,
            works on small structs only (largest field offset 96) and calls at most two other functions
  app       everything else, split by whether it has any app evidence (strings, imports)

The result is an estimate: "app" includes whatever library code the rules cannot recognise, which the
validation sample of the notes quantifies. Nothing here proves a function is application code.
"""
import collections
import json
import re
import sys


def parse_ea(v):
    return int(v, 16) if isinstance(v, str) else v


def load_dec_file(path):
    texts = {}
    cur = None
    buf = []
    for line in open(path, errors="replace"):
        if line.startswith("//// "):
            if cur is not None:
                texts[cur] = "".join(buf)
            parts = line.split()
            cur = int(parts[1], 16)
            buf = []
        else:
            buf.append(line)
    if cur is not None:
        texts[cur] = "".join(buf)
    return texts


def main():
    argv = sys.argv[1:]
    dec_dir = None
    dec_texts = None
    if "--dec-dir" in argv:
        i = argv.index("--dec-dir")
        dec_dir = argv[i + 1]
        del argv[i : i + 2]
    if "--dec-file" in argv:
        i = argv.index("--dec-file")
        dec_texts = load_dec_file(argv[i + 1])
        dec_dir = dec_dir or "-"
        del argv[i : i + 2]
    args = [a for a in argv if not a.startswith("--")]
    if len(args) != 3:
        sys.exit(__doc__)
    feats, rng_path, out_path = args
    cfg = json.load(open(rng_path))
    ranges = [(parse_ea(r["lo"]), parse_ea(r["hi"]), r["class"], r.get("why", "")) for r in cfg["ranges"]]
    seeds = [(re.compile(s["re"]), s["class"]) for s in cfg.get("seed_strings", [])]
    neutral_at = cfg.get("neutral_callers", 100)
    trivial_size = cfg.get("trivial_size", 48)
    thrower_rx = re.compile(cfg["thrower_strings"]) if cfg.get("thrower_strings") else None

    rows = [json.loads(line) for line in open(feats)]
    by = {r["ea"]: r for r in rows}
    callers = collections.defaultdict(set)
    for r in rows:
        for c in r["callees"]:
            callers[c].add(r["ea"])
    neutral = {e for e in by if len(callers[e]) >= neutral_at}

    cls = {}
    why = {}

    for r in rows:
        e = r["ea"]
        for lo, hi, c, w in ranges:
            if lo <= e < hi:
                cls[e], why[e] = c, "range " + w
                break

    for r in rows:
        e = r["ea"]
        if e in cls:
            continue
        for rx, c in seeds:
            if any(rx.search(s) for s in r["strings"]):
                cls[e], why[e] = c, "seed string"
                break

    for label in sorted({c for _, c in seeds}):
        grown = True
        while grown:
            grown = False
            members = {e for e, c in cls.items() if c == label}
            for e in list(members):
                for callee in by[e]["callees"]:
                    if callee in cls or callee in neutral:
                        continue
                    if callers[callee] and all(cls.get(p) == label for p in callers[callee]):
                        cls[callee], why[callee] = label, "only called from " + label
                        grown = True

    throwers = set()
    if thrower_rx:
        for r in rows:
            if r["ea"] not in cls and r["size"] <= 160 and any(thrower_rx.search(s) for s in r["strings"]):
                throwers.add(r["ea"])

    def text_of(e):
        if dec_texts is not None:
            return dec_texts.get(e)
        try:
            return open("%s/%x.c" % (dec_dir, e)).read()
        except OSError:
            return None

    def names_std(e):
        if not dec_dir:
            return False
        t = text_of(e)
        return t is not None and "std::" in t

    def max_offset(e):
        if not dec_dir:
            return None
        t = text_of(e)
        if t is None:
            return None
        best = 0
        for m in re.finditer(r"\+ (\d+)\)", t):
            best = max(best, int(m.group(1)))
        for m in re.finditer(r"\ba\d+\[(\d+)\]", t):
            best = max(best, 8 * int(m.group(1)))
        return best

    stl = set(throwers)
    for e in throwers:
        cls[e], why[e] = "stl", "throw helper (strings match thrower_strings)"
    if thrower_rx:
        for r in rows:
            e = r["ea"]
            if e in cls or not r["strings"] or r["imports"] or r["globals"]:
                continue
            if all(thrower_rx.search(x) for x in r["strings"]):
                stl.add(e)
                cls[e], why[e] = "stl", "its only strings are STL throw messages (hash table or container internals)"
    for r in rows:
        e = r["ea"]
        if e in cls or r["strings"] or r["imports"] or r["size"] > 400:
            continue
        if names_std(e):
            stl.add(e)
            cls[e], why[e] = "stl", "small, no strings, decompile names a std:: type"

    for r in rows:
        e = r["ea"]
        if e in cls or r["strings"] or r["imports"] or r["size"] > trivial_size:
            continue
        if all(c in neutral for c in r["callees"]):
            cls[e], why[e] = "trivial", "no evidence, tiny, no calls but shared helpers"

    grown = True
    while grown:
        grown = False
        for r in rows:
            e = r["ea"]
            if e in cls or r["strings"] or r["imports"] or r["size"] > 900:
                continue
            real = [c for c in r["callees"] if c not in neutral or c in throwers]
            if real and all(c in stl for c in real):
                stl.add(e)
                cls[e], why[e] = "stl-likely", "calls only stl and shared helpers"
                grown = True

    for r in rows:
        e = r["ea"]
        if e in cls or r["strings"] or r["imports"] or r["globals"] or r["rdata"] or r["vtable"] or r["size"] > 700:
            continue
        if len([c for c in r["callees"] if c not in neutral]) > 2:
            continue
        off = max_offset(e)
        if off is not None and off <= 96:
            cls[e], why[e] = "stl-likely", "small structs only, no globals or constants"

    for r in rows:
        e = r["ea"]
        if e in cls:
            continue
        evidence = bool(r["strings"] or r["imports"])
        cls[e] = "app" if evidence else "app-bare"
        why[e] = "strings/imports" if evidence else "no evidence either way"

    with open(out_path, "w") as out:
        for r in rows:
            e = r["ea"]
            out.write(json.dumps({"ea": e, "size": r["size"], "class": cls[e], "why": why[e]}) + "\n")

    n = collections.Counter(cls.values())
    b = collections.Counter()
    for r in rows:
        b[cls[r["ea"]]] += r["size"]
    total = len(rows)
    print("%-10s %6s %6s %10s" % ("class", "funcs", "pct", "bytes"))
    for c, k in sorted(n.items(), key=lambda x: -x[1]):
        print("%-10s %6d %5.1f%% %10d" % (c, k, 100.0 * k / total, b[c]))
    print("%-10s %6d" % ("total", total))


if __name__ == "__main__":
    main()
