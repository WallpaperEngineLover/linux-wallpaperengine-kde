#!/bin/bash
# readband.sh <ida db dir> <min> <max> <skip> <count> [width] - skeletons (skeleton.py) of the next functions of a size band
# that are still shape-read / editor:strings / app:strings, each followed by its line of the strings catalogue
# (editor/unread_by_strings_*.md in the db dir) when it has one.
DB=$1; LO=$2; HI=$3; SKIP=$4; N=$5; W=${6:-900}
HERE=$(cd "$(dirname "$0")" && pwd)
EAS=$(python3 -I - "$DB" "$LO" "$HI" "$SKIP" "$N" <<'PY'
import csv, re, sys
db, lo, hi, skip, n = sys.argv[1], *map(int, sys.argv[2:])
rows = [r for r in csv.DictReader(open(db + '/classify/functions.tsv'), delimiter='\t')
        if re.fullmatch('shape-read|editor:strings|app:strings', r['status']) and lo <= int(r['size']) < hi]
rows.sort(key=lambda r: int(r['ea'], 16))
print(' '.join(r['ea'] for r in rows[skip:skip + n]))
PY
)
for ea in $EAS; do
    python3 -I "$HERE/skeleton.py" "$DB" "$ea" -w "$W"
    grep -A2 "^## $ea " "$DB/editor/unread_by_strings_2026_11_16.md" 2>/dev/null | grep 'strings:\|imports:' | cut -c1-400
done
