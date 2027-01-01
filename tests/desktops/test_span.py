"""--screen-span on two outputs: WE makes a stretch group one monitor with the bounding box of its monitors
(wallpaper64.exe 2.8.42), so the cursor is in that box's pixels wherever it is."""
import json
import os
import shutil
import signal
import subprocess
import time

import pytest

from test_fractional_scale import POSITION_PROBE
from test_split import BLUE, RED, _pixel, _probe, _wait_for_pixel

LAYOUTS = {
    # name: (outputs as (x, y, scale), pointer positions in the layout)
    "side": (((0, 0, 1), (1280, 0, 1)), ((100, 100), (1290, 100), (2550, 710))),
    "gap": (((0, 0, 1), (1480, 200, 1)), ((100, 100), (1490, 300), (2750, 910))),
    "mixed": (((0, 0, 1), (1280, 0, 2)), ((100, 100), (1290, 100), (1910, 350))),
}


@pytest.fixture
def sway(desktop_factory):
    return desktop_factory("sway-dual")


def _swaymsg(sway, *command):
    result = sway.run(["swaymsg", *command], sway.extra)
    assert result.returncode == 0, result.stderr or result.stdout
    return result.stdout


def _output_names(sway):
    return {output["name"] for output in json.loads(_swaymsg(sway, "-t", "get_outputs", "-r"))}


def _layout(sway, outputs):
    for index, (x, y, scale) in enumerate(outputs, 1):
        _swaymsg(sway, f"output HEADLESS-{index} enable mode 1280x720 pos {x} {y} scale {scale}")


def _engine(sway, engine, log, wallpaper, *extra):
    return sway.client([engine["binary"], "--assets-dir", engine["assets"], "--silent", "--fps", "30", *extra,
                        "--screen-span", "HEADLESS-1,HEADLESS-2", "--bg", str(wallpaper)],
                       log=log, env={"LWE_SCRIPT_LOG": "1"})


@pytest.mark.parametrize("layout", LAYOUTS)
def test_cursor_is_in_group_pixels(sway, engine, tmp_path, layout):
    outputs, points = LAYOUTS[layout]
    log = tmp_path / "engine.log"
    pointer = sway.virtual_pointer()
    process = None
    try:
        _layout(sway, outputs)
        rects = [output["rect"] for output in json.loads(_swaymsg(sway, "-t", "get_outputs", "-r"))]
        left, top = min(rect["x"] for rect in rects), min(rect["y"] for rect in rects)
        width = max(rect["x"] + rect["width"] for rect in rects)
        height = max(rect["y"] + rect["height"] for rect in rects)
        scale = max(scale for _, _, scale in outputs)

        process = _engine(sway, engine, log, POSITION_PROBE)
        time.sleep(8)
        for x, y in points:
            expected = f"LWE-POS {(x - left) * scale:.1f} {(y - top) * scale:.1f}"
            seen = None
            for _ in range(10):
                assert process.poll() is None, f"the engine exited with {process.returncode}"
                for dx in (1, 0):
                    pointer.stdin.write(f"abs {x + dx} {y} {width} {height}\n")
                    pointer.stdin.flush()
                    pointer.stdout.readline()
                    time.sleep(0.3)
                lines = [line for line in log.read_text(errors="replace").splitlines() if "LWE-POS" in line]
                seen = lines[-1].strip() if lines else None
                if seen == expected:
                    break
            assert seen == expected, f"pointer at {x},{y} in the {layout} layout"
    finally:
        pointer.stdin.write("quit\n")
        pointer.stdin.flush()
        if process is not None:
            process.terminate()
            process.wait(10)
        _layout(sway, LAYOUTS["side"][0])


def test_group_survives_hotswap_resize_and_unplug(sway, engine, tmp_path):
    _layout(sway, LAYOUTS["side"][0])
    log = tmp_path / "engine.log"
    control = tmp_path / "control"
    process = _engine(sway, engine, log, engine["wallpaper"], "--control-file", str(control))

    def spans():
        return [line for line in log.read_text(errors="replace").splitlines() if line.startswith("Span ")]

    try:
        time.sleep(8)
        steps = [
            ("output HEADLESS-2 mode 1920x1080", "3200x1080 at 0,0, rendered at 1x"),
            ("output HEADLESS-2 mode 1280x720 scale 2", "1920x720 at 0,0, rendered at 2x"),
            ("output HEADLESS-2 scale 1", "2560x720 at 0,0, rendered at 1x"),
            ("output HEADLESS-1 disable", "1280x720 at 1280,0, rendered at 1x"),
            ("output HEADLESS-1 enable", "2560x720 at 0,0, rendered at 1x"),
        ]
        for command, expected in steps:
            _swaymsg(sway, command)
            time.sleep(4)
            assert process.poll() is None, f"the engine exited with {process.returncode} after {command}"
            assert spans() and spans()[-1].endswith(expected), f"after {command}: {spans()[-1:]}"

        # the group's one wallpaper is replaced on both outputs, the old project must not be read afterwards
        control.write_text(f"path={POSITION_PROBE}\n")
        os.kill(process.pid, signal.SIGUSR1)
        time.sleep(6)
        assert process.poll() is None, f"the engine exited with {process.returncode} after the hotswap"
    finally:
        process.terminate()
        process.wait(10)
        _layout(sway, LAYOUTS["side"][0])


def test_a_group_gets_monitors_that_come_after_the_start(sway, engine, tmp_path):
    red, blue = (_probe(tmp_path / tag, tag, (1920, 1080), color) for tag, color in (("red", RED), ("blue", BLUE)))
    log = tmp_path / "engine.log"
    process = None
    # sway counts on with every output it makes
    before = _output_names(sway)
    _swaymsg(sway, "create_output")
    third = (_output_names(sway) - before).pop()
    try:
        _swaymsg(sway, f"output {third} mode 1280x720 pos 2560 0")
        for index in (1, 2):
            _swaymsg(sway, f"output HEADLESS-{index} disable")
        time.sleep(1)

        process = _engine(sway, engine, log, red, "--screen-root", third, "--bg", str(blue))
        time.sleep(6)
        _layout(sway, LAYOUTS["side"][0])

        for x in (100, 1400):
            _wait_for_pixel(sway, tmp_path, process, x, 100, RED, log)
        assert _pixel(sway, tmp_path, 2700, 100) == BLUE
    finally:
        if process is not None:
            process.terminate()
            process.wait(10)
        _layout(sway, LAYOUTS["side"][0])
        _swaymsg(sway, f"output {third} unplug")


def test_a_property_changes_the_group_live(sway, engine, tmp_path):
    _layout(sway, LAYOUTS["side"][0])
    log = tmp_path / "engine.log"
    control = tmp_path / "control"
    process = _engine(sway, engine, log, _probe(tmp_path / "a", "A", (2560, 720), RED), "--control-file", str(control))
    try:
        _wait_for_pixel(sway, tmp_path, process, 100, 100, RED, log)
        control.write_text("property=tint=0 0 1\n")
        os.kill(process.pid, signal.SIGUSR1)
        _wait_for_pixel(sway, tmp_path, process, 100, 100, BLUE, log)
        assert "Hotswapping wallpaper" not in log.read_text(errors="replace")
    finally:
        process.terminate()
        process.wait(10)


@pytest.mark.parametrize("part", ((), ("--video-end", "1")), ids=("whole", "part"))
def test_a_video_playlist_moves_on_at_the_end(sway, engine, tmp_path, part):
    if shutil.which("ffmpeg") is None:
        pytest.skip("no ffmpeg")

    _layout(sway, LAYOUTS["side"][0])
    items = []
    for name, color in (("a", "red"), ("b", "blue")):
        directory = tmp_path / name
        directory.mkdir()
        subprocess.run(["ffmpeg", "-loglevel", "error", "-f", "lavfi", "-i", f"color=c={color}:s=320x180:r=30", "-t",
                        "20" if part else "3", "-pix_fmt", "yuv420p", str(directory / "v.mp4")], check=True)
        (directory / "project.json").write_text(json.dumps({"file": "v.mp4", "type": "video", "title": name}))
        items.append(str(directory / "project.json"))

    steam = tmp_path / "home/.steam/steam/steamapps/common/wallpaper_engine"
    steam.mkdir(parents=True)
    (steam / "assets").symlink_to(engine["assets"])
    playlist = {"name": "seq", "items": items,
                "settings": {"mode": "timer", "delay": 60, "order": "sequential", "videosequence": True}}
    (steam / "config.json").write_text(json.dumps({"steamuser": {"general": {"playlists": [playlist]}}}))

    log = tmp_path / "engine.log"
    process = sway.client([engine["binary"], "--assets-dir", engine["assets"], "--silent", "--fps", "30", *part,
                           "--screen-span", "HEADLESS-1,HEADLESS-2", "--playlist", "seq"],
                          log=log, env={"HOME": str(tmp_path / "home")})
    try:
        time.sleep(14)
        assert process.poll() is None, f"the engine exited with {process.returncode}"
        assert log.read_text(errors="replace").count("VO: [libmpv]") >= 3
    finally:
        process.terminate()
        process.wait(10)
