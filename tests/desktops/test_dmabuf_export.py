"""--screenshot-dmabuf-fd with several wallpapers in one output: the exported picture is the whole output, every slot where the
screenshot bitmap puts it, bars black (tools/dmabuf/dmabuf_probe receives frames like the editor's preview)"""
import os
import subprocess
from pathlib import Path

import pytest
from PIL import Image

from test_split import BLUE, GREEN, RED, _probe

PROBE = Path(__file__).resolve().parents[2] / "tools/dmabuf/dmabuf_probe"


@pytest.fixture
def sway(desktop_factory):
    return desktop_factory("sway")


@pytest.fixture(scope="module")
def probe():
    if not PROBE.exists():
        subprocess.run([str(PROBE.parent / "build.sh")], check=True, stdout=subprocess.DEVNULL)
    return PROBE


def _exported(sway, engine, probe, tmp_path, *slots, after=()):
    output = sway.output_names()[0]
    argv = [str(probe), str(tmp_path / "frame.ppm"), "20", engine["binary"], "--assets-dir", engine["assets"], "--silent",
            "--fps", "30", "--screenshot", str(tmp_path / "live.bmp"), "--screenshot-delay", "1", "--screenshot-repeat"]
    for wallpaper in slots:
        argv += ["--screen-slot", output, "--bg", str(wallpaper)]
    argv += list(after)
    env = {"LWE_HEADLESS_DEVICE": os.environ.get("LWE_HEADLESS_DEVICE", "")} if os.environ.get("LWE_HEADLESS_DEVICE") else {}
    log = tmp_path / "probe.log"
    process = sway.client(argv, log=log, env=env)

    try:
        process.wait(120)
    except subprocess.TimeoutExpired:
        process.kill()
        pytest.fail("the probe got no frames:\n" + log.read_text()[-1500:])

    assert (tmp_path / "frame.ppm").exists(), log.read_text()[-1500:]
    return Image.open(tmp_path / "frame.ppm").convert("RGB")


def _close(pixel, color):
    return all(abs(a - b) < 8 for a, b in zip(pixel, color))


def test_slots_go_side_by_side(sway, engine, probe, tmp_path):
    portrait = _probe(tmp_path / "a", "A", (1080, 1920), RED)
    landscape = _probe(tmp_path / "b", "B", (1920, 1080), GREEN)
    picture = _exported(sway, engine, probe, tmp_path, portrait, landscape)

    assert picture.size == sway.size
    assert _close(picture.getpixel((455, 540)), RED), picture.getpixel((455, 540))
    assert _close(picture.getpixel((470, 540)), GREEN), picture.getpixel((470, 540))
    assert _close(picture.getpixel((1910, 1070)), GREEN)


def test_bars_are_black(sway, engine, probe, tmp_path):
    first = _probe(tmp_path / "a", "A", (1080, 1920), RED)
    second = _probe(tmp_path / "b", "B", (1080, 1920), BLUE)
    picture = _exported(sway, engine, probe, tmp_path, first, second, after=("--split-layout", "center"))

    assert _close(picture.getpixel((340, 540)), (0, 0, 0)), picture.getpixel((340, 540))
    assert _close(picture.getpixel((365, 540)), RED), picture.getpixel((365, 540))
    assert _close(picture.getpixel((1555, 540)), BLUE), picture.getpixel((1555, 540))
    assert _close(picture.getpixel((1580, 540)), (0, 0, 0)), picture.getpixel((1580, 540))
