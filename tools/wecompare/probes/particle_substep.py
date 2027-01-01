#!/usr/bin/env python3
"""WE 2.9 runs the particle operators twice at half the step when the fps setting is 1..20 (`sub_140210DA0` in 2.9.50:
scene +0x178 is the fps setting, +0x17C the frame time; read out of the live process at 15, 30 and 60 fps). The drag
streams can not show it: position moves before drag, so the way to standstill is the same. Slow sideways streams under
gravity do: after t seconds they are g * t * dt / 4 higher with half steps. The throw cells turn around at their top, where
the same difference is a shift of the whole arc.

    particle_substep.py make <outdir>
    particle_substep.py read <we frame> <ours png>

Render WE with `WE_INSTALL=we29 render_we.py` (config fps 15) and ours with `FPS=15 render_ours.sh`.
"""
import sys

import particle_29 as base

base.CELLS = [
    ("drag 5", (200, 900), "1 0.2 0.2", "600 0 0", [{"name": "movement", "gravity": "0 0 0", "drag": 5}]),
    ("drag 3 + gravity", (1000, 900), "1 1 0.2", "500 0 0", [{"name": "movement", "gravity": "0 -900 0", "drag": 3}]),
    ("throw 700", (100, 100), "0.2 1 0.2", "150 700 0", [{"name": "movement", "gravity": "0 -500 0"}]),
    ("throw 400", (800, 100), "0.3 0.5 1", "150 400 0", [{"name": "movement", "gravity": "0 -200 0"}]),
    ("throw 500", (1300, 100), "1 0.2 1", "150 500 0", [{"name": "movement", "gravity": "0 -300 0"}]),
]

if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'make':
        base.make(sys.argv[2])
    elif len(sys.argv) >= 4 and sys.argv[1] == 'read':
        base.read(sys.argv[2], sys.argv[3])
    else:
        print(__doc__)
