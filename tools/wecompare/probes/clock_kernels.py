#!/usr/bin/env python3
"""Runs WE 2.9.72's clip clock (one step of an animation layer, with the events it fires) in an x86 emulator on random
clips, flags, start times and steps, several steps in a row per clip.

    clock_kernels.py [--rounds 4000] [--seed 1] > cases.txt
    LWE_CLOCK_CASES=cases.txt build/output/tests "[.clockkernels]"

One line per step:
    fps frames flags time delta | event times | from to delta wholelaps laps done | time flags | fired event numbers
Needs unicorn, numpy and wallpaper64.exe 2.9.72 (`--exe`); the address belongs to that build.
"""
import argparse
import struct

import numpy as np
from collision_kernels import EXE, HEAP, Emulator

STEP = 0x14029E7F0
FLAGS = [0, 1, 2, 3, 0x80000000, 0x80000001, 0x80000002, 0x20000000, 0x40000001]
CAPACITY = 4096


def step(emulator, clip, flags, time, delta, events):
    fps, frames = clip
    frame_time, duration = np.float32(1 / fps), np.float32(frames / fps)
    emulator.heap = HEAP
    entries = b"".join(struct.pack("<f4x", t) + struct.pack("<16sQQ", b"%d" % i, len(b"%d" % i), 15) for i, t in enumerate(events))
    at = emulator.put(entries + bytes(8))
    fired = emulator.put(bytes(40 * CAPACITY))
    out = emulator.put(struct.pack("<QQQ", fired, fired, fired + 40 * CAPACITY))
    state = emulator.put(struct.pack("<fffIi4xQQQ", frame_time, time, duration, flags, frames, at, at + len(entries), at + len(entries)))
    result = emulator.put(bytes(32))
    emulator.call(STEP, [result, float(delta), state, out])
    read = lambda where, size: bytes(emulator.mu.mem_read(where, size))
    end = struct.unpack("<Q", read(out + 8, 8))[0]
    names = [read(fired + k + 8, 16).split(b"\0")[0].decode() for k in range(0, end - fired, 40)]
    values = struct.unpack("<5fB", read(result, 21))
    after, after_flags = struct.unpack("<f4xI", read(state + 4, 12))
    return values, after, after_flags, names


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--rounds", type=int, default=4000)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--exe", default=EXE)
    args = parser.parse_args()
    emulator, rng = Emulator(args.exe), np.random.default_rng(args.seed)
    number = lambda value: f"{value:.9g}"

    for turn in range(args.rounds):
        fps = float(np.float32(rng.choice([10, 24, 30, 60, 29.97, 7.3])))
        frames = int(rng.integers(1, 90))
        frame_time, duration = np.float32(1 / np.float64(fps)), np.float32(frames / np.float64(fps))
        marks = [np.float32(int(k) * frame_time) for k in rng.integers(0, frames + 1, int(rng.integers(0, 6)))]
        events = sorted(marks) if turn % 5 else marks
        flags = int(rng.choice(FLAGS))
        time = np.float32(rng.choice([0, duration, np.float32(frames) * frame_time, rng.uniform(0, duration), rng.uniform(-3, 3) * duration]))

        for _ in range(int(rng.integers(1, 6))):
            delta = np.float32(rng.choice([frame_time, duration, -duration, 0, rng.uniform(0, 0.1), rng.uniform(-4, 4) * duration, duration - time]))
            values, after, after_flags, names = step(emulator, (fps, frames), flags, time, delta, events)
            print(" | ".join([" ".join([number(fps), str(frames), str(flags), number(time), number(delta)]),
                              " ".join(map(number, events)), " ".join([*map(number, values[:5]), str(values[5])]),
                              f"{number(after)} {after_flags}", " ".join(names)]))
            time, flags = np.float32(after), after_flags


if __name__ == "__main__":
    main()
