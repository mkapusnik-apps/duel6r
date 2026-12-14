#!/usr/bin/env python3
"""Compatibility smoke of the exact Windows executable in a combined nightly ZIP."""

import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import time
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tools.native_visual.common import digest, require, sha
from tools.native_visual.recognition import Canvas, MAIN, recognize
from tests.SharedArenaImageAssertions import (
    assert_shared_viewport, assert_start_prompt, blue_overlay_fraction, load_rgb,
    ranking_geometry, region_pixels,
)


EVIDENCE = Path("/tmp/evidence")
CANVAS = Canvas(1280, 900)
LABEL = "Windows x64 Wine/Linux compatibility smoke"


def install_package(archive, runtime):
    with zipfile.ZipFile(archive) as bundle:
        seen = set()
        for item in bundle.infolist():
            path = Path(item.filename)
            require(not path.is_absolute() and ".." not in path.parts
                    and "\\" not in item.filename and str(path).casefold() not in seen,
                    f"unsafe or duplicate ZIP path: {item.filename}")
            seen.add(str(path).casefold())
            bundle.extract(item, runtime)
    exe = runtime / "duel6r.exe"
    require(exe.is_file(), "ZIP is missing root duel6r.exe")
    with exe.open("rb") as stream:
        header = stream.read(64)
        require(len(header) == 64 and header[:2] == b"MZ", "duel6r.exe has no DOS header")
        stream.seek(struct.unpack_from("<I", header, 60)[0])
        pe = stream.read(26)
        require(len(pe) == 26 and pe[:6] == b"PE\0\0\x64\x86" and pe[24:] == b"\x0b\x02",
                "duel6r.exe is not Windows x86-64 PE32+")
    require((runtime / "duel6r").is_file(), "ZIP is missing the Linux half of the combined bundle")
    return exe


def roster(frame, count):
    matched, anchors = recognize(frame, CANVAS, MAIN)
    require(matched, f"main-menu anchors not recognized: {anchors}")
    # Player name cells are white with black text; the neighboring controller
    # selectors are outside these bounds. Two fixture names are available, but
    # none is in the playing list until clicked.
    ink_counts = []
    for row in range(3):
        bounds = CANVAS.box((337, 536 - row * 18, 54, 15))
        pixels = region_pixels(frame, *bounds)
        ink = sum(max(rgb) <= 64 for rgb in pixels)
        white = sum(min(rgb) >= 240 for rgb in pixels)
        require(white > len(pixels) * .75, f"player cell {row + 1} has no white backing")
        ink_counts.append(ink)
    require(all(ink >= 30 if i < count else ink <= 3 for i, ink in enumerate(ink_counts)),
            f"expected {count} selected player rows, observed dark pixels {ink_counts}")
    return f"{count} selected player rows; dark pixels {ink_counts}"


def playable_round(frame, show_ranking=True):
    assert_shared_viewport(frame, "playable-round")
    left, width, rows = ranking_geometry(2, 0)  # P01 and P02
    for row in range(rows):
        y = 7 + 16 * row
        pixels = region_pixels(frame, left + 1, y, left + width - 1, y + 10)
        rendered = (blue_overlay_fraction(pixels) >= .25
                    and sum(r >= 170 and g >= 170 and b <= 85 for r, g, b in pixels) >= 10)
        require(rendered == show_ranking,
                f"live ranking entry {row + 1}: rendered={rendered}, expected={show_ranking}")
    # Positive arena content outside the HUD, including dark maps.
    colors = {frame[i:i + 3] for i in range(CANVAS.width * 3 * 40, len(frame), 3 * 17)}
    require(len(colors) >= 32, "live arena did not render")
    ranking = "visible" if show_ranking else "hidden"
    return f"live arena rendered; both player ranking entries {ranking}"


def statistics_prompt(frame):
    assert_start_prompt(frame, "local-play")
    # The short confirmation is centered; a wider content-error message can
    # also be pink with red text, but must not be accepted as the confirmation.
    for x in (400, 880):
        flank = region_pixels(frame, x, 444, x + 20, 456)
        require((255, 204, 204) not in flank, "wide error dialog instead of statistics confirmation")
    return "statistics confirmation rendered"


def phase(name):
    print(f"{time.strftime('%FT%TZ', time.gmtime())} phase={name}", flush=True)


def command(*args, **kwargs):
    return subprocess.check_output(args, timeout=kwargs.pop("timeout", 5), **kwargs)


def logged_command(log, *args, timeout=30):
    with (EVIDENCE / log).open("ab") as stream:
        subprocess.run(args, stdout=stream, stderr=subprocess.STDOUT, timeout=timeout, check=True)


def wait_frame(app, name, recognize_frame, seconds=15):
    phase(name)
    deadline = time.monotonic() + seconds
    screenshot = EVIDENCE / f"{name}.png"
    observation = "no frame captured"
    while time.monotonic() < deadline:
        require(app.poll() is None, f"application exited with status {app.returncode}")
        command("import", "-window", "root", str(screenshot))
        try:
            observation = recognize_frame(load_rgb(str(screenshot)))
        except (ValueError, AssertionError) as error:
            observation = str(error)
        else:
            require(app.poll() is None, f"application exited with status {app.returncode}")
            print(f"{name}: {observation}", flush=True)
            return
        time.sleep(.15)
    raise ValueError(f"{name} deadline: {observation}")


def choose_person(row):
    def click(x, y):
        x, y = CANVAS.point(x, y)
        command("xdotool", "mousemove", str(x), str(y), "mousedown", "1",
                "sleep", ".08", "mouseup", "1")

    click(75, 525 - 18 * row)
    click(300, 267)  # >> transfers the highlighted person to the player list.


def local_play(app):
    wait_frame(app, "main-menu", lambda frame: roster(frame, 0), seconds=25)
    choose_person(0)
    wait_frame(app, "one-player", lambda frame: roster(frame, 1))
    choose_person(1)
    wait_frame(app, "two-players", lambda frame: roster(frame, 2))
    command("xdotool", "key", "F1")
    wait_frame(app, "start-prompt", statistics_prompt)
    command("xdotool", "key", "n")
    wait_frame(app, "playable-round", playable_round)
    # F4 is handled in the live round and does not move players or advance it.
    # Send each key once and wait for its rendered effect, not a fixed delay.
    command("xdotool", "key", "F4")
    wait_frame(app, "round-ranking-hidden", lambda frame: playable_round(frame, False), seconds=8)
    command("xdotool", "key", "F4")
    wait_frame(app, "round-ranking-restored", playable_round, seconds=8)


def terminate(process):
    if process and process.poll() is None:
        process.kill()
        process.wait(timeout=5)


def run_wine(exe, scratch):
    runtime = exe.parent
    home = scratch / "home"
    home.mkdir()
    os.environ.update(HOME=str(home), WINEPREFIX=str(scratch / "prefix"), WINEARCH="win64",
                      XDG_CACHE_HOME=str(home / ".cache"), XDG_CONFIG_HOME=str(home / ".config"),
                      XDG_DATA_HOME=str(home / ".local/share"), DISPLAY=":99",
                      SDL_AUDIODRIVER="dummy", LIBGL_ALWAYS_SOFTWARE="1",
                      WINEDLLOVERRIDES="winemenubuilder.exe=")
    display = app = None
    try:
        phase("display-start")
        with (EVIDENCE / "xvfb.log").open("wb") as stream:
            display = subprocess.Popen(
                ["Xvfb", ":99", "-screen", "0", "1280x900x24", "+extension", "GLX",
                 "+render", "-noreset", "-nolisten", "tcp"], stdout=stream, stderr=stream)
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
        logged_command("graphics.log", "glxinfo", "-B", timeout=10)
        phase("wine-prefix")
        logged_command("wineboot.log", "wine", "--version")
        logged_command("wineboot.log", "wineboot", "-i")
        phase("app-launch")
        with (EVIDENCE / "app.stdout").open("wb") as out, (EVIDENCE / "app.stderr").open("wb") as err:
            app = subprocess.Popen(["wine", f"./{exe.name}"], cwd=runtime, stdout=out, stderr=err)
        local_play(app)
        phase("stop-before-round-completion")
        logged_command("shutdown.log", "wineserver", "-k", timeout=5)
        app.wait(timeout=5)
    finally:
        # Container removal also owns Wine's descendants if a tool hangs.
        terminate(app)
        terminate(display)


def main():
    EVIDENCE.mkdir()
    archive = Path(sys.argv[1])
    source_sha = sha(sys.argv[2], 40)
    print(f"{LABEL} only (not native Windows acceptance); source={source_sha}", flush=True)
    phase("package-validation")
    zip_digest = digest(archive)
    identity = EVIDENCE / "identity.txt"
    identity.write_text(f"source_sha={source_sha}\nzip_sha256={zip_digest}\n")
    # Docker removes the entire private installation and Wine prefix after
    # collecting evidence. Do not race Wine's final writes by deleting it here.
    scratch = Path(tempfile.mkdtemp(prefix="nightly-windows-"))
    exe = install_package(archive, scratch / "runtime")
    with identity.open("a") as stream:
        stream.write(f"exe_sha256={digest(exe)}\n")
    # Only the disposable installation gets a local Persons fixture, not an
    # external profile. Do not overwrite any shipped file, or preselect players.
    stats = dict.fromkeys(("shots", "hits", "kills", "wins", "penalties", "games",
                          "timeAlive", "totalGameTime"), 0)
    with (exe.parent / "data/persons.json").open("x") as stream:
        json.dump({"persons": [dict(stats, name=name) for name in ("P01", "P02")],
                   "playing": [], "rounds": 0}, stream)
    run_wine(exe, scratch)
    (EVIDENCE / "passed-zip-sha256.txt").write_text(zip_digest + "\n")
    print(f"PASS: {LABEL}; stopped at the first playable round", flush=True)


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        raise SystemExit(f"{LABEL} failed: {error}") from error
