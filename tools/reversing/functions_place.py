#!/usr/bin/env python3
"""Put orphan functions into their class: notes and status `placed` in functions.tsv from ida_vtable_owners.py.

    functions_place.py <functions.tsv> <owners.json> <features.jsonl>

A function that sits in a vtable gets "vtable <addr> slot <i>/<n>, built by <ctor> (<label>)" in its notes when
some function that loads that vtable (a constructor) is cited, or is called by a cited function within five
calls; status becomes `placed` (the class is known and cited, the method itself is not compared yet). Functions
of a vtable without such a link only get the vtable address in notes. Rows that already have notes are left alone.
"""
import collections
import csv
import json
import sys


def main():
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    tsv, owners_path, feat = sys.argv[1:]
    rows = list(csv.DictReader(open(tsv), delimiter='\t'))
    by = {r['ea']: r for r in rows}
    owners = json.load(open(owners_path))
    callers = collections.defaultdict(list)
    for line in open(feat):
        d = json.loads(line)
        for c in d['callees']:
            callers['%x' % c].append('%x' % d['ea'])

    def cited_ancestor(ea, depth=5):
        seen = {ea}
        front = [ea]
        for _ in range(depth):
            nxt = []
            for x in front:
                r = by.get(x)
                if r and r['status'] in ('cited', 'ported-partial', 'ported'):
                    return x, (r['our_code'] or r['notes'])
                for c in callers[x]:
                    if c not in seen:
                        seen.add(c)
                        nxt.append(c)
            front = nxt
        return None

    placed = linked = 0
    for ea, items in owners.items():
        r = by.get(ea)
        if not r or r['notes'] or r['status'] not in ('open?', 'open'):
            continue
        tables = [i for i in items if 'table' in i]
        if not tables:
            continue
        t = tables[0]
        text = 'vtable %s slot %d/%d' % (t['table'], t['slot'], t['slots'])
        found = None
        for u in t['users']:
            found = cited_ancestor(u)
            if found:
                break
        if found:
            text += ', built by %s (%s)' % (found[0], found[1].split(';')[0][:60])
            r['status'] = 'placed'
            placed += 1
        else:
            linked += 1
        r['notes'] = text
    with open(tsv, 'w', newline='') as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0].keys()), delimiter='\t', lineterminator='\n')
        w.writeheader()
        w.writerows(rows)
    print('placed', placed, 'vtable only', linked)


main()
