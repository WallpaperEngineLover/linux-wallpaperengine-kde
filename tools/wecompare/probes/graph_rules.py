#!/usr/bin/env python3
"""What resourcecompiler64 2.9 keeps, trims and refuses in a model's animation graph, against lwe-editor-tool: one odd
value per case on graph_compile.py's strip (clips 'a' (id 1) and 'b' (id 2), both with markers).

    graph_rules.py [work dir] [text in the case name ...]      JOBS=4 cases at a time
"""
import copy
import io
import os
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_skel as cs  # noqa: E402
import graph_compile as g  # noqa: E402

GONE = object()


def event(clip, frame, name, kind=1):
    return {"name": name, "frame": frame, "clip": clip, "type": kind}


def base():
    return {
        "events": [event(1, 6, "step"), event(1, 2, "only a"), event(2, 9, "step"), event(2, 4, "note", 0)],
        "blendanimationparameters": [g.parameter(500, "speed", 0.5, 0, 1), g.parameter(501, "lean", 0, -1, 1)],
        "blendanimations": [
            g.blend1d(600, "walk", 500, [(1, 0), (2, 1)]),
            g.blend2d(601, "plane", 500, 501, [(2, 0, 0), (1, 1, 0), (2, 0.5, 1)])],
        "animationstatemachines": [
            g.machine([g.state(101, "A", 1, entry=("hi",), exits=("bye",)), g.state(102, "B", 2),
                       g.state(103, "C", 600, flags=2)],
                      [g.transition(201, [101], 102, target=301), g.transition(202, [102, 103], 101, target=300),
                       g.transition(203, [102], 103)],
                      [(300, "idle", 101), (301, "go", 102)]),
            g.machine([g.state(111, "X", 2)], [], [(310, "u", 111)], default="310", mid="110", name="second")]}


M = "animationstatemachines/0/"
P = "blendanimationparameters/0/"
B = "blendanimations/0/"
B2 = "blendanimations/1/"
ODD_NAME = [("empty", ""), ("spaces", "  "), ("padded", " \tpad "), ("number", 5), ("null", None), ("gone", GONE)]
ODD_ID = [("number", 77), ("zero", 0), ("zerotext", "0"), ("leading", "077"), ("text", "x"), ("negative", -5),
          ("float", 77.0), ("null", None), ("gone", GONE)]
ODD_VALUE = [("text", "1"), ("null", None), ("gone", GONE), ("bool", True)]


def changes():
    for path in (M + "name", M + "states/0/name", M + "targets/0/name", M + "states/0/entryevents/0/name", P + "name",
                 B + "name"):
        for label, value in ODD_NAME:
            yield path + "=" + label, {path: value}
    for path in (M + "id", M + "states/2/id", M + "targets/1/id", M + "transitions/0/id", P + "id", B + "id"):
        for label, value in ODD_ID:
            yield path + "=" + label, {path: value}
    for path in (M + "transitions/0/blendduration", M + "transitions/0/weight", M + "transitions/0/flags",
                 M + "transitions/0/destinationoffset", M + "transitions/0/exitoffset", M + "transitions/0/exitmarker",
                 M + "states/0/playbackrate", M + "states/0/flags", M + "states/0/minimumadditionalrepetitions",
                 M + "states/0/maximumadditionalrepetitions", P + "default", P + "minimum", P + "maximum",
                 B + "type", B + "samples/0/threshold", B2 + "samples/0/x"):
        for label, value in ODD_VALUE:
            yield path + "=" + label, {path: value}
    for path in (M + "transitions", M + "targets", M + "states", M + "states/0/entryevents", M + "transitions/0/sources",
                 M + "transitions/0/target", M + "transitions/0/destination", M + "defaulttarget", B + "samples",
                 B + "parameters", M + "states/0/source"):
        for label, value in (("gone", GONE), ("null", None), ("empty", []), ("object", {})):
            yield path + "=" + label, {path: value}
    twice = "animationstatemachines/1/"
    yield "machine id twice", {twice + "id": "100"}
    yield "machine name twice", {twice + "name": "main"}
    yield "machine name twice, padded", {twice + "name": " main "}
    yield "machine name twice, refused first", {twice + "name": "main", M + "states": []}
    yield "state id twice", {M + "states/1/id": "101"}
    yield "state name twice", {M + "states/1/name": "A"}
    yield "target id twice", {M + "targets/1/id": "300"}
    yield "target name twice", {M + "targets/1/name": "idle"}
    yield "transition id twice", {M + "transitions/1/id": "201"}
    yield "parameter id twice", {"blendanimationparameters/1/id": "500"}
    yield "parameter name twice", {"blendanimationparameters/1/name": "speed"}
    yield "blend id twice", {B2 + "id": "600"}
    yield "blend name twice", {B2 + "name": "walk"}
    for path, values in ((P + "default", (-1, 0, 1, 2)), (P + "minimum", (0.6, 1, 2)), (M + "states/0/playbackrate", (0, -1, 1e40)),
                         (M + "states/0/maximumadditionalrepetitions", (1, -1, 1.5, 2.0, 4294967296)),
                         (M + "transitions/0/flags", (32.0, 0x2000, 0x60, 0x300, 1.5)),
                         (M + "transitions/0/exitmarker", (5, "", " m ")), (M + "states/0/flags", (1, 3, 4, 1.0))):
        for value in values:
            yield "%s=%s" % (path, value), {path: value}
    for path in ("animationstatemachines", "blendanimations", "blendanimationparameters"):
        for label, value in (("gone", GONE), ("null", None), ("object", {}), ("with a number", [5])):
            yield path + "=" + label, {path: value}
    for path in ("targets", "states", "transitions", "states/0/entryevents", "transitions/0/sources"):
        yield path + " with a number", {M + path + "/0": 5}
    # clip a: frames 0..24 at 24 a second, markers "step" and "only a"; "note" is a script event
    timing, marker = M + "transitions/0/flags", M + "transitions/0/exitmarker"
    offset = M + "transitions/0/exitoffset"
    yield "marker shared", {timing: 4}
    yield "marker shared, only a script event", {timing: 4, "events": [event(1, 6, "x"), event(2, 6, "x", 0)]}
    yield "marker shared, none", {timing: 4, "events": []}
    yield "marker named", {timing: 8, marker: "only a"}
    yield "marker named, padded", {timing: 8, marker: " only a "}
    yield "marker named, in the destination", {timing: 8, marker: "step", "events": [event(2, 6, "step")]}
    yield "marker named, unknown", {timing: 8, marker: "nope"}
    yield "marker named, empty", {timing: 8, marker: ""}
    yield "marker event padded", {timing: 8, marker: "x", "events": [event(1, 6, " x ")]}
    yield "marker past the end", {timing: 8, marker: "x", "events": [event(1, 500, "x")]}
    for value in (0, 0.5, 0.99, 1, 1.01, 2, 2.01, 30, -0.1):
        yield "exit at %s" % value, {timing: 16, offset: value}
    from_blend = M + "transitions/1/"
    for sample, name in ((0, "a"), (1, "b")):
        order = [{"animation": "2", "threshold": 1}, {"animation": "1", "threshold": 0}] if sample else GONE
        extra = {B + "samples": order} if sample else {}
        yield "blend marker, reference " + name, {from_blend + "sources": ["103"], from_blend + "flags": 8,
                                                  from_blend + "exitmarker": "only a", **extra}
        yield "blend shared marker, reference " + name, {from_blend + "sources": ["103"], from_blend + "flags": 4,
                                                         "events": [event(1, 6, "s")], **extra}


def put(block, path, value):
    parts = path.split("/")
    for part in parts[:-1]:
        block = block[int(part) if isinstance(block, list) else part]
    last = int(parts[-1]) if isinstance(block, list) else parts[-1]
    if value is GONE:
        del block[last]
    else:
        block[last] = copy.deepcopy(value)


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_graph_rules')
    wanted = sys.argv[2:]
    os.makedirs(work, exist_ok=True)

    def one(case):
        number, (label, change) = case
        block = base()
        for path, value in change.items():
            put(block, path, value)
        text = io.StringIO()
        same = cs.run(work, 'rule%d' % number, g.scene(block), out=text)
        return label, same, text.getvalue().split('\n')[0]

    cases = [(n, c) for n, c in enumerate([("unchanged", {}), *changes()]) if not wanted or any(w in c[0] for w in wanted)]
    with ThreadPoolExecutor(int(os.environ.get('JOBS', '4'))) as pool:
        results = list(pool.map(one, cases))
    for label, same, text in results:
        if not same:
            print('%-60s %s' % (label, text))
    print('%d of %d identical' % (sum(same for _, same, _ in results), len(results)))


if __name__ == '__main__':
    main()
