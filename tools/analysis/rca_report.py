#!/usr/bin/env python3
"""Run rust-code-analysis-cli over src/ and print the worst functions.

rust-code-analysis parses C++ with tree-sitter-mozcpp, which loses track of
function ends after C++20 designated initializers (`.ping = handler`). Every
function span is therefore re-checked with brace matching and spans that do
not agree are dropped and listed separately.

Usage: tools/analysis/rca_report.py [out_dir] [--top N]
"""
import argparse
import json
import os
import re
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
cache = {}


def stripped_lines(path):
    if path not in cache:
        text = open(path, errors="replace").read()
        blank = lambda m: "\n" * m.group(0).count("\n")
        text = re.sub(r'R"(\w*)\((?:.|\n)*?\)\1"', blank, text)
        text = re.sub(r"/\*(?:.|\n)*?\*/", blank, text)
        text = re.sub(r"//[^\n]*", "", text)
        text = re.sub(r'"(?:\\.|[^"\\\n])*"', '""', text)
        text = re.sub(r"'(?:\\.|[^'\\\n])+'", "''", text)
        cache[path] = text.split("\n")
    return cache[path]


def brace_end(path, start):
    lines = stripped_lines(path)
    depth = 0
    opened = False
    for i in range(start - 1, len(lines)):
        for ch in lines[i]:
            if ch == "{":
                depth += 1
                opened = True
            elif ch == "}":
                depth -= 1
                if opened and depth == 0:
                    return i + 1
        if not opened and lines[i].rstrip().endswith(";"):
            return i + 1
    return None


def collect(out_dir):
    funcs, files = [], []

    def walk(space, path):
        if space["kind"] == "function":
            m = space["metrics"]
            funcs.append(dict(file=path, name=space["name"] or "(lambda/unnamed)",
                              line=space["start_line"], end=space["end_line"],
                              cyc=m["cyclomatic"]["sum"], cog=m["cognitive"]["sum"],
                              args=m["nargs"]["total"], sloc=m["loc"]["sloc"]))
        for child in space.get("spaces", []):
            walk(child, path)

    for d, _, names in os.walk(out_dir):
        for n in names:
            doc = json.load(open(os.path.join(d, n)))
            m = doc["metrics"]
            files.append(dict(file=doc["name"], sloc=m["loc"]["sloc"], cyc=m["cyclomatic"]["sum"],
                              cog=m["cognitive"]["sum"]))
            walk(doc, doc["name"])
    return funcs, files


def show(items, key, n):
    for x in sorted(items, key=lambda x: -x[key])[:n]:
        print(f'  {x[key]:>6.0f}  {x["file"]}:{x["line"]}  {x["name"]}')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out_dir", nargs="?", default=os.path.join(ROOT, "build-rca"))
    ap.add_argument("--top", type=int, default=15)
    ap.add_argument("--reuse", action="store_true", help="skip the analysis run, read existing json")
    args = ap.parse_args()

    if not args.reuse:
        os.makedirs(args.out_dir, exist_ok=True)
        subprocess.run(["rust-code-analysis-cli", "-m", "-p", "src", "-I", "*.cpp", "*.h", "*.hpp",
                        "-X", "*/External/*", "-O", "json", "--pr", "-o", args.out_dir, "-j", "8"],
                       cwd=ROOT, check=True)

    os.chdir(ROOT)
    funcs, files = collect(args.out_dir)
    good, bad = [], []
    for f in funcs:
        end = brace_end(f["file"], f["line"])
        (good if end is not None and abs(end - f["end"]) <= 1 else bad).append(f)

    print(f"{len(files)} files, {sum(f['sloc'] for f in files):.0f} sloc, {len(funcs)} functions")
    print(f"{len(good)} spans confirmed, {len(bad)} rejected as parser artefacts")
    for x in sorted(bad, key=lambda x: -x["sloc"])[:5]:
        print(f'  rejected {x["file"]}:{x["line"]} {x["name"]} (claimed {x["sloc"]:.0f} sloc)')
    print(f"\ncyclomatic >= 30: {sum(f['cyc'] >= 30 for f in good)}, >= 50: {sum(f['cyc'] >= 50 for f in good)}")
    print(f"cognitive  >= 25: {sum(f['cog'] >= 25 for f in good)}, >= 50: {sum(f['cog'] >= 50 for f in good)}")
    print(f"args >= 8: {sum(f['args'] >= 8 for f in good)}, sloc >= 200: {sum(f['sloc'] >= 200 for f in good)}")
    print("\ncyclomatic"); show(good, "cyc", args.top)
    print("\ncognitive"); show(good, "cog", args.top)
    print("\nsloc"); show(good, "sloc", args.top)
    print("\nfile cyclomatic sum")
    for x in sorted(files, key=lambda x: -x["cyc"])[:args.top]:
        print(f'  {x["cyc"]:>6.0f}  sloc {x["sloc"]:>5.0f}  {x["file"]}')


if __name__ == "__main__":
    sys.exit(main())
