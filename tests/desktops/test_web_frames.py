import os
import re
import signal
import time
from pathlib import Path

import pytest
from PIL import Image

from conftest import Unsupported

PAGE = Path(__file__).parent / "fixtures/webframes"
# the same page with red and blue swapped
SWAPPED = Path(__file__).parent / "fixtures/webframes_swapped"

# the engine's web host renders on the session's Wayland display and hands its GPU buffers over (--web-frames dmabuf)
SESSIONS = ["sway", "labwc", "wayfire", "niri", "hyprland", "kde", "gnome"]

RED, GREEN, BLUE = (255, 0, 0), (0, 255, 0), (0, 0, 255)
BROWSER = "--ignore-gpu-blocklist --disable-dev-shm-usage"


def _env(engine, switches=BROWSER):
    # a container has no setuid chrome-sandbox, and Chromium's close() wrapper needs libcef.so ahead of libc
    return {
        "LWE_CEF_NO_SANDBOX": "1",
        "LWE_WEB_HOST_PRELOAD": str(Path(engine["binary"]).resolve().parent / "libcef.so"),
        "LWE_WEB_STATS": "1",
        "LWE_CEF_SWITCHES": switches,
    }


def _page_drawn(path, swapped=False):
    """the fixture's three coloured corners, as the page paints them on a screen of any size"""
    image = Image.open(path).convert("RGB")
    width, height = image.size
    found = (
        image.getpixel((width // 10, height // 10)),
        image.getpixel((width * 9 // 10, height // 10)),
        image.getpixel((width // 10, height * 9 // 10)),
    )
    colours = (BLUE, GREEN, RED) if swapped else (RED, GREEN, BLUE)
    return all(max(abs(a - b) for a, b in zip(pixel, expected)) <= 3 for pixel, expected in zip(found, colours))


def _run(desktop, engine, tmp_path, frames, switches=BROWSER, until=None, timeout=60, extra=()):
    log = tmp_path / "engine.log"
    process = desktop.client(
        [engine["binary"], "--assets-dir", engine["assets"], "--screen-root", desktop.output_names()[0], "--silent",
         "--fps", "30", "--web-frames", frames, *extra, str(PAGE)],
        log=log, env=_env(engine, switches),
    )
    shot = tmp_path / "shot.png"
    deadline = time.monotonic() + timeout
    drawn = False
    while time.monotonic() < deadline:
        time.sleep(2)
        assert process.poll() is None, f"the engine exited with {process.returncode}:\n{log.read_text()[-1500:]}"
        try:
            desktop.shot(shot)
        except Unsupported as error:
            pytest.skip(str(error))
        drawn = _page_drawn(shot)
        if drawn and (until is None or until in log.read_text(errors="replace")):
            break
    return process, log, shot, drawn


@pytest.mark.parametrize("desktop", SESSIONS, indirect=True)
def test_dmabuf_frames_draw_the_page(desktop, engine, tmp_path):
    process, log, shot, drawn = _run(desktop, engine, tmp_path, "dmabuf", until="frames arrive as dmabufs")
    try:
        text = log.read_text(errors="replace")
        assert "frames arrive as dmabufs" in text, f"the host sent no GPU buffer on {desktop.name}:\n{text[-1500:]}"
        assert "restarting the web host" not in text
        assert drawn, "the page's colours are not on the screen"
    finally:
        process.terminate()
        process.wait(10)


@pytest.mark.parametrize("desktop", ["sway"], indirect=True)
def test_shared_memory_frames_still_draw_the_page(desktop, engine, tmp_path):
    process, log, shot, drawn = _run(desktop, engine, tmp_path, "shm")
    try:
        assert "frames arrive as dmabufs" not in log.read_text(errors="replace")
        assert drawn
    finally:
        process.terminate()
        process.wait(10)


@pytest.mark.parametrize("desktop", ["sway"], indirect=True)
def test_a_browser_without_gpu_buffers_falls_back_to_shared_memory(desktop, engine, tmp_path):
    """headless Chromium cannot allocate shareable buffers: the host restarts with shared memory frames"""
    process, log, shot, drawn = _run(
        desktop, engine, tmp_path, "dmabuf", switches=BROWSER + " --ozone-platform=headless --use-angle=gl-egl",
        until="restarting the web host", timeout=90,
    )
    try:
        text = log.read_text(errors="replace")
        assert "restarting the web host with shared memory frames" in text
        assert drawn, "the page did not show after the fallback"
        shown = int(text.split("first page content after ")[1].split("ms")[0])
        assert shown < 4000, f"the page was black for {shown} ms, the host did not notice the missing buffers"
    finally:
        process.terminate()
        process.wait(10)


@pytest.mark.parametrize("desktop", ["sway"], indirect=True)
def test_dmabuf_frames_follow_an_output_resize(desktop, engine, tmp_path):
    process, log, shot, drawn = _run(desktop, engine, tmp_path, "dmabuf", until="frames arrive as dmabufs")
    output = desktop.output_names()[0]
    try:
        assert drawn
        desktop.run(["wlr-randr", "--output", output, "--custom-mode", "1280x720"])
        deadline = time.monotonic() + 30
        size = None
        while time.monotonic() < deadline:
            time.sleep(2)
            desktop.shot(shot)
            size = Image.open(shot).size
            if size == (1280, 720) and _page_drawn(shot):
                break
        assert size == (1280, 720), f"the output is {size}"
        assert _page_drawn(shot), "the page is not drawn at the new size"
        assert "restarting the web host" not in log.read_text(errors="replace")
    finally:
        desktop.run(["wlr-randr", "--output", output, "--custom-mode", "1920x1080"])
        process.terminate()
        process.wait(10)


@pytest.mark.parametrize("desktop", ["sway"], indirect=True)
def test_dmabuf_frames_survive_a_hotswap_between_web_wallpapers(desktop, engine, tmp_path):
    control = tmp_path / "control"
    process, log, shot, drawn = _run(
        desktop, engine, tmp_path, "dmabuf", until="frames arrive as dmabufs", extra=("--control-file", str(control))
    )
    try:
        assert drawn
        control.write_text(f"path={SWAPPED}\n")
        os.kill(process.pid, signal.SIGUSR1)
        deadline = time.monotonic() + 40
        swapped = False
        while time.monotonic() < deadline and not swapped:
            time.sleep(2)
            desktop.shot(shot)
            swapped = _page_drawn(shot, swapped=True)
        assert swapped, "the second web wallpaper never replaced the first"
        text = log.read_text(errors="replace")
        assert text.count("frames arrive as dmabufs") == 2, "the new host did not send GPU buffers"
        assert "restarting the web host" not in text
    finally:
        process.terminate()
        process.wait(10)


def _web_host(process):
    children = Path(f"/proc/{process.pid}/task/{process.pid}/children").read_text().split()
    # Chromium can rewrite the command line with spaces between the arguments (the portable build)
    hosts = [int(pid) for pid in children
             if b"--web-host" in re.split(rb"[\0 ]", Path(f"/proc/{pid}/cmdline").read_bytes())]
    return hosts[0] if hosts else None


@pytest.mark.parametrize("frames", ["dmabuf", "shm"])
@pytest.mark.parametrize("desktop", ["sway"], indirect=True)
def test_a_web_host_that_dies_is_started_again(desktop, engine, tmp_path, frames):
    process, log, shot, drawn = _run(desktop, engine, tmp_path, frames, until="first page content after")
    try:
        assert drawn
        first = _web_host(process)
        os.kill(first, signal.SIGKILL)
        deadline = time.monotonic() + 40
        while time.monotonic() < deadline and log.read_text(errors="replace").count("first page content after") < 2:
            time.sleep(1)
        text = log.read_text(errors="replace")
        assert process.poll() is None, f"the engine exited with {process.returncode}:\n{text[-1500:]}"
        assert text.count("first page content after") == 2, f"no page from a second host:\n{text[-1500:]}"
        assert _web_host(process) not in (None, first)
        assert "restarting the web host" not in text
        desktop.shot(shot)
        assert _page_drawn(shot), "the page is not on the screen"
    finally:
        process.terminate()
        process.wait(10)


PAUSE_PAGE = Path(__file__).parent / "fixtures/webpause"


def _probe_lines(log):
    return [line.split("PROBE ", 1)[1] for line in log.read_text(errors="replace").splitlines() if "PROBE " in line]


@pytest.mark.parametrize("desktop", ["sway"], indirect=True)
def test_web_pause_and_general_properties_reach_the_page(desktop, engine, tmp_path):
    """the page gets applyGeneralProperties (fps, language) and setPaused while a fullscreen window pauses it, and its
    own timers and animation frames stop meanwhile"""
    log = tmp_path / "engine.log"
    process = desktop.client(
        [engine["binary"], "--assets-dir", engine["assets"], "--screen-root", desktop.output_names()[0], "--silent",
         "--fps", "30", "--web-frames", "shm", str(PAUSE_PAGE)],
        log=log, env=_env(engine),
    )
    probe = None
    try:
        deadline = time.monotonic() + 60
        while time.monotonic() < deadline and not any(line.startswith("general") for line in _probe_lines(log)):
            time.sleep(1)
            assert process.poll() is None, log.read_text()[-1500:]
        general = [line for line in _probe_lines(log) if line.startswith("general")]
        assert general, f"no applyGeneralProperties:\n{log.read_text(errors='replace')[-1500:]}"
        assert '"fps":30' in general[0] and '"language":"' in general[0], general[0]

        from desktops.runner import Userland, terminate
        from conftest import REPO

        probe = desktop.spawn("fullscreen-probe", ["python3", str(REPO / "tools/desktops/wayland_window.py"), "fullscreen"],
                              userland=Userland("native"))
        time.sleep(6)
        lines = _probe_lines(log)
        assert "setPaused true" in lines, lines[-10:]
        counters = [line for line in lines if line.startswith("counters")]
        time.sleep(3)
        still = [line for line in _probe_lines(log) if line.startswith("counters")]
        # nothing counts while paused: the report itself is a held timer, so no new line shows up at all
        assert still[-1] == counters[-1], (counters[-1], still[-1])

        terminate([probe.pid])
        probe = None
        time.sleep(6)
        assert "setPaused false" in _probe_lines(log)
        after = [line for line in _probe_lines(log) if line.startswith("counters")]
        assert after[-1] != counters[-1], "the page's timers did not resume"
    finally:
        if probe is not None:
            from desktops.runner import terminate as stop

            stop([probe.pid])
        process.terminate()
        process.wait(10)
