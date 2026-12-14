#!/usr/bin/env python3
"""Compatibility smoke of the exact Windows executable in a combined nightly ZIP."""

import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tools.native_visual.common import digest, require, sha
from nightly_local_play import (
    Journey, X11_CANVAS, fixture, phase, terminate, x11_capture, x11_click, x11_key, xvfb,
)


EVIDENCE = Path("/tmp/evidence")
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


def logged_command(log, *args, timeout=30):
    with (EVIDENCE / log).open("ab") as stream:
        subprocess.run(args, stdout=stream, stderr=subprocess.STDOUT, timeout=timeout, check=True)


def run_wine(exe, scratch):
    runtime = exe.parent
    home = scratch / "home"
    home.mkdir()
    os.environ.update(HOME=str(home), WINEPREFIX=str(scratch / "prefix"), WINEARCH="win64",
                      XDG_CACHE_HOME=str(home / ".cache"), XDG_CONFIG_HOME=str(home / ".config"),
                      XDG_DATA_HOME=str(home / ".local/share"), DISPLAY=":99",
                      SDL_AUDIODRIVER="dummy", LIBGL_ALWAYS_SOFTWARE="1",
                      WINEDLLOVERRIDES="winemenubuilder.exe=")
    app = None
    with xvfb(EVIDENCE):
        logged_command("graphics.log", "glxinfo", "-B", timeout=10)
        phase("wine-prefix")
        logged_command("wineboot.log", "wine", "--version")
        logged_command("wineboot.log", "wineboot", "-i")
        phase("app-launch")
        try:
            with (EVIDENCE / "app.stdout").open("wb") as out, (EVIDENCE / "app.stderr").open("wb") as err:
                app = subprocess.Popen(["wine", f"./{exe.name}"], cwd=runtime, stdout=out, stderr=err)
            journey = Journey(EVIDENCE, X11_CANVAS, x11_capture, x11_click, x11_key)
            journey.run(app)
            # Keep the existing Wine-only live-input check without moving players
            # or advancing the round. The native smokes stop at round entry.
            x11_key("F4")
            journey.wait_frame(app, "round-ranking-hidden", lambda frame: journey.playable_round(frame, False), seconds=8)
            x11_key("F4")
            journey.wait_frame(app, "round-ranking-restored", journey.playable_round, seconds=8)
            phase("stop-before-round-completion")
            logged_command("shutdown.log", "wineserver", "-k", timeout=5)
            app.wait(timeout=5)
        finally:
            # Container removal also owns Wine's descendants if a tool hangs.
            terminate(app)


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
    fixture(exe.parent / "data/persons.json")
    run_wine(exe, scratch)
    (EVIDENCE / "passed-zip-sha256.txt").write_text(zip_digest + "\n")
    print(f"PASS: {LABEL}; stopped at the first playable round", flush=True)


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        raise SystemExit(f"{LABEL} failed: {error}") from error
