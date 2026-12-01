#!/usr/bin/env python3
"""Sets status and notes of many functions in a functions.tsv from a mapping file.

    functions_apply.py <functions.tsv> <mapping>

The mapping has one function per line: `<ea> TAB <status> TAB <notes>` (blank lines and lines starting with # are
skipped). The other columns stay as they are. Prints how many were marked and which eas were not found.
"""
import csv
import sys


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    path, mapping = sys.argv[1:3]
    wanted = {}
    with open(mapping) as f:
        for line in f:
            line = line.rstrip('\n')
            if line and not line.startswith('#'):
                ea, status, note = line.split('\t')
                wanted[ea.lower()] = (status, note)
    with open(path) as f:
        rows = list(csv.DictReader(f, delimiter='\t'))
    fields = list(rows[0].keys())
    hit = 0
    for r in rows:
        if r['ea'] in wanted:
            r['status'], r['notes'] = wanted[r['ea']]
            hit += 1
    with open(path, 'w', newline='') as f:
        w = csv.DictWriter(f, fieldnames=fields, delimiter='\t', lineterminator='\n')
        w.writeheader()
        w.writerows(rows)
    print('marked', hit, 'of', len(wanted), 'not found', sorted(set(wanted) - {r['ea'] for r in rows}))


if __name__ == '__main__':
    main()
