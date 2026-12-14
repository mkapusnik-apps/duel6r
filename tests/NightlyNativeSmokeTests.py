#!/usr/bin/env python3
"""Fixture coverage of nightly archive validation, capture, and the release receipt gate."""

import hashlib
import importlib.util
import io
import json
from pathlib import Path
import stat
import sys
import tarfile
import tempfile
import unittest
from unittest import mock
import zipfile


DOCKER = Path(__file__).resolve().parents[1] / "docker"
sys.path.insert(0, str(DOCKER))
SPEC = importlib.util.spec_from_file_location("nightly_native", DOCKER / "nightly-native-smoke.py")
smoke = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(smoke)
SOURCE = "1" * 40


class NativeSmokeTests(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)

    def test_receipt_is_bound_to_source_target_status_and_exact_archive(self):
        target = "macos-arm64"
        archive = self.root / smoke.TARGETS[target]
        archive.write_bytes(b"fixture asset")
        receipt = self.root / "passed.json"
        record = {"target": target, "source_sha": SOURCE, "status": "first-playable-round",
                  "archive_sha256": hashlib.sha256(archive.read_bytes()).hexdigest(),
                  "executable_sha256": "2" * 64}
        with self.assertRaises(FileNotFoundError):
            smoke.verify(target, archive, SOURCE, receipt)
        for field, value in (("target", "macos-x86_64"), ("source_sha", "3" * 40),
                             ("status", "main-menu"), ("archive_sha256", "4" * 64),
                             ("executable_sha256", None)):
            with self.subTest(field=field):
                receipt.write_text(json.dumps(dict(record, **{field: value})))
                with self.assertRaises(ValueError):
                    smoke.verify(target, archive, SOURCE, receipt)
        receipt.write_text(json.dumps(record))
        smoke.verify(target, archive, SOURCE, receipt)
        archive.write_bytes(b"same named, different package")
        with self.assertRaisesRegex(ValueError, "mismatched"):
            smoke.verify(target, archive, SOURCE, receipt)

    def test_mac_zip_allows_relocatable_links_but_not_escape_or_entries_through_links(self):
        archive = self.root / smoke.TARGETS["macos-x86_64"]
        member = zipfile.ZipInfo(f"{smoke.APP}/Contents/Frameworks/link.dylib")
        member.create_system = 3
        member.external_attr = (stat.S_IFLNK | 0o777) << 16
        for link, child, error in (("library.dylib", False, None),
                                   ("../../../outside", False, "external ZIP link"),
                                   ("library.dylib", True, "descends through a link")):
            with self.subTest(link=link, child=child), zipfile.ZipFile(archive, "w") as bundle:
                bundle.writestr(member, link)
                if child:
                    bundle.writestr(f"{member.filename}/unexpected", "")
            if error:
                with self.assertRaisesRegex(ValueError, error):
                    smoke.validate_mac_zip(archive)
            else:
                smoke.validate_mac_zip(archive)

    def arm_fixture(self, exe, manifest_digest, extra=None):
        archive = self.root / smoke.TARGETS["linux-aarch64"]
        with tarfile.open(archive, "w:gz") as bundle:
            files = {"./duel6r": exe, "./linux-aarch64.sha256sums": f"{manifest_digest}  duel6r\n".encode()}
            if extra:
                files[extra] = b"unexpected"
            for name, data in files.items():
                member = tarfile.TarInfo(name)
                member.mode = 0o755
                member.size = len(data)
                bundle.addfile(member, io.BytesIO(data))
        return archive

    def test_arm_tar_checks_architecture_and_manifest(self):
        runtime = self.root / "runtime"
        runtime.mkdir()
        # Header fixture only: never executed and not ARM platform evidence.
        arm = b"\x7fELF\x02\x01\x01" + bytes(11) + b"\xb7\x00"
        checksum = hashlib.sha256(arm).hexdigest()
        archive = self.arm_fixture(arm, checksum)
        self.assertEqual(smoke.install_arm(archive, runtime).read_bytes(), arm)
        for exe, sha, extra, error in ((arm[:18] + b"\x3e\x00", checksum, None, "AArch64 ELF"),
                                       (arm, "0" * 64, None, "manifest mismatch"),
                                       (arm, checksum, "./duel6r.exe", "includes an x86 client"),
                                       (arm, checksum, "../outside", "unsafe archive path")):
            with self.subTest(error=error), tempfile.TemporaryDirectory(dir=self.root) as extracted:
                archive = self.arm_fixture(exe, sha, extra)
                with self.assertRaisesRegex(ValueError, error):
                    smoke.install_arm(archive, Path(extracted))

    def test_raw_capture_recognizes_roster_without_png_fallback(self):
        # Odd width and asymmetric anchors expose padded rows, flipped rows, or BGR.
        canvas = smoke.MacCanvas(853, 700)
        frame = bytearray(b"\x23\x17\x3d" * (canvas.width * canvas.height))

        def paint(box, rgb):
            left, top, right, bottom = canvas.box(box)
            for y in range(top, bottom):
                offset = (y * canvas.width + left) * 3
                frame[offset:offset + 3 * (right - left)] = rgb * (right - left)

        for box in ((180, 560, 130, 12), (540, 560, 90, 12), (795, 560, 35, 12)):
            paint(box, b"\x00\x00\xc8")
        paint((285, 330, 12, 70), b"\xff\xff\xff")
        for row in range(3):
            paint((337, 536 - row * 18, 54, 15), b"\xff\xff\xff")
        paint((339, 540, 10, 4), b"\x00\x00\x00")
        valid = bytes(frame)

        for label, pixels in (("valid", valid), ("truncated", valid[:-1]), ("empty", b"")):
            with self.subTest(buffer=label):
                def capture(path):
                    path.write_bytes(b"fixture PNG evidence")
                    return pixels

                journey = smoke.Journey(self.root, canvas, capture, None, None)
                app = mock.Mock()
                app.poll.return_value = None
                # Even a recognizable PNG must not rescue a malformed raw capture.
                with mock.patch("nightly_local_play.load_rgb", return_value=valid) as load_png, \
                        mock.patch("nightly_local_play.time.monotonic", side_effect=(0, 0, 2)), \
                        mock.patch("nightly_local_play.time.sleep"):
                    check_roster = lambda rgb: journey.roster(rgb, 1)
                    if label == "valid":
                        journey.wait_frame(app, "one-player", check_roster, seconds=1)
                    else:
                        with self.assertRaisesRegex(ValueError, "one-player deadline:"):
                            journey.wait_frame(app, "one-player", check_roster, seconds=1)
                    load_png.assert_not_called()
                self.assertEqual((self.root / "one-player.png").read_bytes(), b"fixture PNG evidence")

    def test_failed_runtime_never_writes_a_publication_receipt(self):
        target = "linux-aarch64"
        archive = self.root / smoke.TARGETS[target]
        archive.write_bytes(b"fixture asset")
        for program, failure in (("exec sleep 30", "main-menu deadline: main-menu anchors not recognized"),
                                 ("exit 7", "application exited with status 7")):
            with self.subTest(program=program):
                evidence = self.root / program.split()[0]

                def install_fixture(_archive, runtime):
                    exe = runtime / "fixture"
                    exe.write_text(f"#!/bin/sh\n{program}\n")
                    exe.chmod(0o700)
                    return exe

                def fail_before_round(exe, output, env):
                    canvas = smoke.X11_CANVAS
                    journey = smoke.Journey(output, canvas, lambda _path: None, None, None)

                    def check_menu(app):
                        if program.startswith("exit"):
                            app.wait(timeout=3)
                        # Exercise the real frame classifier against a blank client,
                        # independently of Xvfb or a particular target architecture.
                        with mock.patch("nightly_local_play.load_rgb",
                                        return_value=bytes(canvas.width * canvas.height * 3)):
                            journey.wait_frame(app, "main-menu", lambda frame: journey.roster(frame, 0), seconds=.3)

                    smoke.run_app(exe, exe.parent, output, env, check_menu)

                with mock.patch.object(smoke.platform, "machine", return_value="aarch64"), \
                        mock.patch.object(smoke, "install_arm", side_effect=install_fixture), \
                        mock.patch.object(smoke, "arm_journey", side_effect=fail_before_round), \
                        self.assertRaisesRegex(ValueError, failure):
                    smoke.smoke(target, archive, SOURCE, evidence, None)
                self.assertTrue((evidence / "identity.json").is_file())
                self.assertFalse((evidence / "passed.json").exists())


if __name__ == "__main__":
    unittest.main()
