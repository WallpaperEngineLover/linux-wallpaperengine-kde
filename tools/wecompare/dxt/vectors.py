#!/usr/bin/env python3
"""vectors.py <resourcecompiler64.exe> <kind> <count> <out>: test vectors of the original's block functions, run on the x86 code in emu.py.

kind alpha: alpha blocks (16 bytes) through sub_140134360 as the DXT5 alpha search runs them, for both 8 level and 6 level (with the
extra 0 and 255) searches. A line is `levels extra <16 alpha bytes> -> <2 endpoint bytes> <16 indices>` in hex.
"""
import random
import sys

sys.path.insert(0, __file__.rsplit('/', 1)[0])
from emu import Image  # noqa: E402

ALPHA = 0x140134360


def alpha_block(rng):
    kind = rng.randrange(8)
    if kind == 0:
        return [rng.randrange(256) for _ in range(16)]
    if kind == 1:
        values = [rng.randrange(256) for _ in range(rng.randrange(1, 4))]
        return [rng.choice(values) for _ in range(16)]
    if kind == 2:
        low = rng.randrange(256)
        return [min(255, max(0, low + rng.randrange(-4, 5))) for _ in range(16)]
    if kind == 3:
        return [rng.choice((0, 255, rng.randrange(256))) for _ in range(16)]
    if kind == 4:
        step = rng.randrange(1, 20)
        start = rng.randrange(256)
        return [min(255, max(0, start + step * i)) for i in range(16)]
    if kind == 5:
        return [rng.choice((0, 255)) for _ in range(16)]
    if kind == 6:
        return [255] * 15 + [rng.randrange(256)]
    return [rng.randrange(0, 256, 17) for _ in range(16)]


def main():
    image = Image(sys.argv[1])
    kind, count, out = sys.argv[2], int(sys.argv[3]), sys.argv[4]
    rng = random.Random(11)
    lines = []
    block = image.put(bytes(16))
    result = image.put(bytes(2))
    indices = image.put(bytes(16))

    for n in range(count):
        data = alpha_block(rng)
        for levels, extra in ((8, 0), (6, 1)):
            image.uc.mem_write(block, bytes(data))
            image.uc.mem_write(result, bytes(2))
            image.uc.mem_write(indices, bytes(16))
            image.call(ALPHA, block, 16, result, indices, stack_args=(levels, extra, 0, 8, 0, 1))
            lines.append('%d %d %s -> %s %s' % (levels, extra, bytes(data).hex(), bytes(image.uc.mem_read(result, 2)).hex(),
                                               bytes(image.uc.mem_read(indices, 16)).hex()))
    open(out, 'w').write('\n'.join(lines) + '\n')
    print(len(lines), 'vectors')


if __name__ == '__main__':
    main()
