#!/usr/bin/env python3
"""Build the per function table of a binary and fill it from what the repo and notes already cite.

    functions_table.py [--features f.jsonl] <classes.jsonl> <out.tsv> <cited.json> <path>...

classes.jsonl comes from classify_functions.py. Every <path> (file, or directory searched recursively for
.cpp .h .md .py .sh .c .json .txt, third party folders skipped) is searched for `sub_<hex>` and bare
`0x14....` addresses; an address inside a function marks that function as cited by that file. Columns:
ea, size, class, status, our_code, notes. status starts as irrelevant:<library>, trivial, open? (no
evidence either way), open, and becomes `cited` where a source or note names the function. Fill
status (ported, ported-partial, gap, irrelevant, dead) and our_code by hand while reading: rows of an
existing out.tsv whose status is not one of the automatic ones keep their status, our_code and notes.
With --features, an open function that a cited function calls gets "callee of <addr>" in notes: its parent was
ported as a whole, so it is probably covered, look at it after the parent.
Addresses are taken as written: a stale citation from an older build is not detected.
"""
import bisect
import collections
import json
import os
import re
import sys

ADDR = re.compile(r"(?i)\bsub_([0-9a-f]{9,10})\b|\b0x(1[48][0-9a-f]{7,8})\b")
TEXT = (".cpp", ".h", ".md", ".py", ".sh", ".c", ".json", ".txt")
STATUS = {
    "app": "open",
    "app-bare": "open?",
    "trivial": "trivial",
    "stl": "irrelevant:stl",
    "stl-likely": "irrelevant:stl?",
    "thunks": "irrelevant:thunk",
    "stl-regex": "irrelevant:stl",
    "windows": "irrelevant:windows",
    "rapidjson": "irrelevant:library",
    "msdfgen": "irrelevant:library",
}


AUTO = set(STATUS.values()) | {"irrelevant:library", "cited"}


def main():
    argv = sys.argv[1:]
    features = None
    if "--features" in argv:
        i = argv.index("--features")
        features = argv[i + 1]
        del argv[i : i + 2]
    if len(argv) < 4:
        sys.exit(__doc__)
    classes_path, out_path, cited_path = argv[:3]
    paths = argv[3:]

    kept = {}
    if os.path.exists(out_path):
        for line in list(open(out_path))[1:]:
            col = line.rstrip("\n").split("\t")
            if len(col) >= 6 and col[3] not in AUTO:
                kept[int(col[0], 16)] = col[3:6]

    cl = {}
    for line in open(classes_path):
        r = json.loads(line)
        cl[r["ea"]] = r
    starts = sorted(cl)

    found = collections.defaultdict(set)

    def scan(path):
        try:
            text = open(path, errors="replace").read()
        except OSError:
            return
        label = os.path.basename(path) if path.endswith(".md") and "NOTES" in path else path
        for m in ADDR.finditer(text):
            found[int(m.group(1) or m.group(2), 16)].add(label)

    for p in paths:
        if os.path.isdir(p):
            for dp, dn, fn in os.walk(p):
                if "External" in dp or "build" in dp.split(os.sep):
                    continue
                for f in fn:
                    if f.endswith(TEXT):
                        scan(os.path.join(dp, f))
        else:
            scan(p)

    hit = collections.defaultdict(set)
    for a, labs in found.items():
        i = bisect.bisect_right(starts, a) - 1
        if i >= 0 and a < starts[i] + cl[starts[i]]["size"]:
            hit[starts[i]] |= labs

    parent = {}
    if features:
        for line in open(features):
            r = json.loads(line)
            if r["ea"] in hit:
                for c in r["callees"]:
                    parent.setdefault(c, r["ea"])

    with open(out_path, "w") as out:
        out.write("ea\tsize\tclass\tstatus\tour_code\tnotes\n")
        for ea in starts:
            r = cl[ea]
            status = STATUS.get(r["class"], "irrelevant:library")
            our = notes = ""
            if ea in hit:
                labs = sorted(hit[ea])
                our = "; ".join(x for x in labs if not x.startswith("NOTES"))[:200]
                notes = "; ".join(x for x in labs if x.startswith("NOTES"))[:200]
                if status in ("open", "open?", "trivial", "irrelevant:stl?"):
                    status = "cited"
            if status in ("open", "open?") and ea in parent and not notes:
                notes = "callee of %x" % parent[ea]
            if ea in kept:
                status, our, notes = kept[ea]
            out.write("%x\t%d\t%s\t%s\t%s\t%s\n" % (ea, r["size"], r["class"], status, our, notes))

    json.dump({hex(k): sorted(v) for k, v in hit.items()}, open(cited_path, "w"))
    app = [e for e in starts if cl[e]["class"] in ("app", "app-bare")]
    cited = [e for e in app if e in hit]
    print("cited functions", len(hit), "| app candidates", len(app), "cited", len(cited))
    print("bytes of app candidates %d, cited %d" % (sum(cl[e]["size"] for e in app), sum(cl[e]["size"] for e in cited)))


if __name__ == "__main__":
    main()
