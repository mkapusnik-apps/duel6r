#!/usr/bin/env python3
"""Linux ARM64 Local Play smoke and provenance gate for native nightly packages."""

import argparse
import json
import os
from pathlib import Path
import platform
import subprocess
import sys
import tarfile
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from tools.native_visual.common import digest, require, sha
from nightly_local_play import (
    Journey, fixture, phase, terminate, x11_capture, x11_click, x11_key, xvfb,
)


ARM_TARGET = "linux-aarch64"
TARGETS = {
    "macos-arm64": "duel6r-macos-arm64.zip",
    "macos-x86_64": "duel6r-macos-x86_64.zip",
    ARM_TARGET: "duel6r-linux-aarch64.tar.gz",
}


def identity(target, archive, source):
    require(archive.name == TARGETS[target], f"unexpected {target} archive name: {archive.name}")
    return {"target": target, "source_sha": sha(source, 40), "archive_sha256": digest(archive)}


def verify(target, archive, source, evidence):
    expected = identity(target, archive, source)
    record = json.loads(evidence.read_text())
    require(isinstance(record, dict), f"{target}: invalid evidence object in {evidence}")
    if target == ARM_TARGET:
        sha(record.pop("executable_sha256", None))
        require(record == dict(expected, status="first-playable-round"),
                f"{target}: missing or mismatched first-playable-round receipt for {archive}")
        scope = "first playable round"
    else:
        arch = target.removeprefix("macos-")
        # MacPackagedTests.py augments the external build metadata after
        # packaging and successful non-GUI checks, not the sealed ZIP.
        require(record.get("architecture") == arch and record.get("source_revision") == source,
                f"{target}: build-info architecture or source revision mismatch")
        report = record.get("native_packaged_checks")
        require(isinstance(report, dict), f"{target}: missing or invalid native_packaged_checks")
        require(report.get("architecture") == arch and report.get("source_revision") == source,
                f"{target}: native_packaged_checks architecture or source revision mismatch")
        require(report.get("checks") == "passed" and report.get("gui_executed") is False,
                f"{target}: native_packaged_checks must pass with gui_executed strictly false")
        require(report.get("archive_sha256") == expected["archive_sha256"],
                f"{target}: native_packaged_checks ZIP digest mismatch for {archive}")
        scope = "packaged non-GUI checks only"
    print(f"Verified {target} ({scope}) source={source} archive_sha256={expected['archive_sha256']}")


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
        run_app(exe, exe.parent, evidence, env, Journey(evidence, x11_capture, x11_click, x11_key).run)


def smoke(target, archive, source, evidence):
    require(target == ARM_TARGET, "Local Play smoke is only supported for Linux ARM64")
    evidence.mkdir()
    phase("package-validation")
    result = identity(target, archive, source)
    (evidence / "identity.json").write_text(json.dumps(dict(result, host=platform.platform()), indent=2) + "\n")
    print(f"{target} automated nightly Local Play smoke only; {result}", flush=True)
    with tempfile.TemporaryDirectory(prefix="duel6r-nightly-") as directory:
        scratch = Path(directory)
        runtime = scratch / "runtime"
        runtime.mkdir()
        home = scratch / "home"
        home.mkdir()
        env = {key: value for key, value in os.environ.items() if not key.startswith("DYLD_")}
        env.update(HOME=str(home), XDG_CACHE_HOME=str(home / ".cache"), XDG_CONFIG_HOME=str(home / ".config"),
                   XDG_DATA_HOME=str(home / ".local/share"))
        require(sys.platform == "linux" and platform.machine() == "aarch64", "native Linux AArch64 required")
        exe = install_arm(archive, runtime)
        require(exe.is_file() and os.access(exe, os.X_OK), f"missing packaged executable permissions: {exe}")
        result["executable_sha256"] = digest(exe)
        (evidence / "identity.json").write_text(json.dumps(dict(result, host=platform.platform()), indent=2) + "\n")
        arm_journey(exe, evidence, env)
    require(digest(archive) == result["archive_sha256"], "archive changed during smoke")
    (evidence / "passed.json").write_text(json.dumps(dict(result, status="first-playable-round"), indent=2) + "\n")
    print(f"PASS: {target} automated nightly smoke; stopped at the first playable round", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="action", required=True)
    for action in ("smoke", "verify"):
        sub = subparsers.add_parser(action)
        sub.add_argument("target", choices=(ARM_TARGET,) if action == "smoke" else TARGETS)
        sub.add_argument("archive", type=Path)
        sub.add_argument("source")
        sub.add_argument("evidence", type=Path, help="new evidence directory" if action == "smoke"
                         else "Linux ARM64 passed.json or macOS build-info JSON")
    args = parser.parse_args()
    if args.action == "smoke":
        smoke(args.target, args.archive.resolve(), args.source, args.evidence)
    else:
        verify(args.target, args.archive, args.source, args.evidence)


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        if isinstance(error, subprocess.CalledProcessError) and error.output:
            output = error.output
            print(output.decode(errors="replace") if isinstance(output, bytes) else output, file=sys.stderr)
        raise SystemExit(f"Native nightly verification: {error}") from error
