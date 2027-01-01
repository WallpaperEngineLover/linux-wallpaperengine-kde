#!/usr/bin/env python3
"""Runs WE 2.9.72's size aware particle collisions (collision flag 4) in an x86 emulator on random particles.

    collision_kernels.py [--rounds 40] [--seed 1] [--shape all|plane|sphere|quad|bounds|capsules|triangle] > cases.txt
    LWE_COLLISION_CASES=cases.txt build/output/tests "[.collisionkernels]"

One line per particle:
    shape behaviour bounce | shape values | position velocity previous size | position velocity killed spinstopped
Needs unicorn, numpy and wallpaper64.exe 2.9.72 (`--exe`); the addresses below belong to that build.
"""
import argparse
import os
import struct
from pathlib import Path

import numpy as np
from unicorn import UC_ARCH_X86, UC_MODE_64, Uc
from unicorn.x86_const import (
    UC_X86_REG_MXCSR,
    UC_X86_REG_R8,
    UC_X86_REG_R9,
    UC_X86_REG_RCX,
    UC_X86_REG_RDX,
    UC_X86_REG_RIP,
    UC_X86_REG_RSP,
    UC_X86_REG_XMM0,
    UC_X86_REG_XMM1,
    UC_X86_REG_XMM2,
    UC_X86_REG_XMM3,
)

EXE = Path(os.environ.get("LWE_IDA_DIR", Path.home() / "ida")) / "v2972/wallpaper64/wallpaper64.exe"
SHAPES = ["plane", "sphere", "quad", "bounds", "capsules", "triangle"]
# [behaviour][only against the front]
PLANE = [[0x140239920, 0x140239C10], [0x140239F70, 0x14023A250], [0x14023A5A0, 0x14023A830], [0x14023AB20, 0x14023AE10]]
SPHERE = [[0x14023C290, 0x14023C5D0], [0x14023C960, 0x14023CCA0], [0x14023D030, 0x14023D340], [0x14023D6A0, 0x14023D9D0]]
QUAD = 0x1402044D0
BOUNDS = [0x14022D410, 0x14022DA00, 0x14022DFE0, 0x14022E540]
CAPSULES = [0x140236920, 0x140237070, 0x1402377A0, 0x140237E40]
TRIANGLE = 0x1402B2360
HEAP, STACK, RETURN = 0x10000000, 0x20000000, 0x7F000000
COUNT = 8


class Emulator:
    def __init__(self, path):
        data = Path(path).read_bytes()
        pe = struct.unpack_from("<I", data, 0x3C)[0]
        sections, optional = struct.unpack_from("<H", data, pe + 6)[0], struct.unpack_from("<H", data, pe + 20)[0]
        base, size = struct.unpack_from("<Q", data, pe + 48)[0], struct.unpack_from("<I", data, pe + 80)[0]
        self.mu = Uc(UC_ARCH_X86, UC_MODE_64)
        self.mu.mem_map(base, (size + 0xFFFF) & ~0xFFFF)

        for i in range(sections):
            virtual, address, raw, offset = struct.unpack_from("<IIII", data, pe + 24 + optional + 40 * i + 8)
            self.mu.mem_write(base + address, data[offset : offset + (min(raw, virtual) if virtual else raw)])

        self.mu.mem_map(HEAP, 0x4000000)
        self.mu.mem_map(STACK, 0x400000)
        self.mu.mem_map(RETURN, 0x1000)
        self.mu.reg_write(UC_X86_REG_MXCSR, 0x1F80)
        self.heap = HEAP

    def put(self, data):
        data = bytes(data)
        at = (self.heap + 63) & ~63
        self.mu.mem_write(at, data)
        self.heap = at + len(data) + 64
        return at

    def floats(self, at, count):
        return np.frombuffer(self.mu.mem_read(at, 4 * count), "<f4").copy()

    def call(self, address, args):
        integer = [UC_X86_REG_RCX, UC_X86_REG_RDX, UC_X86_REG_R8, UC_X86_REG_R9]
        vector = [UC_X86_REG_XMM0, UC_X86_REG_XMM1, UC_X86_REG_XMM2, UC_X86_REG_XMM3]
        stack = STACK + 0x300000 - 8
        self.mu.mem_write(stack, struct.pack("<Q", RETURN))

        for i, value in enumerate(args):
            real = isinstance(value, float)
            raw = struct.unpack("<I", struct.pack("<f", value))[0] if real else value

            if i >= 4:
                self.mu.mem_write(stack + 8 + 8 * i, struct.pack("<Q", raw))
            else:
                self.mu.reg_write(vector[i] if real else integer[i], raw)

        self.mu.reg_write(UC_X86_REG_RSP, stack)
        self.mu.emu_start(address, RETURN, count=20000000)
        assert self.mu.reg_read(UC_X86_REG_RIP) == RETURN


def f32(values):
    return np.asarray(values, "<f4")


class Particles:
    """WE's particle arrays, as far as the collisions read them"""

    def __init__(self, emulator, position, velocity, previous, size):
        self.emulator = emulator
        self.start = position, velocity, previous, size
        block = bytearray(1024)

        def column(values, *offsets):
            at = emulator.put(f32(values).tobytes() + bytes(64))
            for offset in offsets:
                struct.pack_into("<Q", block, offset, at)
            return at

        self.age = column(np.zeros(COUNT), 0)
        column(np.ones(COUNT), 8)
        column(size, 24)
        self.spin = column(np.ones(COUNT), 64, 72, 80)
        self.position = [column(position[:, i], 88 + 8 * i) for i in range(3)]
        self.velocity = [column(velocity[:, i], 112 + 8 * i) for i in range(3)]
        for i in range(3):
            column(previous[:, i], 136 + 8 * i)
        struct.pack_into("<I", block, 256, COUNT)
        self.at = emulator.put(block)

    def lines(self, shape, behaviour, bounce, values):
        read = self.emulator.floats
        position = np.stack([read(at, COUNT) for at in self.position], 1)
        velocity = np.stack([read(at, COUNT) for at in self.velocity], 1)
        age, spin = read(self.age, COUNT), read(self.spin, COUNT)

        for i in range(COUNT):
            yield line(shape, behaviour, bounce, values, [column[i] for column in self.start], position[i],
                       velocity[i], age[i] >= 1, spin[i] == 0)


def text(values):
    return " ".join(f"{value:.9g}" for value in np.atleast_1d(values))


def line(shape, behaviour, bounce, values, start, position, velocity, killed, stopped):
    return (f"{shape} {behaviour} {bounce:.9g} | {text(values)} | {' '.join(text(part) for part in start)} | "
            f"{text(position)} {text(velocity)} {int(killed)} {int(stopped)}")


def splat(block, offset, value):
    struct.pack_into("<4f", block, offset, *[value] * 4)


def shape_case(emulator, rng, shape, behaviour, turn):
    def unit():
        v = rng.normal(size=3)
        return v / np.linalg.norm(v)

    emulator.heap = HEAP
    bounce, front = float(f32(rng.uniform(0, 1.2))), int(rng.integers(2))
    position = f32(rng.uniform(-60, 60, (COUNT, 3)))
    velocity = f32(rng.uniform(-90, 90, (COUNT, 3)))
    previous = f32(position - rng.uniform(-40, 40, (COUNT, 3)))
    size = f32(rng.uniform(-10, 60, COUNT))
    record = bytearray(512)
    splat(record, 0, -1 - bounce)
    struct.pack_into("<II", record, 16, 4 + behaviour, 4 | 2 * front)

    def run(address, *extra, before=()):
        particles = Particles(emulator, position, velocity, previous, size)
        emulator.call(address, [*before, emulator.put(record), particles.at, *extra])
        return particles

    if shape in ("plane", "sphere"):
        head = f32(unit() * rng.uniform(0.3, 3)) if shape == "plane" else f32(rng.uniform(-30, 30, 3))
        reach = float(f32(rng.uniform(-40, 40)))
        if shape == "sphere":
            position[0] = position[1] = head
            velocity[1] = 0
        for i in range(3):
            splat(record, 32 + 16 * i, head[i])
        splat(record, 80, reach)
        values = [*head, reach]
        particles = run((PLANE if shape == "plane" else SPHERE)[behaviour][front])
    elif shape == "quad":
        normal = unit()
        right = np.cross(normal, unit())
        right /= np.linalg.norm(right)
        axes = [f32(normal), f32(right), f32(np.cross(right, normal))]
        origin, half = f32(rng.uniform(-30, 30, 3)), f32(rng.uniform(5, 60, 2))
        for base, vector in zip((32, 80, 128, 192), (origin, *axes)):
            for i in range(3):
                splat(record, base + 16 * i, vector[i])
        splat(record, 176, half[0])
        splat(record, 240, half[1])
        position[0] = previous[0] = origin + axes[0] * 3
        position[1] = previous[1] = origin + axes[1] * half[0] + axes[0] * 2
        values = [*origin, *axes[0], *axes[1], *axes[2], *half]
        particles = run(QUAD)
    elif shape == "bounds":
        width, height = (int(v) for v in rng.integers(20, 200, 2))
        linear, offset = np.eye(3), np.zeros(3)
        if turn % 3:
            linear = np.stack([unit() * rng.uniform(0.5, 2) for _ in range(3)], 1)
            offset = rng.uniform(-30, 30, 3)
        matrix = np.eye(4)
        matrix[:3, :3], matrix[:3, 3] = linear, offset
        matrix = f32(matrix)
        position = f32((np.linalg.inv(linear) @ (rng.uniform(-60, 220, (COUNT, 3)) - offset).T).T)
        values = [width, height, *matrix[:3].ravel()]
        particles = run(BOUNDS[behaviour], emulator.put(matrix.T.tobytes()),
                        emulator.put(struct.pack("<4i", width, height, width, height)))
    else:
        start, along = f32(rng.uniform(-30, 30, (2, 3))), f32([unit(), unit()])
        length, radius = f32(rng.uniform(0, 60, 2)), f32(rng.uniform(1, 30, 2))
        if turn % 4 == 0:
            length[1] = 0
        position[0] = start[0]
        values = [v for j in range(2) for v in (*start[j], *along[j], length[j], radius[j])]
        block = bytearray(8 * 24)
        for i, column in enumerate([*start.T, *along.T, length, radius]):
            at = emulator.put(np.repeat(f32(column), 4).tobytes())
            struct.pack_into("<QQQ", block, 24 * i, at, at + 32, at + 32)
        particles = run(CAPSULES[behaviour], emulator.put(block), before=[emulator.put(bytes(512))])

    yield from particles.lines(SHAPES.index(shape), behaviour, bounce, values)


def triangle_case(emulator, rng):
    """one triangle of a static model, always with the stopping behaviour; callers skip particles that stand still"""
    emulator.heap = HEAP
    corners = f32(rng.uniform(-60, 60, (3, 3)))
    normal = f32(np.cross(corners[1] - corners[0], corners[2] - corners[0]))
    inverse = float(f32(1 / np.linalg.norm(normal)))
    middle, up = corners.mean(0), normal * inverse
    outward = corners[0] - middle
    position = f32(rng.uniform(-70, 70, (4, 3)))
    previous = f32(position - rng.uniform(-50, 50, (4, 3)))
    velocity, size = f32(rng.uniform(-90, 90, (4, 3))), f32(rng.uniform(2, 60, 4))
    previous[0] = middle + up * 2
    previous[2], position[2] = corners[0] + outward * 0.4 + up * 20, corners[0] + outward * 0.1 - up * 10
    step = f32(position - previous)

    def columns(values):
        return emulator.put(f32(values).T.tobytes())

    best = emulator.put(f32([1] * 4 + [0] * 16).tobytes())
    mask, out = emulator.put(b"\xff" * 16), emulator.put(bytes(16))
    emulator.call(TRIANGLE, [
        out, columns(previous), columns(step), emulator.put(f32(size / 2).tobytes()), emulator.put(corners.tobytes()),
        best, mask, 0, columns(step), columns((np.abs(previous) + np.abs(corners[0])) * 1.1920929e-7),
        emulator.put(normal.tobytes()), emulator.put(f32(corners - corners[0]).tobytes()), inverse,
    ])
    hits = emulator.floats(out, 4).view("<u4") != 0
    t, depth, *away = emulator.floats(best, 20).reshape(5, 4).astype(float)
    away = np.stack(away, 1)

    for i in range(4):
        start = position[i], velocity[i], previous[i], size[i]
        end = previous[i] + t[i] * step[i].astype(float) + depth[i] * away[i] if hits[i] else position[i]
        yield line(SHAPES.index("triangle"), 2, 0, corners.ravel(), start, end, velocity[i] * (not hits[i]), 0, 0)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--rounds", type=int, default=40)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--shape", choices=["all", *SHAPES], default="all")
    parser.add_argument("--exe", default=EXE)
    args = parser.parse_args()
    emulator, rng = Emulator(args.exe), np.random.default_rng(args.seed)

    for turn in range(args.rounds):
        for shape in SHAPES if args.shape == "all" else [args.shape]:
            for behaviour in range(4):
                case = (triangle_case(emulator, rng) if shape == "triangle"
                        else shape_case(emulator, rng, shape, behaviour, turn))
                print("\n".join(case))


if __name__ == "__main__":
    main()
