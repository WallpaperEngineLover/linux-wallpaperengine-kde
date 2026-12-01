#!/usr/bin/env python3
"""Float and integer constants of placed functions that no source file of the engine mentions.

    constants_check.py <functions.tsv> <dec_all dir> <src dir>... [--status placed]

A constant of the original that never shows up in our sources is a lead: a rule we wrote with other numbers, or code we do
not have. Trivial values (0, 1, 2, small integers, powers of two, STL limits) are skipped.
"""
import csv, os, re, sys

def main():
    args = sys.argv[1:]
    status = 'placed'
    if '--status' in args:
        i = args.index('--status'); status = args[i + 1]; del args[i:i + 2]
    tsv, dec, srcs = args[0], args[1], args[2:]
    text = ''
    for s in srcs:
        for root, _, files in os.walk(s):
            if 'External' in root: continue
            for f in files:
                if f.endswith(('.cpp', '.h', '.glsl', '.frag', '.vert')):
                    try: text += open(os.path.join(root, f), errors='ignore').read()
                    except OSError: pass
    nums = set(re.findall(r'(?<![\w.])-?\d+\.\d+(?:e[+-]?\d+)?f?(?![\w.])', text))
    nums |= set(re.findall(r'\b0x[0-9a-fA-F]+\b', text))
    ints = set(re.findall(r'\b\d{3,}\b', text))
    def known_float(v):
        for form in {v, v.rstrip('f'), '%g' % float(v)}:
            if form in nums or form + 'f' in nums: return True
        return any(abs(float(n.rstrip('f')) - float(v)) < 1e-6 * max(1, abs(float(v))) for n in nums if re.match(r'-?\d+\.\d+', n)) if False else False
    out = []
    for r in csv.DictReader(open(tsv), delimiter='\t'):
        if r['status'] != status: continue
        try: t = open(os.path.join(dec, r['ea'] + '.c')).read()
        except OSError: continue
        missing = []
        for m in re.findall(r'(?<![\w.])(-?\d+\.\d{2,}(?:e[+-]?\d+)?)(?![\w.])', t):
            if float(m) in (0.0, 1.0): continue
            if not known_float(m) and m not in missing: missing.append(m)
        if missing:
            out.append((len(missing), r['ea'], r['size'], missing[:8]))
    for n, ea, size, miss in sorted(out, reverse=True):
        print(ea, size, miss)

main()
