#!/usr/bin/env python3
"""Set status, our_code and notes of functions in functions.tsv.

    functions_mark.py <functions.tsv> <status> <our_code> <notes> <ea>...

`-` leaves a field as it is. Eas are the hex addresses of the first column, with or without `sub_`.
"""
import csv
import sys


def main():
    if len(sys.argv) < 6:
        sys.exit(__doc__)
    path, status, our_code, notes = sys.argv[1:5]
    eas = {a.lower().replace('sub_', '') for a in sys.argv[5:]}
    with open(path) as f:
        reader = csv.DictReader(f, delimiter='\t')
        fields = reader.fieldnames
        rows = list(reader)
    hit = set()
    for r in rows:
        if r['ea'] in eas:
            hit.add(r['ea'])
            if status != '-':
                r['status'] = status
            if our_code != '-':
                r['our_code'] = our_code
            if notes != '-':
                r['notes'] = notes
    with open(path, 'w', newline='') as f:
        w = csv.DictWriter(f, fieldnames=fields, delimiter='\t', lineterminator='\n')
        w.writeheader()
        w.writerows(rows)
    missing = eas - hit
    print('marked %d, not found: %s' % (len(hit), ' '.join(sorted(missing)) or 'none'))


if __name__ == '__main__':
    main()
