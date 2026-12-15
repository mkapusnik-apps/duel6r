#!/usr/bin/env python3
"""Check the Sanity and Nightly checkpoint boundaries without dispatching CI."""

import hashlib
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

import yaml


ROOT = Path(__file__).resolve().parents[1]
WORKFLOWS = ROOT / ".github" / "workflows"
CAPTURED_SHA = "${{ needs.source.outputs.source_sha }}"
MACOS_TOOL_STEPS = {"Install native build tools", "Verify preinstalled Intel build tools"}


def load_workflow(name):
    with (WORKFLOWS / f"{name}.yml").open(encoding="utf-8") as workflow:
        return yaml.load(workflow, Loader=yaml.BaseLoader)


def load_jobs(name):
    return load_workflow(name)["jobs"]


def prerequisites(jobs, job):
    pending = [job]
    required = set()
    while pending:
        needs = jobs[pending.pop()].get("needs", [])
        if isinstance(needs, str):
            needs = [needs]
        pending.extend(set(needs) - required)
        required.update(needs)
    return required


class WorkflowCheckpointTests(unittest.TestCase):
    def test_sanity_runs_only_linux_checks_before_tagging(self):
        jobs = load_jobs("develop")
        self.assertEqual(prerequisites(jobs, "tag"), {"sanity", "lint"})
        self.assertEqual(set(jobs), {"sanity", "lint", "tag"})

    def test_sanity_tag_does_not_wait_for_tool_publication(self):
        tag = load_jobs("develop")["tag"]
        for step in tag["steps"]:
            self.assertNotIn("resolve-tool-image.sh", step.get("run", ""))

    def test_sanity_runs_each_linux_selector_main_menu_and_debug(self):
        jobs = load_jobs("develop")
        sanity, lint = jobs["sanity"], jobs["lint"]
        matrix = sanity["strategy"]
        self.assertEqual(matrix["fail-fast"], "false")
        self.assertCountEqual([row["group"] for row in matrix["matrix"]["include"]],
                              ["unit", "common", "network"])
        ctest = next(step for step in sanity["steps"] if "CTEST_LABEL_REGEX" in step.get("run", ""))
        for value in ("bash docker/run-with-daemon-workspace.sh", "-e BUILD_TESTING=ON",
                      "-e RUN_TESTS=ON", "-e CTEST_LABEL_REGEX='^sanity-${{ matrix.group }}$'",
                      "${{ steps.tools.outputs.image }}"):
            self.assertIn(value, ctest["run"])
        menu = next(step for step in sanity["steps"] if "/workspace/docker/main-menu-smoke.sh" in step.get("run", ""))
        self.assertEqual(menu["if"], "matrix.group == 'unit'")
        self.assertIn("bash docker/run-with-daemon-workspace.sh", menu["run"])
        self.assertIn("${{ steps.tools.outputs.image }} /workspace/docker/main-menu-smoke.sh", menu["run"])
        debug = next(step for step in lint["steps"] if "-e BUILD_TYPE=Debug" in step.get("run", ""))
        self.assertIn("bash docker/run-with-daemon-workspace.sh", debug["run"])
        self.assertIn("${{ steps.tools.outputs.image }}", debug["run"])
        for step in (ctest, debug):
            self.assertNotIn("if", step)
        for item in (sanity, lint, ctest, menu, debug):
            self.assertNotIn("continue-on-error", item)

    def test_nightly_requires_native_acceptance_at_the_captured_source(self):
        jobs = load_jobs("develop-nightly")
        for platform, reusable in (
            ("Windows transport", None),
            ("full Linux ARM64", "./.github/workflows/arm64.yml"),
            ("macOS", "./.github/workflows/macos-build.yml"),
        ):
            with self.subTest(platform=platform):
                matches = [
                    job_id
                    for job_id, job in jobs.items()
                    if (
                        job.get("uses") == reusable if reusable else
                        any("run-windows-native-transport.ps1" in step.get("run", "")
                            for step in job.get("steps", []))
                    )
                ]
                self.assertEqual(len(matches), 1, f"Nightly must run {platform} acceptance")
                job_id = matches[0]
                job = jobs[job_id]
                if reusable is None:
                    checkouts = [
                        step for step in job["steps"]
                        if step.get("uses", "").startswith("actions/checkout@")
                    ]
                    self.assertTrue(checkouts, "Native Windows must check out the captured source")
                    self.assertEqual(checkouts[0].get("with", {}).get("ref"), CAPTURED_SHA)
                else:
                    self.assertEqual(job["with"]["source_sha"], CAPTURED_SHA)
                for downstream in ("verify-assets", "release", "directory"):
                    self.assertIn(job_id, prerequisites(jobs, downstream))

    def test_shared_archive_gate_does_not_depend_on_the_separate_arm_candidate(self):
        jobs = load_jobs("develop-nightly")
        self.assertIn("windows-smoke", prerequisites(jobs, "verify-assets"))
        self.assertIn("arm64-candidate", jobs)
        for downstream in ("release", "directory"):
            required = prerequisites(jobs, downstream)
            self.assertIn("verify-assets", required)
            self.assertNotIn("arm64-candidate", required)

    def test_required_jobs_cannot_bypass_a_failure_cancellation_or_skip(self):
        jobs = load_jobs("develop-nightly")
        for job_id in (*prerequisites(jobs, "verify-assets"), "verify-assets"):
            with self.subTest(job=job_id):
                self.assertNotIn("if", jobs[job_id])
                self.assertNotIn("continue-on-error", jobs[job_id])
        guard = "${{ !inputs.verify_only && github.ref == 'refs/tags/sanity' }}"
        for job_id in ("release", "directory"):
            self.assertEqual(jobs[job_id]["if"], guard)

    def test_nested_native_checks_are_not_soft_skipped(self):
        evidence = {
            "Upload ARM smoke observations": "always()",
            "Upload failed CTest diagnostics": "failure()",
            "Collect bounded macOS phase logs": "failure()",
            "Upload macOS failure diagnostics": "failure()",
        }
        for workflow in ("arm64", "macos-build"):
            for job_id, job in load_jobs(workflow).items():
                with self.subTest(workflow=workflow, job=job_id):
                    self.assertNotIn("if", job)
                    self.assertNotIn("continue-on-error", job)
                    for step in job["steps"]:
                        name = step.get("name")
                        # The complementary tool-setup guards are tested against both routes below.
                        if (workflow, job_id) != ("macos-build", "build") or name not in MACOS_TOOL_STEPS:
                            self.assertEqual(step.get("if"), evidence.get(name), step)
                        self.assertNotIn("continue-on-error", step)

    def test_release_downloads_only_the_verified_handoff(self):
        release = load_jobs("develop-nightly")["release"]
        downloads = [step["with"] for step in release["steps"]
                     if step.get("uses", "").startswith("actions/download-artifact@")]
        self.assertEqual(len(downloads), 1)
        self.assertEqual(downloads[0]["artifact-ids"], "${{ needs.verify-assets.outputs.archive_id }}")
        self.assertEqual(downloads[0]["digest-mismatch"], "error")
        assets = next(step["with"]["files"] for step in release["steps"] if "files" in step.get("with", {}))
        self.assertEqual(set(assets.split()), {
            "release-assets/duel6r-nightly.zip",
            "release-assets/macos/duel6r-macos-arm64.zip",
            "release-assets/macos/duel6r-macos-x86_64.zip",
        })

    def test_nightly_verification_jobs_only_have_read_permissions(self):
        for workflow in ("develop-nightly", "arm64", "macos-build"):
            config = load_workflow(workflow)
            for job_id, job in config["jobs"].items():
                if workflow == "develop-nightly" and job_id in ("release", "directory"):
                    continue
                with self.subTest(workflow=workflow, job=job_id):
                    permissions = job.get("permissions", config["permissions"])
                    self.assertTrue(permissions)
                    self.assertTrue(all(value == "read" for value in permissions.values()))
                    # Check nested steps too: the verifying jobs must not request secrets.
                    self.assertNotIn("secrets.", str(job))
                    self.assertNotIn("google-github-actions/auth@", str(job))

    def test_nightly_capture_requires_the_exact_pin_or_a_normal_sanity_dispatch(self):
        capture = next(step["run"] for step in load_jobs("develop-nightly")["source"]["steps"]
                       if step.get("id") == "capture")
        sha, different_sha = "a" * 40, "b" * 40
        branch, sanity = "refs/heads/candidate", "refs/tags/sanity"
        cases = (
            ("verify with exact branch pin", "true", sha, branch, sha, sha, True),
            ("no pin", "true", "", branch, sha, sha, False),
            ("abbreviated pin", "true", sha[:7], branch, sha[:7], sha[:7], False),
            ("source moved", "true", sha, branch, different_sha, sha, False),
            ("workflow moved", "true", sha, branch, sha, different_sha, False),
            ("verify on tag", "true", sha, sanity, sha, sha, False),
            ("publish from sanity", "false", "", sanity, sha, sha, True),
            ("publish with candidate", "false", sha, sanity, sha, sha, False),
            ("publish from branch", "false", "", branch, sha, sha, False),
        )
        with tempfile.TemporaryDirectory() as tmp:
            output = Path(tmp) / "output"
            for label, verify, candidate, ref, source, workflow, accepted in cases:
                with self.subTest(case=label):
                    output.write_text("", encoding="utf-8")
                    env = dict(os.environ, VERIFY_ONLY=verify, CANDIDATE_SHA=candidate,
                               GITHUB_REF=ref, GITHUB_SHA=source, GITHUB_WORKFLOW_SHA=workflow,
                               GITHUB_OUTPUT=str(output))
                    result = subprocess.run(["bash", "-e", "-o", "pipefail", "-c", capture],
                                            env=env, capture_output=True, text=True, timeout=5)
                    self.assertEqual(result.returncode == 0, accepted, result.stdout + result.stderr)
                    self.assertEqual(output.read_text(encoding="utf-8"),
                                     f"source_sha={sha}\n" if accepted else "")

    def test_tool_consumers_allow_exact_read_only_resolution_in_both_modes(self):
        nightly = load_jobs("develop-nightly")
        arm = load_jobs("arm64")
        for job, tools in (
            (nightly["build"], (("build", "Dockerfile"), ("build-w64", "Dockerfile.windows-cross"))),
            (nightly["native-windows-transport"],
             (("build-windows-transport", "Dockerfile.windows-native-transport"),)),
            (nightly["arm64-candidate"], (("build-arm64", "Dockerfile"),)),
            (arm["x86-client"], (("build", "Dockerfile"),)),
            (arm["arm64"], (("build-arm64", "Dockerfile"),)),
        ):
            with self.subTest(job=job["name"]):
                auth = next(step for step in job["steps"] if step.get("with", {}).get("registry") == "ghcr.io")
                self.assertNotIn("if", auth)
                self.assertEqual(auth["with"]["password"], "${{ github.token }}")
                resolutions = [step for step in job["steps"] if "resolve-tool-image.sh" in step.get("run", "")]
                self.assertEqual(len(resolutions), len(tools))
                for step, (package, recipe) in zip(resolutions, tools):
                    self.assertRegex(step["run"], rf'/{re.escape(package)}"? {re.escape(recipe)} 7200\b')
                    self.assertNotIn("if", step)
                    self.assertGreater(int(step["timeout-minutes"]), 120)
                self.assertGreater(int(job["timeout-minutes"]),
                                   sum(int(step["timeout-minutes"]) for step in resolutions))
                self.assertFalse(any("docker build " in step.get("run", "") for step in job["steps"]))

    def test_reusable_arm_pins_both_producers_and_does_not_share_caller_concurrency(self):
        config = load_workflow("arm64")
        for trigger in ("workflow_dispatch", "workflow_call"):
            self.assertEqual(config["on"][trigger]["inputs"]["source_sha"]["type"], "string")
        self.assertEqual(config["env"]["D6R_SOURCE_REVISION"], "${{ inputs.source_sha || github.sha }}")
        for job in config["jobs"].values():
            checkout = next(step for step in job["steps"] if step.get("uses", "").startswith("actions/checkout@"))
            self.assertEqual(checkout["with"]["ref"], "${{ env.D6R_SOURCE_REVISION }}")
            self.assertEqual(job["steps"][job["steps"].index(checkout) + 1]["run"],
                             'test "$(git rev-parse HEAD)" = "$D6R_SOURCE_REVISION"')
        self.assertTrue(config["concurrency"]["group"].startswith("arm64-acceptance-"))
        self.assertNotEqual(config["concurrency"]["group"],
                            load_workflow("develop-nightly")["concurrency"]["group"])

    def test_arm_upload_names_are_immutable_across_full_retries(self):
        jobs = load_jobs("arm64")
        uploads = [step["with"] for job in jobs.values() for step in job["steps"]
                   if step.get("uses", "").startswith("actions/upload-artifact@")]
        self.assertEqual(len(uploads), 4)  # x86 handoff, ARM tarball, smoke and CTest diagnostics
        sha = "a" * 40  # same pinned source and run, even when both jobs are retried
        names = set()
        for attempt in ("1", "2"):
            for upload in uploads:
                self.assertNotIn("overwrite", upload)
                name = (upload["name"].replace("${{ env.D6R_SOURCE_REVISION }}", sha)
                        .replace("${{ github.run_attempt }}", attempt))
                self.assertTrue(name.endswith(f"-attempt-{attempt}"), name)
                self.assertNotIn("${{", name)
                self.assertNotIn(name, names)
                names.add(name)

    def test_arm_retry_uses_the_producer_id_not_the_consumers_attempt(self):
        jobs = load_jobs("arm64")
        producer, consumer = jobs["x86-client"], jobs["arm64"]
        self.assertEqual(consumer["needs"], ["x86-client"])
        upload = next(step for step in producer["steps"] if step.get("uses", "").startswith("actions/upload-artifact@"))
        self.assertEqual(producer["outputs"]["client_artifact_id"],
                         "${{ steps." + upload["id"] + ".outputs.artifact-id }}")
        guard = next(step for step in consumer["steps"] if "CLIENT_ARTIFACT_ID" in step.get("env", {}))
        download = next(step for step in consumer["steps"] if step.get("uses", "").startswith("actions/download-artifact@"))
        self.assertLess(consumer["steps"].index(guard), consumer["steps"].index(download))
        artifact_id_input = "${{ needs.x86-client.outputs.client_artifact_id }}"
        self.assertEqual(guard["env"]["CLIENT_ARTIFACT_ID"], artifact_id_input)
        self.assertEqual(download["with"], {"artifact-ids": artifact_id_input, "digest-mismatch": "error",
                                           "path": "x86-client"})
        # Model only the dependency output; the runner's ID check is the real workflow shell step.
        for case, attempt, producer_id, accepted in (
            ("full rerun, new producer", "2", "202", True),
            ("ARM-only rerun, attempt 1 producer retained", "2", "101", True),
            ("producer output absent", "2", "", False),
            ("producer did not supply a single ID", "2", "101,202", False),
        ):
            with self.subTest(case=case):
                result = subprocess.run(
                    ["bash", "-e", "-o", "pipefail", "-c", guard["run"]],
                    env=dict(os.environ, GITHUB_RUN_ATTEMPT=attempt, CLIENT_ARTIFACT_ID=producer_id),
                    capture_output=True, text=True, timeout=5,
                )
                self.assertEqual(result.returncode == 0, accepted, result.stdout + result.stderr)
                if not accepted:
                    self.assertIn("Missing or invalid x86 client transport artifact ID.", result.stdout)

    def test_nightly_uses_fixed_native_macos_hosts(self):
        nightly_inputs = load_workflow("develop-nightly")["on"]["workflow_dispatch"]["inputs"]
        self.assertEqual(set(nightly_inputs), {"verify_only", "candidate_sha"})
        config = load_workflow("macos-build")
        self.assertEqual(set(config["on"]["workflow_call"]["inputs"]),
                         {"source_sha", "retention_days", "directory_default_url"})
        job = config["jobs"]["build"]
        self.assertEqual(job["runs-on"], "${{ matrix.runner }}")
        self.assertEqual({row["arch"]: row["runner"] for row in job["strategy"]["matrix"]["include"]},
                         {"arm64": "macos-26", "x86_64": "macos-15-intel"})

    def test_intel_macos_checks_preinstalled_build_tools_without_homebrew(self):
        steps = load_jobs("macos-build")["build"]["steps"]
        setup = [step for step in steps if step.get("name") in MACOS_TOOL_STEPS]
        intel_guard = "matrix.arch == 'x86_64'"
        intel_steps = [step for step in setup if step.get("if") in (None, intel_guard)]
        self.assertEqual(len(intel_steps), 1, "Intel must run exactly one tool setup step")
        intel = intel_steps[0]

        with tempfile.TemporaryDirectory() as tmp:
            tools = Path(tmp)
            (tools / "bash").symlink_to("/bin/bash")

            def stub(name, body):
                tool = tools / name
                tool.write_text(f"#!/bin/bash\nset -eu\n{body}\n", encoding="utf-8")
                tool.chmod(0o755)

            def version(name, output):
                stub(name, f"""[[ "$*" == "--version" ]]\nprintf '%s\\n' '{output}'""")

            def verify():
                result = subprocess.run(
                    ["/bin/bash", "-e", "-o", "pipefail", "-c", intel["run"]],
                    cwd=ROOT, env=dict(os.environ, PATH=tmp), capture_output=True, text=True, timeout=5,
                )
                return result.returncode, result.stdout + result.stderr

            versions = {"cmake": "cmake version 3.24.0", "ctest": "ctest version 3.24.0",
                        "ninja": "1.12.1", "pkg-config": "2.3.0"}
            stub("brew", "echo 'Intel tool setup invoked Homebrew' >&2; exit 91")
            for name, output in versions.items():
                version(name, output)
            status, log = verify()
            self.assertEqual(status, 0, log)
            for name, output in versions.items():
                self.assertIn(str(tools / name), log)
                self.assertIn(output.rsplit(" ", 1)[-1], log)

            for name in ("cmake", "ctest"):
                with self.subTest(outdated=name):
                    version(name, f"{name} version 3.23.9")
                    status, log = verify()
                    self.assertNotEqual(status, 0, log)
                    self.assertIn(name, log.lower())
                    self.assertIn("3.24", log)
                    version(name, versions[name])

            version("ctest", "ctest version 3.24.1")
            status, log = verify()
            self.assertNotEqual(status, 0, log)
            self.assertRegex(log.lower(), r"ctest.*match.*cmake")
            for name in ("cmake", "ctest"):
                version(name, f"{name} version 4.4.3\n\nCMake suite maintained by Kitware.")
            status, log = verify()
            self.assertEqual(status, 0, log)

            stub("ninja", "exit 42")
            status, log = verify()
            self.assertNotEqual(status, 0, log)
            self.assertIn("ninja --version", log)
            version("ninja", versions["ninja"])

            version("pkg-config", "")
            status, log = verify()
            self.assertNotEqual(status, 0, log)
            self.assertIn("pkg-config version", log)

            (tools / "pkg-config").unlink()
            status, log = verify()
            self.assertNotEqual(status, 0, log)
            self.assertIn("pkg-config", log.lower())
            self.assertRegex(log.lower(), r"missing|not found")

        self.assertEqual(intel.get("if"), intel_guard)
        arm_steps = [step for step in setup if step.get("if") in (None, "matrix.arch == 'arm64'")]
        self.assertEqual([(step.get("if"), step["run"]) for step in arm_steps],
                         [("matrix.arch == 'arm64'", "brew install cmake ninja pkg-config")])

    def test_resolver_only_waits_for_missing_exact_manifest_and_pins_the_digest(self):
        tree = f"100644 blob {'a' * 40}\tDockerfile"
        tag = "tool-" + hashlib.sha256(f"{tree}\n".encode()).hexdigest()
        image, digest = "ghcr.io/example/project/build", "sha256:" + "b" * 64
        with tempfile.TemporaryDirectory() as tmp:
            tools = Path(tmp)
            stubs = {
                "git": """[[ "$*" == "ls-tree -r HEAD -- Dockerfile .dockerignore docker/mbedtls docker/tool-image-version.sh" ]]
                          printf '%s\\n' "$MOCK_TREE" """,
                "docker": """[[ "$*" == "manifest inspect --verbose $MOCK_IMAGE:$MOCK_TAG" ]]
                             printf '%s\\n' "$*" >> "$MOCK_LOG"
                             if [[ "$MOCK_CASE" == denied ]]; then echo 'denied: access forbidden' >&2; exit 1; fi
                             if [[ "$MOCK_CASE" == missing || ! -f "$MOCK_WAITED" ]]; then
                               echo 'manifest unknown' >&2; exit 1
                             fi
                             printf '{"Descriptor":{"digest":"%s"}}\\n' "$MOCK_DIGEST" """,
                "sleep": """[[ "$1" == 30 && ! -e "$MOCK_WAITED" ]]
                            touch "$MOCK_WAITED" """,
            }
            for name, body in stubs.items():
                stub = tools / name
                stub.write_text("#!/usr/bin/env bash\nset -eu\n" + body + "\n", encoding="utf-8")
                stub.chmod(0o755)
            log, waited = tools / "requests", tools / "waited"
            for case, wait, attempts, error in (
                ("missing", "0", 1, "is not published"),
                ("denied", "7200", 1, "access forbidden"),
                ("delayed", "7200", 2, None),
            ):
                with self.subTest(case=case):
                    log.write_text("", encoding="utf-8")
                    env = dict(os.environ, PATH=f"{tools}:{os.environ['PATH']}", MOCK_TREE=tree,
                               MOCK_IMAGE=image, MOCK_TAG=tag, MOCK_DIGEST=digest, MOCK_CASE=case,
                               MOCK_LOG=str(log), MOCK_WAITED=str(waited))
                    result = subprocess.run(["bash", "docker/resolve-tool-image.sh", image, "Dockerfile", wait],
                                            cwd=ROOT, env=env, capture_output=True, text=True, timeout=5)
                    self.assertEqual(result.returncode == 0, error is None, result.stderr)
                    self.assertEqual(log.read_text(encoding="utf-8").splitlines(),
                                     [f"manifest inspect --verbose {image}:{tag}"] * attempts)
                    self.assertEqual(waited.exists(), attempts > 1)
                    self.assertEqual(result.stdout, f"image={image}@{digest}\n" if error is None else "")
                    if error:
                        self.assertIn(error, result.stderr)


if __name__ == "__main__":
    unittest.main()
