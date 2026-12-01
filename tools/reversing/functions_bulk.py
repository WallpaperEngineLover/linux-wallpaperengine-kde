#!/usr/bin/env python3
"""Marks the library, STL and Windows plumbing functions of a functions.tsv by their strings and imports.

    functions_bulk.py <classify dir> [--rest <status>:<note>] [--show]

Works on rows that are still `open` or `open?` (see functions_table.py), leaves everything else alone and prints how many
rows each rule took. --rest gives the status and note for what no rule matched (default: unread); --show lists the
rows that are left, biggest first, with their strings and imports, so the next rule or the reading list can be picked.
"""
import argparse
import collections
import csv
import json
import os
import re

RULES = (
    ('irrelevant:library', 'JsonCpp / rapidjson',
     r"wepublic|Json::|json_(reader|writer|value)|allowComments|Missing '|enableYAML|Line %d|Duplicate key|is not a number|"
     r"not convertible|Infinity|childValues|lastValue_|current >= buffer|stackLimit|allowSingleQuotes|rapidjson|kUint64Flag"),
    ('irrelevant:stl', 'STL / CRT helper',
     r"unordered_map|invalid hash bucket|bad array new|bad address cast|unknown exception|Unknown exception|system error|"
     r"bad cast|bad function call|iostream|invalid stoi|invalid stoull|stoi argument|stoull argument|vector too long|"
     r"regex_error|weakly_canonical|current_path|recursive_directory_iterator"),
    ('irrelevant:library', 'CRT locale / time tables',
     r":Sun:Sunday|:Jan:January|:AM:am|%a %b %e|%m / %d|x-sys-default-locale|0123456789abcdef|0123456789ABCDEF"),
)
WINDOWS = re.compile(
    r"WideChar|SRWLock|GetCurrentProcessId|GetCurrentThreadId|GetStartupInfo|GetModuleHandle|LCMap|FindClose|FindFirst|"
    r"CreateFile|GetLastError|CriticalSection|Format(Message)|Exit|SetUnhandled|InitializeSList|Tls|Fls|EncodePointer|"
    r"DecodePointer|GetFinalPath|AreFileApis|GetStringType|LocalFree|LocalAlloc|QueryPerformance"
)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('classify')
    parser.add_argument('--rest', default='unread:not read one by one')
    parser.add_argument('--show', action='store_true')
    parser.add_argument('--small', type=int, default=200, help='size under which a function with only Windows imports is plumbing')
    args = parser.parse_args()

    features = {}
    for line in open(os.path.join(args.classify, 'features.jsonl')):
        row = json.loads(line)
        features[row['ea']] = row

    path = os.path.join(args.classify, 'functions.tsv')
    rows = list(csv.DictReader(open(path), delimiter='\t'))
    fields = list(rows[0].keys())
    counts = collections.Counter()
    rest_status, rest_note = args.rest.split(':', 1)

    for row in rows:
        if row['status'] not in ('open', 'open?'):
            continue
        feature = features[int(row['ea'], 16)]
        strings = ' '.join(feature['strings'])
        imports = ' '.join(feature['imports'])
        for status, note, pattern in RULES:
            if re.search(pattern, strings):
                row['status'], row['notes'] = status, note
                counts[note] += 1
                break
        else:
            if imports and WINDOWS.search(imports) and int(row['size']) < args.small and not feature['strings']:
                row['status'], row['notes'] = 'irrelevant:windows', 'Windows/CRT plumbing by imports'
                counts['windows'] += 1
            elif not args.show:
                row['status'], row['notes'] = rest_status, rest_note
                counts['rest'] += 1

    with open(path, 'w', newline='') as out:
        writer = csv.DictWriter(out, fieldnames=fields, delimiter='\t')
        writer.writeheader()
        writer.writerows(rows)

    print(dict(counts))

    if args.show:
        left = [r for r in rows if r['status'] in ('open', 'open?')]
        left.sort(key=lambda r: -int(r['size']))
        for row in left[:80]:
            feature = features[int(row['ea'], 16)]
            print(row['ea'], row['size'], '|'.join(s[:40].replace('\n', '\\n') for s in feature['strings'][:4]), '|',
                  ','.join(feature['imports'][:3]))


if __name__ == '__main__':
    main()
