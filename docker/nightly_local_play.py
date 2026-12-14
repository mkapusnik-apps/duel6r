"""Rendered checkpoints shared by the packaged nightly smoke drivers."""

from contextlib import contextmanager
import json
import subprocess
import time

from tools.native_visual.common import require
from tools.native_visual.recognition import Canvas, MAIN, recognize
from tests.SharedArenaImageAssertions import (
    assert_shared_viewport, assert_start_prompt, blue_overlay_fraction, load_rgb,
    ranking_geometry, region_pixels,
)


X11_CANVAS = Canvas(1280, 900)


def phase(name):
    print(f"{time.strftime('%FT%TZ', time.gmtime())} phase={name}", flush=True)


def command(*args, **kwargs):
    return subprocess.check_output(args, timeout=kwargs.pop("timeout", 5), **kwargs)


def fixture(save):
    stats = dict.fromkeys(("shots", "hits", "kills", "wins", "penalties", "games",
                          "timeAlive", "totalGameTime"), 0)
    with save.open("x") as stream:
        json.dump({"persons": [dict(stats, name=name) for name in ("P01", "P02")],
                   "playing": [], "rounds": 0}, stream)


def terminate(process):
    if process and process.poll() is None:
        process.kill()
        process.wait(timeout=5)


@contextmanager
def xvfb(evidence):
    phase("display-start")
    with (evidence / "xvfb.log").open("wb") as stream:
        display = subprocess.Popen(
            ["Xvfb", ":99", "-screen", "0", "1280x900x24", "+extension", "GLX",
             "+render", "-noreset", "-nolisten", "tcp"], stdout=stream, stderr=stream)
    try:
        for _ in range(20):
            require(display.poll() is None, "Xvfb exited")
            try:
                geometry = command("xdotool", "getdisplaygeometry", stderr=subprocess.DEVNULL)
            except subprocess.CalledProcessError:
                time.sleep(.25)
            else:
                require(geometry.strip() == b"1280 900", f"unexpected Xvfb geometry: {geometry!r}")
                break
        else:
            raise ValueError("Xvfb did not become ready")
        yield
    finally:
        terminate(display)


def x11_click(x, y):
    command("xdotool", "mousemove", str(x), str(y), "mousedown", "1",
            "sleep", ".08", "mouseup", "1")


def x11_key(key):
    command("xdotool", "key", key)


def x11_capture(screenshot):
    command("import", "-window", "root", str(screenshot))


class Journey:
    def __init__(self, evidence, canvas, capture, click, key):
        self.evidence = evidence
        self.canvas = canvas
        self.capture, self.click, self.key = capture, click, key

    def roster(self, frame, count):
        matched, anchors = recognize(frame, self.canvas, MAIN)
        require(matched, f"main-menu anchors not recognized: {anchors}")
        # Name cells have white backing; controller selectors are outside them.
        ink_counts = []
        for row in range(3):
            bounds = self.canvas.box((337, 536 - row * 18, 54, 15))
            pixels = region_pixels(frame, *bounds, self.canvas.width)
            ink = sum(max(rgb) <= 64 for rgb in pixels)
            white = sum(min(rgb) >= 240 for rgb in pixels)
            require(white > len(pixels) * .75, f"player cell {row + 1} has no white backing")
            ink_counts.append(ink)
        require(all(ink >= 30 if i < count else ink <= 3 for i, ink in enumerate(ink_counts)),
                f"expected {count} selected player rows, observed dark pixels {ink_counts}")
        return f"{count} selected player rows; dark pixels {ink_counts}"

    def playable_round(self, frame, show_ranking=True):
        width, height = self.canvas.width, self.canvas.height
        assert_shared_viewport(frame, "playable-round", height, width)
        left, ranking_width, rows = ranking_geometry(2, 0, width)  # P01 and P02
        for row in range(rows):
            y = 7 + 16 * row
            pixels = region_pixels(frame, left + 1, y, left + ranking_width - 1, y + 10, width)
            rendered = (blue_overlay_fraction(pixels) >= .25
                        and sum(r >= 170 and g >= 170 and b <= 85 for r, g, b in pixels) >= 10)
            require(rendered == show_ranking,
                    f"live ranking entry {row + 1}: rendered={rendered}, expected={show_ranking}")
        colors = {frame[i:i + 3] for i in range(width * 3 * 40, len(frame), 3 * 17)}
        require(len(colors) >= 32, "live arena did not render")
        ranking = "visible" if show_ranking else "hidden"
        return f"live arena rendered; both player ranking entries {ranking}"

    def statistics_prompt(self, frame):
        width, height = self.canvas.width, self.canvas.height
        assert_start_prompt(frame, "local-play", height, width)
        # Reject the wider content-error dialog, even if it is pink/red.
        for x in (width // 2 - 240, width // 2 + 240):
            flank = region_pixels(frame, x, height // 2 - 6, x + 20, height // 2 + 6, width)
            require((255, 204, 204) not in flank, "wide error dialog instead of statistics confirmation")
        return "statistics confirmation rendered"

    def wait_frame(self, app, name, recognize_frame, seconds=15):
        phase(name)
        deadline = time.monotonic() + seconds
        screenshot = self.evidence / f"{name}.png"
        observation = "no frame captured"
        while time.monotonic() < deadline:
            require(app.poll() is None, f"application exited with status {app.returncode}")
            try:
                frame = self.capture(screenshot)
                if frame is None:  # X11 adapters write only PNG evidence.
                    frame = load_rgb(str(screenshot), self.canvas.height, self.canvas.width)
                else:
                    expected = self.canvas.width * self.canvas.height * 3
                    require(isinstance(frame, bytes), "capture did not return RGB bytes")
                    require(len(frame) == expected, f"expected {expected} RGB bytes, got {len(frame)}")
                observation = recognize_frame(frame)
            except (ValueError, AssertionError) as error:
                observation = str(error)
            else:
                require(app.poll() is None, f"application exited with status {app.returncode}")
                print(f"{name}: {observation}", flush=True)
                return
            time.sleep(.15)
        raise ValueError(f"{name} deadline: {observation}")

    def choose_person(self, row):
        self.click(*self.canvas.point(75, 525 - 18 * row))
        self.click(*self.canvas.point(300, 267))  # >> transfers the highlighted person.

    def run(self, app):
        self.wait_frame(app, "main-menu", lambda frame: self.roster(frame, 0), seconds=25)
        self.choose_person(0)
        self.wait_frame(app, "one-player", lambda frame: self.roster(frame, 1))
        self.choose_person(1)
        self.wait_frame(app, "two-players", lambda frame: self.roster(frame, 2))
        self.key("F1")
        self.wait_frame(app, "start-prompt", self.statistics_prompt)
        self.key("n")
        self.wait_frame(app, "playable-round", self.playable_round)
