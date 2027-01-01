#!/usr/bin/env python3
"""WE 2.9 animation state machines, blend parameters and blend animations through the real resourcecompiler64.exe and
through lwe-editor-tool skelmdl (Editor/AnimationGraphWriter), compared byte for byte on sm_compile.py's three bone
strip with clips 'a' (id 1) and 'b' (id 2).

    graph_compile.py [work dir] [case ...]      named cases, plus `random<N>` for a random 2D blend of seed N

Needs the WineHQ 11.0 rig (we_compile.sh) and a built lwe-editor-tool.
"""
import json
import os
import random
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import compile_skel as cs  # noqa: E402


def state(sid, name, source, flags=0, rate=1, reps=(0, 0), entry=(), exits=()):
    return {"id": str(sid), "name": name, "source": str(source), "playbackrate": rate,
            "minimumadditionalrepetitions": reps[0], "maximumadditionalrepetitions": reps[1], "flags": flags,
            "entryevents": [{"name": n} for n in entry], "exitevents": [{"name": n} for n in exits]}


def transition(tid, sources, destination, target=None, blend=0.3, weight=1, flags=0, exitoffset=0, marker="", offset=0):
    return {"id": str(tid), "sources": [str(s) for s in sources], "target": None if target is None else str(target),
            "destination": str(destination), "blendduration": blend, "weight": weight, "flags": flags,
            "exitoffset": exitoffset, "exitmarker": marker, "destinationoffset": offset}


def machine(states, transitions, targets, default="300", mid="100", name="main"):
    return {"id": mid, "name": name, "defaulttarget": default, "states": states, "transitions": transitions,
            "targets": [{"id": str(t), "name": n, "entrystate": str(e)} for t, n, e in targets]}


def parameter(pid, name, default, low, high):
    return {"id": str(pid), "name": name, "default": default, "minimum": low, "maximum": high}


def blend1d(bid, name, param, samples):
    return {"id": str(bid), "name": name, "type": 0, "parameters": [str(param)],
            "samples": [{"animation": str(a), "threshold": t} for a, t in samples]}


def blend2d(bid, name, px, py, samples):
    return {"id": str(bid), "name": name, "type": 1, "parameters": [str(px), str(py)],
            "samples": [{"animation": str(a), "x": x, "y": y} for a, x, y in samples]}


def own_transitions(key, value):
    second = state(111, "X", 2)
    second[key] = value
    return {"animationstatemachines": [
        machine([state(101, "A", 1)], [], [(300, "t", 101)]),
        machine([second, state(112, "Y", 1)], [transition(211, [111], 112)], [(310, "u", 112)], default="310", mid="110",
                name="second")]}


CASES = {
    # a state with an .osmodel's keys: the second machine is dropped, the first stays
    'state_transitions': own_transitions("transitions", []),
    'state_successor': own_transitions("automaticsuccessor", "112"),
    'state_autoblend': own_transitions("automaticblendduration", 0.2),
    'two_states': {"animationstatemachines": [machine(
        [state(101, "A", 1), state(102, "B", 2)], [transition(201, [101], 102, target=301)],
        [(300, "idle", 101), (301, "go", 102)])]},
    # refused: two exit timing bits
    'fields': {"animationstatemachines": [machine(
        [state(101, "A", 1, rate=2.5, reps=(3, 7)), state(102, "B", 2, rate=1.25, flags=1)],
        [transition(201, [101], 102, target=301, blend=0.75, weight=0.5, flags=0x112, exitoffset=0.4, offset=0.6, marker="m")],
        [(300, "idle", 101), (301, "go", 102)], default="301")]},
    'settings': {"animationstatemachines": [machine(
        [state(101, "A", 1, rate=2.5, reps=(3, 7)), state(102, "B", 2, rate=1.25, flags=1)],
        [transition(201, [101], 102, target=301, blend=0.75, weight=0.5, flags=0x110, exitoffset=0.4, offset=0.6),
         transition(202, [102], 101, target=300, flags=0x1220, marker="m", offset=0.25),
         transition(203, [102], 101, flags=0x440, weight=2)],
        [(300, "idle", 101), (301, "go", 102)], default="301")]},
    'many_sources': {"animationstatemachines": [machine(
        [state(101, "A", 1, entry=("hi",), exits=("bye", "b2")), state(102, "B", 2), state(103, "C", 1, exits=("c",))],
        [transition(201, [101, 103], 102, target=300), transition(202, [102], 103), transition(203, [103, 101], 101, target=300)],
        [(300, "only", 101)])]},
    'two_machines': {"animationstatemachines": [
        machine([state(101, "A", 1)], [], [(300, "t", 101)]),
        machine([state(111, "X", 2), state(112, "Y", 1)], [transition(211, [111], 112)], [(310, "u", 112)],
                default="310", mid="110", name="second")]},
    'blend_1d': {"blendanimationparameters": [parameter(500, "speed", 0.25, -2, 3)],
                 "blendanimations": [blend1d(600, "walk", 500, [(2, 2.5), (1, -1)])],
                 "animationstatemachines": []},
    'blend_2d': {"blendanimationparameters": [parameter(500, "x", 0.5, 0, 1), parameter(501, "y", 0.5, 0, 1)],
                 "blendanimations": [blend2d(601, "plane", 500, 501, [(2, 0.1, 0.2), (1, 0.7, 0.3), (2, 0.4, 0.9)])],
                 "animationstatemachines": []},
    'blend_grid': {"blendanimationparameters": [parameter(500, "x", 0.3, 0, 2), parameter(501, "y", 0.6, -1, 1)],
                   "blendanimations": [blend2d(601, "grid", 500, 501,
                                               [(1 + (i + j) % 2, i * 0.5, j * 0.5 - 1) for i in range(5) for j in range(5)])],
                   "animationstatemachines": []},
    'blend_state': {"blendanimationparameters": [parameter(500, "speed", 0.5, 0, 1)],
                    "blendanimations": [blend1d(600, "walk", 500, [(1, 0), (2, 1)])],
                    "animationstatemachines": [machine([state(101, "A", 600, flags=2), state(102, "B", 2)],
                                                       [transition(201, [101], 102, target=301)],
                                                       [(300, "idle", 101), (301, "go", 102)])]},
    # refused by the compiler: two exit timing bits / an automatic transition with two sources, next to a good blend
    'bad_timing': {"blendanimationparameters": [parameter(500, "speed", 0.5, 0, 1)],
                   "blendanimations": [blend1d(600, "walk", 500, [(1, 0), (2, 1)])],
                   "animationstatemachines": [machine([state(101, "A", 1), state(102, "B", 2)],
                                                      [transition(201, [101], 102, target=300, flags=0x12)],
                                                      [(300, "t", 101)])]},
    'bad_automatic': {"animationstatemachines": [machine(
        [state(101, "A", 1), state(102, "B", 2)], [transition(201, [101, 102], 101)], [(300, "t", 101)])]},
    'bad_second_machine': {"animationstatemachines": [
        machine([state(101, "A", 1)], [], [(300, "t", 101)]),
        machine([state(111, "X", 2)], [transition(211, [111], 111, target=310, flags=0x3)], [(310, "u", 111)],
                default="310", mid="110", name="second")]},
    'bad_blend': {"blendanimationparameters": [parameter(500, "speed", 0.5, 0, 1)],
                  "blendanimations": [blend1d(600, "walk", 500, [(1, 0), (2, 0)]), blend1d(601, "run", 500, [(1, 0), (2, 1)])],
                  "animationstatemachines": [machine([state(101, "A", 1)], [], [(300, "t", 101)])]},
    'sorted': {"animationstatemachines": [machine(
        [state(101, "A", 1), state(102, "B", 2), state(103, "C", 1)],
        [transition(205, [101], 102), transition(204, [101], 103, target=301), transition(203, [101], 102, target=300),
         transition(202, [101, 102], 103, target=300)],
        [(300, "t", 101), (301, "u", 102)])]},
}


def random_case(seed):
    rnd = random.Random(seed)
    count = rnd.randint(3, 14)
    grid = rnd.random() < 0.3
    points = set()
    while len(points) < count:
        if grid:
            points.add((rnd.randint(0, 4) / 4, rnd.randint(0, 4) / 4))
        else:
            points.add((round(rnd.random(), 3), round(rnd.random(), 3)))
    samples = [(rnd.randint(1, 2), x, y) for x, y in points]
    rnd.shuffle(samples)
    return {"blendanimationparameters": [parameter(500, "x", round(rnd.random(), 2), 0, 1),
                                         parameter(501, "y", round(rnd.random(), 2), 0, 1)],
            "blendanimations": [blend2d(601, "random", 500, 501, samples)], "animationstatemachines": []}


def scene(block):
    rig = cs.strip_scene(cs.chain(3), {'a': {'b1': {'R': cs.spin(2, 40)}}, 'b': {'b2': {'R': cs.spin(0, -60, 4, 2.0)}}})
    rig['json'] = ', "editor": ' + json.dumps(block)
    return rig


def main():
    work = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else '/tmp/we_graph')
    wanted = sys.argv[2:]
    os.makedirs(work, exist_ok=True)
    ok = total = 0
    for name, block in CASES.items():
        if wanted and name not in wanted:
            continue
        total += 1
        ok += cs.run(work, name, scene(block))
    for seed in [int(w[6:]) for w in wanted if w.startswith('random')]:
        total += 1
        ok += cs.run(work, 'random%d' % seed, scene(random_case(seed)))
    print('%d of %d identical' % (ok, total))


if __name__ == '__main__':
    main()
