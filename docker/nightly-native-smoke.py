#!/usr/bin/env python3
"""Local Play smoke and digest gate for exact native nightly packages."""

import argparse
import json
import os
from pathlib import Path
import platform
import stat
import subprocess
import sys
import tarfile
import tempfile
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.native_visual.common import digest, require, sha
from tools.native_visual.recognition import Canvas
from nightly_local_play import (
    Journey, X11_CANVAS, command, fixture, phase, terminate, x11_capture, x11_click, x11_key, xvfb,
)


APP = "Duel 6 Reloaded.app"
TARGETS = {
    "macos-arm64": "duel6r-macos-arm64.zip",
    "macos-x86_64": "duel6r-macos-x86_64.zip",
    "linux-aarch64": "duel6r-linux-aarch64.tar.gz",
}


class MacCanvas(Canvas):
    def __post_init__(self):
        require(850 <= self.width <= 1920 and 700 <= self.height <= 1200,
                f"unsupported fullscreen smoke geometry: {self.width}x{self.height}")


def identity(target, archive, source):
    require(archive.name == TARGETS[target], f"unexpected {target} archive name: {archive.name}")
    return {"target": target, "source_sha": sha(source, 40), "archive_sha256": digest(archive)}


def verify(target, archive, source, receipt):
    expected = identity(target, archive, source)
    record = json.loads(receipt.read_text())
    sha(record.pop("executable_sha256", None))
    require(record == dict(expected, status="first-playable-round"),
            f"{target}: missing or mismatched first-playable-round receipt for {archive}")
    print(f"Verified {target} source={source} archive_sha256={expected['archive_sha256']}")


def archive_path(name):
    path = Path(name)
    require(not path.is_absolute() and ".." not in path.parts and "\\" not in name,
            f"unsafe archive path: {name}")
    return path


def install_arm(archive, runtime):
    with tarfile.open(archive, "r:gz") as bundle:
        seen = set()
        for item in bundle:
            path = archive_path(item.name)
            require(path not in seen and (item.isdir() or item.isreg()), f"unexpected TAR member: {item.name}")
            seen.add(path)
        bundle.extractall(runtime, filter="data")
    exe = runtime / "duel6r"
    with exe.open("rb") as stream:
        header = stream.read(20)
    require(header[:7] == b"\x7fELF\x02\x01\x01" and header[18:20] == b"\xb7\x00",
            "duel6r is not a little-endian 64-bit AArch64 ELF")
    require(not (runtime / "linux-x86_64.sha256sums").exists() and not (runtime / "duel6r.exe").exists(),
            "ARM64 candidate includes an x86 client")
    manifest = runtime / "linux-aarch64.sha256sums"
    entries = {}
    for line in manifest.read_text().splitlines():
        checksum, name = line.split("  ", 1)
        path = archive_path(name)
        require(path not in entries and digest(runtime / path) == sha(checksum),
                f"ARM64 manifest mismatch: {path}")
        entries[path] = checksum
    require(Path("duel6r") in entries, "ARM64 checksum manifest does not cover duel6r")
    return exe


def validate_mac_zip(archive):
    with zipfile.ZipFile(archive) as bundle:
        seen, links = {}, set()
        for item in bundle.infolist():
            path = archive_path(item.filename)
            key = path.as_posix().casefold()
            require(path.parts and path.parts[0] in (APP, "__MACOSX") and key not in seen,
                    f"unexpected or duplicate macOS ZIP member: {item.filename}")
            seen[key] = path
            if stat.S_ISLNK(item.external_attr >> 16):
                # ditto preserves the dylib links. Only permit relative links
                # that stay in the app, and never extract through a link.
                target = Path(bundle.read(item).decode())
                normalized = Path(os.path.normpath(path.parent / target))
                require(path.parts[0] == APP and not target.is_absolute() and normalized.parts
                        and normalized.parts[0] == APP, f"external ZIP link: {path}")
                links.add(key)
        for path in seen.values():
            require(not any(parent.as_posix().casefold() in links for parent in path.parents),
                    f"ZIP member descends through a link: {path}")


def install_mac(archive, runtime, arch, source):
    validate_mac_zip(archive)
    command("ditto", "-x", "-k", str(archive), str(runtime), timeout=30)
    app = runtime / APP
    exe = app / "Contents/MacOS/Duel 6 Reloaded"
    metadata = json.loads((app / "Contents/Resources/build-info.json").read_text())
    require(metadata["architecture"] == arch and metadata["source_revision"] == source,
            "macOS packaged build identity does not match the nightly source and target")
    require(command("lipo", "-archs", str(exe), text=True).strip() == arch,
            f"macOS executable is not thin {arch}")
    command("codesign", "--verify", "--deep", "--strict", str(app), stderr=subprocess.STDOUT, timeout=30)
    return exe


def run_app(exe, cwd, evidence, env, journey):
    phase("app-launch")
    app = None
    try:
        with (evidence / "app.stdout").open("wb") as out, (evidence / "app.stderr").open("wb") as err:
            app = subprocess.Popen([str(exe)], cwd=cwd, env=env, stdout=out, stderr=err)
        journey(app)
        phase("stop-before-round-completion")
        require(app.poll() is None, f"application exited with status {app.returncode}")
    finally:
        terminate(app)


def arm_journey(exe, evidence, env):
    fixture(exe.parent / "data/persons.json")
    env.update(DISPLAY=":99", SDL_AUDIODRIVER="dummy", LIBGL_ALWAYS_SOFTWARE="1")
    os.environ["DISPLAY"] = env["DISPLAY"]  # Only the private Xvfb is available in this container.
    with xvfb(evidence):
        run_app(exe, exe.parent, evidence, env, Journey(evidence, X11_CANVAS, x11_capture, x11_click, x11_key).run)


def mac_journey(exe, scratch, evidence, env, helper):
    phase("macos-gui-preflight")
    env["CFFIXED_USER_HOME"] = env["HOME"]
    with (evidence / "gui.log").open("ab") as log:
        def gui(*args):
            result = subprocess.run([str(helper), *map(str, args)], env=env, stdout=subprocess.PIPE,
                                    stderr=log, timeout=8)
            if result.returncode == 75:
                raise ValueError("packaged process does not yet have a focused fullscreen window; see gui.log")
            if result.returncode:
                raise RuntimeError(f"macOS GUI helper {args[0]} exited {result.returncode}; see gui.log")
            if args[0] != "capture" and result.stdout:
                log.write(result.stdout)
                log.flush()
            return result.stdout

        # Check the same Foundation lookup used by the bundled SDL before
        # creating a fixture or allowing the client to touch a person's data.
        width, height, support = gui("preflight").decode().strip().split("\n", 2)
        canvas = MacCanvas(int(width), int(height))
        require(Path(support).resolve() == Path(env["HOME"]).resolve() / "Library/Application Support",
                "macOS Application Support lookup escaped the isolated home; refusing to launch")
        save = Path(support) / "Duel 6 Reloaded/data/persons.json"
        save.parent.mkdir(parents=True)
        fixture(save)

        def drive(app):
            Journey(evidence, canvas, lambda path: gui("capture", app.pid, width, height, path),
                    lambda x, y: gui("click", app.pid, width, height, x, y),
                    lambda key: gui("key", app.pid, width, height, key)).run(app)

        run_app(exe, scratch, evidence, env, drive)


def smoke(target, archive, source, evidence, helper):
    evidence.mkdir()
    phase("package-validation")
    result = identity(target, archive, source)
    (evidence / "identity.json").write_text(json.dumps(dict(result, host=platform.platform()), indent=2) + "\n")
    print(f"{target} automated nightly Local Play smoke only; {result}", flush=True)
    arch = target.split("-", 1)[1]
    with tempfile.TemporaryDirectory(prefix="duel6r-nightly-") as directory:
        scratch = Path(directory)
        runtime = scratch / "runtime"
        runtime.mkdir()
        home = scratch / "home"
        home.mkdir()
        env = {key: value for key, value in os.environ.items() if not key.startswith("DYLD_")}
        env.update(HOME=str(home), XDG_CACHE_HOME=str(home / ".cache"), XDG_CONFIG_HOME=str(home / ".config"),
                   XDG_DATA_HOME=str(home / ".local/share"))
        if target == "linux-aarch64":
            require(sys.platform == "linux" and platform.machine() == arch, "native Linux AArch64 required")
            exe = install_arm(archive, runtime)
        else:
            require(sys.platform == "darwin" and platform.machine() == arch
                    and command("sysctl", "-in", "sysctl.proc_translated").strip() != b"1",
                    f"native macOS {arch} required (not Rosetta)")
            require(helper is not None, "macOS requires the native GUI helper")
            exe = install_mac(archive, runtime, arch, source)
            require(not (exe.parents[1] / "Resources/data/persons.json").exists(), "unexpected bundled persons.json")
        require(exe.is_file() and os.access(exe, os.X_OK), f"missing packaged executable permissions: {exe}")
        result["executable_sha256"] = digest(exe)
        (evidence / "identity.json").write_text(json.dumps(dict(result, host=platform.platform()), indent=2) + "\n")
        if target == "linux-aarch64":
            arm_journey(exe, evidence, env)
        else:
            mac_journey(exe, scratch, evidence, env, helper)
    require(digest(archive) == result["archive_sha256"], "archive changed during smoke")
    (evidence / "passed.json").write_text(json.dumps(dict(result, status="first-playable-round"), indent=2) + "\n")
    print(f"PASS: {target} automated nightly smoke; stopped at the first playable round", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="action", required=True)
    for action in ("smoke", "verify"):
        sub = subparsers.add_parser(action)
        sub.add_argument("target", choices=TARGETS)
        sub.add_argument("archive", type=Path)
        sub.add_argument("source")
        sub.add_argument("output", type=Path, help="new evidence directory (smoke) or receipt file (verify)")
        if action == "smoke":
            sub.add_argument("--mac-helper", type=Path)
    args = parser.parse_args()
    if args.action == "smoke":
        smoke(args.target, args.archive.resolve(), args.source, args.output, args.mac_helper)
    else:
        verify(args.target, args.archive, args.source, args.output)


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        if isinstance(error, subprocess.CalledProcessError) and error.output:
            output = error.output
            print(output.decode(errors="replace") if isinstance(output, bytes) else output, file=sys.stderr)
        raise SystemExit(f"Native nightly smoke: {error}") from error
