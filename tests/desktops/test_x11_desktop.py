"""What an X11 desktop needs from the engine besides the picture: its own desktop menu keeps working on top of the
wallpaper, and a fullscreen window pauses rendering."""
import json
import os
import shutil
import signal
import subprocess
import time
from pathlib import Path

import pytest

from conftest import REPO, KINDS, changed_fraction
from desktops.session import X11

X11_SESSIONS = [name for name, kind in KINDS.items() if issubclass(kind, X11)]
# the desktops that draw a desktop window with a context menu of their own
DESKTOP_MENUS = ["xfce", "mate", "lxqt", "cinnamon", "kde-x11"]


def _engine(desktop, engine, log):
    return desktop.client([engine["binary"], "--assets-dir", engine["assets"], "--screen-root",
                           desktop.output_names()[0], "--silent", "--fps", "30", engine["wallpaper"]],
                          log=log, env={"LWE_FRAME_STATS": "1"})


def _x(desktop, *argv):
    return desktop.run(list(argv), {"DISPLAY": f":{desktop.display}"})


def _frame_lines(log):
    return Path(log).read_text(errors="replace").count("FRAME-STATS")


def _menu_opens(desktop, tmp_path, tag):
    """right click on empty desktop, whether a menu showed up next to the pointer"""
    width, height = desktop.size
    x, y = width * 3 // 4, height * 3 // 4
    _x(desktop, "xdotool", "mousemove", str(x), str(y))
    time.sleep(1)
    desktop.shot(tmp_path / f"{tag}-before.png")
    _x(desktop, "xdotool", "click", "3")
    time.sleep(2)
    desktop.shot(tmp_path / f"{tag}-after.png")
    _x(desktop, "xdotool", "key", "Escape")
    time.sleep(1)
    # the wallpaper itself barely moves in a few seconds, a menu is a few percent of the screen
    return changed_fraction(tmp_path / f"{tag}-before.png", tmp_path / f"{tag}-after.png") > 0.01


@pytest.mark.parametrize("desktop", DESKTOP_MENUS, indirect=True)
def test_desktop_menu_opens_over_the_wallpaper(desktop, engine, tmp_path):
    if not _menu_opens(desktop, tmp_path, "bare"):
        pytest.skip(f"{desktop.name} opens no desktop menu in this session even without the engine")
    process = _engine(desktop, engine, tmp_path / "engine.log")
    try:
        time.sleep(8)
        assert _menu_opens(desktop, tmp_path, "engine"), \
            f"the desktop menu of {desktop.name} no longer opens with the wallpaper running"
    finally:
        process.terminate()
        process.wait(10)


@pytest.mark.parametrize("desktop", X11_SESSIONS, indirect=True)
def test_fullscreen_window_pauses_rendering(desktop, engine, tmp_path):
    log = tmp_path / "engine.log"
    process = _engine(desktop, engine, log)
    probe = None
    try:
        time.sleep(8)
        before = _frame_lines(log)
        time.sleep(5)
        assert _frame_lines(log) > before, f"the engine does not render on {desktop.name}"

        probe = desktop.spawn("fullscreen-probe", ["python3", str(REPO / "tools/desktops/fullscreen_window.py")],
                              {"DISPLAY": f":{desktop.display}"})
        time.sleep(4)
        paused = _frame_lines(log)
        time.sleep(5)
        assert _frame_lines(log) == paused, f"{desktop.name}: still rendering under a fullscreen window"

        os.killpg(probe.pid, 15)
        probe.wait(10)
        probe = None
        time.sleep(4)
        resumed = _frame_lines(log)
        time.sleep(5)
        assert _frame_lines(log) > resumed, f"{desktop.name}: rendering did not resume after the fullscreen window"
    finally:
        if probe is not None:
            os.killpg(probe.pid, 9)
        process.terminate()
        process.wait(10)


@pytest.mark.parametrize("desktop", X11_SESSIONS, indirect=True)
def test_maximized_window_pauses_rendering(desktop, engine, tmp_path):
    if desktop.name == "herbstluftwm":
        pytest.skip("herbstluftwm tiles windows and never sets the maximized state")
    log = tmp_path / "engine.log"
    process = _engine(desktop, engine, log)
    probe = None
    try:
        time.sleep(8)
        before = _frame_lines(log)
        time.sleep(5)
        assert _frame_lines(log) > before, f"the engine does not render on {desktop.name}"

        probe = desktop.spawn("maximized-probe", ["python3", str(REPO / "tools/desktops/fullscreen_window.py"), "maximize"],
                              {"DISPLAY": f":{desktop.display}"})
        time.sleep(4)
        paused = _frame_lines(log)
        time.sleep(5)
        assert _frame_lines(log) == paused, f"{desktop.name}: still rendering under a maximized window"

        os.killpg(probe.pid, 15)
        probe.wait(10)
        probe = None
        time.sleep(4)
        resumed = _frame_lines(log)
        time.sleep(5)
        assert _frame_lines(log) > resumed, f"{desktop.name}: rendering did not resume after the maximized window"
    finally:
        if probe is not None:
            os.killpg(probe.pid, 9)
        process.terminate()
        process.wait(10)


@pytest.mark.parametrize("desktop", ["xfce"], indirect=True)
def test_window_on_another_output_does_not_pause(desktop, engine, tmp_path):
    """the output is made smaller than the screen, a maximized window beside it stands for a window on another monitor"""
    output = desktop.output_names()[0]
    width, height = desktop.size
    _x(desktop, "xrandr", "--fb", f"{width}x{height}", "--output", output, "--mode", "1280x720")
    time.sleep(3)
    log = tmp_path / "engine.log"
    process = _engine(desktop, engine, log)
    probe = None
    try:
        time.sleep(8)
        probe = desktop.spawn("state-probe", ["python3", str(REPO / "tools/desktops/state_window.py"), "1300", "100", "500", "400"],
                              {"DISPLAY": f":{desktop.display}"})
        time.sleep(4)
        before = _frame_lines(log)
        time.sleep(5)
        assert _frame_lines(log) > before, "a window on another output paused the engine"

        os.killpg(probe.pid, 15)
        probe.wait(10)
        probe = desktop.spawn("state-probe", ["python3", str(REPO / "tools/desktops/state_window.py"), "100", "100", "500", "400"],
                              {"DISPLAY": f":{desktop.display}"})
        time.sleep(4)
        paused = _frame_lines(log)
        time.sleep(5)
        assert _frame_lines(log) == paused, "a window on the engine's own output did not pause it"
    finally:
        if probe is not None:
            os.killpg(probe.pid, 9)
        process.terminate()
        process.wait(10)


@pytest.mark.parametrize("desktop", ["xfce"], indirect=True)
def test_a_mode_change_during_a_pause_is_drawn(desktop, engine, tmp_path):
    """the picture is red on the left and blue on the right, on the smaller screen the middle is somewhere else"""
    image = pytest.importorskip("PIL.Image")
    if shutil.which("ffmpeg") is None:
        pytest.skip("no ffmpeg")
    wallpaper = tmp_path / "halves"
    wallpaper.mkdir()
    subprocess.run(["ffmpeg", "-y", "-loglevel", "error", "-f", "lavfi", "-i",
                    "color=c=red:s=1280x720:r=30:d=3,drawbox=x=640:w=640:h=720:color=blue:t=fill", "-pix_fmt", "yuv420p",
                    str(wallpaper / "video.mp4")], check=True)
    (wallpaper / "project.json").write_text(json.dumps({"file": "video.mp4", "type": "video", "title": "halves"}))
    output = desktop.output_names()[0]
    width, height = desktop.size
    _x(desktop, "xrandr", "--output", output, "--mode", f"{width}x{height}")
    time.sleep(2)
    log, control = tmp_path / "engine.log", tmp_path / "control"
    process = desktop.client([engine["binary"], "--assets-dir", engine["assets"], "--screen-root", output, "--silent",
                              "--fps", "30", "--control-file", str(control), str(wallpaper)], log=log)

    def colour():
        desktop.shot(tmp_path / "shot.png")
        return image.open(tmp_path / "shot.png").convert("RGB").getpixel((800, 360))

    try:
        time.sleep(6)
        assert colour()[0] > 200, log.read_text(errors="replace")[-800:]
        control.write_text("pause=on\n")
        os.kill(process.pid, signal.SIGUSR1)
        time.sleep(2)
        assert "Paused: user" in log.read_text(errors="replace")
        _x(desktop, "xrandr", "--fb", f"{width}x{height}", "--output", output, "--mode", "1280x720")
        time.sleep(4)
        assert colour()[2] > 200, "the wallpaper still has the layout of the old mode"
    finally:
        process.terminate()
        process.wait(10)
        _x(desktop, "xrandr", "--output", output, "--mode", f"{width}x{height}")
