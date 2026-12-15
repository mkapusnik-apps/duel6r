#!/usr/bin/env python3
"""Fixture coverage of nightly archive validation, runtime failure, and provenance."""

import hashlib
import importlib.util
import io
import json
from pathlib import Path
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
from nightly_local_play import X11_CANVAS

SOURCE = "1" * 40


class NativeSmokeTests(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name)

    def test_receipt_is_bound_to_source_target_status_and_exact_archive(self):
        target = "linux-aarch64"
        archive = self.root / smoke.TARGETS[target]
        archive.write_bytes(b"fixture asset")
        receipt = self.root / "passed.json"
        record = {"target": target, "source_sha": SOURCE, "status": "first-playable-round",
                  "archive_sha256": hashlib.sha256(archive.read_bytes()).hexdigest(),
                  "executable_sha256": "2" * 64}
        with self.assertRaises(FileNotFoundError):
            smoke.verify(target, archive, SOURCE, receipt)
        for field, value in (("target", "macos-arm64"), ("source_sha", "3" * 40),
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

    def test_macos_gate_requires_matching_native_packaged_checks(self):
        arch = "arm64"
        target = f"macos-{arch}"
        archive = self.root / f"duel6r-macos-{arch}.zip"
        with zipfile.ZipFile(archive, "w") as bundle:
            bundle.writestr("fixture.txt", "ZIP bytes only; no runnable app")
        metadata = self.root / "build-info.json"
        report = {"source_revision": SOURCE, "architecture": arch, "checks": "passed",
                  "gui_executed": False, "archive_sha256": hashlib.sha256(archive.read_bytes()).hexdigest(),
                  "relocated_space_path": True, "unrelated_cwd": True, "isolated_home_instances": 2,
                  "packaged_file_sha256": {}}

        def write_metadata(checks):
            # Only the nested report attests to the completed checks.
            metadata.write_text(json.dumps({"source_revision": SOURCE, "architecture": arch,
                                            "native_packaged_checks": checks}))

        write_metadata(report)
        with self.subTest(case="exact ZIP and valid producer report"):
            smoke.verify(target, archive, SOURCE, metadata)

        for field, value in (("architecture", "x86_64"), ("source_revision", "3" * 40),
                             ("checks", "failed"), ("gui_executed", True), ("gui_executed", 0)):
            with self.subTest(field=field, value=value):
                write_metadata(dict(report, **{field: value}))
                with self.assertRaises(ValueError):
                    smoke.verify(target, archive, SOURCE, metadata)

        with self.subTest(case="missing gui_executed"):
            write_metadata({key: value for key, value in report.items() if key != "gui_executed"})
            with self.assertRaises(ValueError):
                smoke.verify(target, archive, SOURCE, metadata)

        for field, value in (("architecture", "x86_64"), ("source_revision", "3" * 40),
                             ("native_packaged_checks", None), ("native_packaged_checks", [])):
            with self.subTest(outer_field=field, value=value):
                record = {"source_revision": SOURCE, "architecture": arch, "native_packaged_checks": report}
                metadata.write_text(json.dumps(dict(record, **{field: value})))
                with self.assertRaises(ValueError):
                    smoke.verify(target, archive, SOURCE, metadata)

        with self.subTest(case="same ZIP name with changed bytes"):
            write_metadata(report)
            with zipfile.ZipFile(archive, "a") as bundle:
                bundle.writestr("changed.txt", "added after checks passed")
            with self.assertRaises(ValueError):
                smoke.verify(target, archive, SOURCE, metadata)

    def test_intel_gate_uses_intel_report_and_zip(self):
        arch = "x86_64"
        target = f"macos-{arch}"
        archive = self.root / smoke.TARGETS[target]
        archive.write_bytes(b"fixture ZIP bytes")
        metadata = self.root / "build-info-x86_64.json"
        identity = {"source_revision": SOURCE, "architecture": arch}
        report = dict(identity, checks="passed", gui_executed=False,
                      archive_sha256=hashlib.sha256(archive.read_bytes()).hexdigest())
        metadata.write_text(json.dumps(dict(identity, native_packaged_checks=report)))
        smoke.verify(target, archive, SOURCE, metadata)
        metadata.write_text(json.dumps(dict(identity, native_packaged_checks=dict(report, architecture="arm64"))))
        with self.assertRaisesRegex(ValueError, "architecture or source revision mismatch"):
            smoke.verify(target, archive, SOURCE, metadata)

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
                    journey = smoke.Journey(output, lambda _path: None, None, None)

                    def check_menu(app):
                        if program.startswith("exit"):
                            app.wait(timeout=3)
                        # Exercise the real frame classifier against a blank client,
                        # independently of Xvfb or a particular target architecture.
                        with mock.patch("nightly_local_play.load_rgb",
                                        return_value=bytes(X11_CANVAS.width * X11_CANVAS.height * 3)):
                            journey.wait_frame(app, "main-menu", lambda frame: journey.roster(frame, 0), seconds=.3)

                    smoke.run_app(exe, exe.parent, output, env, check_menu)

                with mock.patch.object(smoke.platform, "machine", return_value="aarch64"), \
                        mock.patch.object(smoke, "install_arm", side_effect=install_fixture), \
                        mock.patch.object(smoke, "arm_journey", side_effect=fail_before_round), \
                        self.assertRaisesRegex(ValueError, failure):
                    smoke.smoke(target, archive, SOURCE, evidence)
                self.assertTrue((evidence / "identity.json").is_file())
                self.assertFalse((evidence / "passed.json").exists())


if __name__ == "__main__":
    unittest.main()
