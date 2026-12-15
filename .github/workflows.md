# Workflow Overview

GitHub Actions separates pull-request validation, validation of `develop`, nightly publication, release packaging, and storage cleanup. The [workflow files](workflows/) are the source of truth for triggers, job dependencies, permissions, and implementation details.

## Workflows

| Workflow | Trigger | Purpose and main elements |
| --- | --- | --- |
| [Feature - Sanity check](workflows/branch.yml) | Pull requests targeting `develop` | Validates the pull-request head with a Linux Docker build and automated tests, and containerized directory backend tests against the Firestore emulator. `Feature Ready` depends only on the Linux job. |
| [macOS - Native builds](workflows/macos-build.yml) | Reusable workflow call | Builds, tests, and packages separate experimental Apple Silicon and Intel x86_64 applications at the requested source SHA. Used by develop validation and nightly publication. |
| [Linux ARM64 - Pi 5 candidate](workflows/arm64.yml) | Reusable call from Develop - Sanity, or manual dispatch | Native ARM64 Docker compilation, hardware-AES known-answer and existing CTests using the default `gl1` renderer. A companion x86 Docker build supplies the client and resolver for cross-architecture verification. Uploads a separate architecture-labelled ARM candidate. Software-rendered CI does not certify Pi 5 V3D, peripherals, performance or independent crypto review. |
| [Develop - Build Container Image](workflows/develop-build-image.yml) | Tool-input changes on `develop`, or manual dispatch from `develop` | Independently publishes Linux amd64, Linux ARM64, Windows cross, and native Windows transport tool images. Existing immutable versions are reused. Each package has a `latest` convenience alias. |
| [Develop - Sanity](workflows/develop.yml) | Push to `develop` | Uses prebuilt tool images and runs independent Unit/basic, Common/local-game, and Network/server-client Linux jobs. Unit/basic includes the full-runtime main-menu smoke. A Debug compilation supplies the lint-equivalent check. Platform jobs retain native Windows transport CTests, the experimental macOS build/tests/package, and the ARM64 candidate workflow. All checks and matching tool-image availability must pass to advance `sanity` and enable the nightly scheduler. |
| [Develop - Nightly Scheduler](workflows/develop-nightly-scheduler.yml) | Every four hours while enabled, or manual dispatch | Requests a nightly build from `sanity` and disables itself until a later successful develop validation enables it again. |
| [Develop - Nightly](workflows/develop-nightly.yml) | Publication dispatch from `sanity`; verification-only dispatch from a pinned branch | Builds all packages from one captured commit. A read-only job verifies the shared ZIPs against the Wine smoke result and both native macOS non-GUI package reports before any release. The separate Linux ARM64 candidate is uploaded only after its own native smoke and does not gate shared publication or staging deployment. |
| [Directory - Production promotion](workflows/directory-production.yml) | Push to `master` | Deploys the last successfully verified staging directory image by digest, without rebuilding it. Does not change game packaging. |
| [Release Artifact](workflows/master-release.yml) | Push to `master` or manual dispatch | Builds and packages a combined Linux and Windows runtime artifact using the release source's immutable tool versions. GitHub release assets and the Linux amd64 dedicated game server image publish only on a tag-based invocation. |
| [Storage Cleanup](workflows/storage-cleanup.yml) | Weekly schedule or manual dispatch | Retains current GHCR build images and removes eligible old versions. Manual runs can also remove exact-name legacy Actions artifacts. |

## Pipeline concept

- Pull-request checks validate proposed changes with Linux/Docker only. Automatic Windows, macOS, and ARM64 verification runs after integration into `develop`, not as a pre-review or pre-merge gate.
- Develop validation establishes the `sanity` checkpoint. Publishing nightly uses that exact source revision and its build images, rather than whichever commit is newest when packaging runs. A nonpublishing verification can instead use an explicitly pinned branch commit.
- The scheduler separates successful validation from publication. The `nightly` tag and release represent the latest published nightly bundle, not a history of nightly releases. Replacement is non-transactional, so publication can temporarily leave the release unavailable.
- The `master` release-artifact path is separate from nightly publication. It produces a downloadable workflow artifact; a branch push does not itself publish a GitHub release.
- Directory deployment is separate from game hosting. Nightly staging and master promotion use one deployment queue and separate database/runtime identities. See [directory deployment operations](../docs/directory-cloud-run.md).
- Distribution builds select the directory through `D6R_DIRECTORY_DEFAULT_URL`. Nightly uses `https://staging.duel.netusite.cz` on Linux (including the separate ARM64 candidate), Windows, and macOS. The existing Linux/Windows release workflow uses `https://duel.netusite.cz`, including manual release runs. There is no macOS caller in that release workflow. Channel selection is independent of build optimization. Other builds have no compiled default. Candidate directory checks use `run.app`; serving checks use the corresponding custom domain before staging eligibility or production success.

## Basic elements and workspace context

- **Containerized execution:** Linux builds and Windows cross-compilation use Docker build environments. Native Windows transport checks exercise the Windows implementation in a native Windows container.
- **Runners and images:** Self-hosted runners handle pull-request Linux validation, develop Linux checks, and nightly Linux/Windows packaging. GitHub-hosted runners support image publication, native Windows checks, Apple Silicon and Intel macOS builds, ARM64 checks, scheduling, tagging, release-artifact builds, and storage cleanup. GHCR stores the reusable build images.
- **Artifacts and diagnostics:** Validation diagnostics, smoke evidence, and master transport artifacts are retained for seven days; nightly transport remains at one day. Global CTest logs are always preserved after a test failure. Per-test logs and screenshots are collected only for mapped failed tests, and graphical harnesses explicitly record their full-frame screenshot provenance. Only those recorded PNGs are retained, so comparison crops, normalized images, row/control extracts, and other generated derivatives are excluded regardless of filename.
- **Self-hosted Docker workspace contract:** The runner checkout and Docker daemon can occupy different filesystem namespaces, so the checkout path is not assumed to exist on the daemon host. The [workspace helper](../docker/run-with-daemon-workspace.sh) transfers source and build output through the Docker API. This relies on Docker daemon access and storage for the transferred workspace and output; a shared host path is not required.
- **Directory backend:** The Linux pull-request job builds the [verification container](../services/directory/README.md) from a Docker build context, without a checkout bind mount. Firebase CLI runs the application tests against the local Firestore emulator with a demo project and no cloud credentials. No deployment runs in this workflow.
- **Native dependencies:** Pull-request Linux validation builds its tool image from the checkout. Linux, MinGW and native MSVC use the same [pinned private Mbed TLS configuration](../docker/mbedtls/README.md) for both hosting kinds. The native Windows container builds its static dependency after mounted MSVC setup; the existing native CTests remain required by Develop - Sanity. Directory HTTPS uses separate libcurl builds and retains their crypto dependencies. Windows bundle packaging follows transitive DLL imports and retains the required dependency notices. Mbed TLS is static and its license is included in both bundles.
- **Native Windows channel checks:** The disposable container runs ordinary native CTests without gameplay certificate provisioning, trust-store changes or a certificate-test opt-in. No host trust store or user profile is mounted. Compiler and SDK mounts remain read-only. Automated transport checks do not prove graphical dedicated-session behavior.

## Tool image publication and selection

| GHCR package under `ghcr.io/mkapusnik-apps/duel6r/` | Tool recipe | Consumers |
| --- | --- | --- |
| `build` | `Dockerfile`, native amd64 | Linux sanity and Debug builds, ARM interoperability x86 helper, nightly, release |
| `build-arm64` | `Dockerfile`, native ARM64 | ARM candidate build and verification |
| `build-w64` | `Dockerfile.windows-cross` | Windows cross-compilation for nightly and release |
| `build-windows-transport` | `Dockerfile.windows-native-transport` | Windows transport verification with mounted host MSVC and SDK |

- Publication is separate from sanity. Each package publishes independently. A failure in one package does not cancel another. Only `develop`, while it is the default branch, can publish. Dispatches from other refs do not publish or move aliases.
- [Version selection](../docker/tool-image-version.sh) produces `tool-<64 lowercase hex characters>`. It hashes the committed Git tree records for the selected Dockerfile, `.dockerignore`, `docker/mbedtls/`, and the version helper itself. Run it from the repository root. A shallow checkout is sufficient. Working-tree edits are not included until committed. Linux amd64 and ARM64 use the same input version in separate packages.
- Changes to these inputs trigger publication. Each job builds only if its version is absent. Writers to the same package are serialized to prevent version replacement. There are no application commits, build timestamps, or moving dependency branches in the version selector. The Windows cross recipe pins vcpkg to commit `9e593bb18ea69cc5095e012465dcd675a822ed0d` (release `2026.07.29`).
- A new version uses a fresh base pull and an uncached tool build. To refresh OS packages or a base image without another recipe change, increment the `Toolchain refresh revision` comment in the affected Dockerfile. Merge that change to `develop`. Manual dispatch does not rebuild an existing version. Do not overwrite or delete immutable tags to force a refresh.
- Build, packaging, smoke, and MinGW toolchain scripts run from the source checkout. Changes to those scripts do not require image publication. The Docker entrypoints require the checkout at `/workspace` or `C:\workspace`. Pull-request Linux checks continue to build an unpublished local tool image, so proposed tool changes and current checkout scripts are both checked.
- [Image resolution](../docker/resolve-tool-image.sh) reads the checked-out source's version, resolves the single-platform registry manifest to a digest, and supplies `image@sha256:...` to Docker. Sanity and ARM jobs wait up to two hours for a missing version. They fail at the deadline, or on other registry errors. They never substitute `latest` or rebuild a tool image. Sanity also requires the matching Windows cross image before advancing its tag.
- Nightly checks out the captured `sanity` commit before selecting tools. Release uses its own checked-out source. Both fail immediately if a required version is absent. Later publication cannot change their tool environment. Native Windows compiler and SDK versions remain supplied by the runner host and recorded by the existing helper; they are not frozen inside the tool image.
- `latest` is for interactive convenience only. CI consumers do not use it. Operate manual publication sequentially on current `develop`; do not rerun old publication jobs to move aliases backward. After a partial failure, inspect the package and workflow logs before rerunning. A rerun reuses versions already published and can complete the alias update.

### Initial bootstrap

1. Merge the lifecycle configuration to default `develop`. The new tool-input files trigger publication. Alternatively, dispatch `Develop - Build Container Image` from `develop` after the merge. No branch may bootstrap production aliases before integration.
2. Allow all four packages to publish. The workflow token needs package write access. New packages must allow this repository's workflows to read and administer them. Keep the existing native Windows Docker runner and read-only host-tool mounts.
3. Sanity can wait for publication. If publication exceeds the wait or fails, correct the failure, complete publication, and rerun sanity for the same source. Do not advance `sanity` manually or substitute an older image.
4. Use nightly only after a successful new sanity checkpoint. Older source refs continue to use their checked-in legacy workflows. Keep their protected legacy images during the transition. A release source with this lifecycle must have its tool inputs published from `develop` before release packaging.
5. Run storage cleanup in dry-run mode after all four packages exist and package Admin access is confirmed. Missing packages or denied inventory access stop cleanup. No automatic deletion of immutable tool versions is permitted.

## Develop sanity test groups

Each registered CTest has exactly one primary label from this table. Keep existing descriptive labels, timeouts, serial execution settings, and platform conditions.

| Group | Primary CTest label | Scope |
| --- | --- | --- |
| Unit / basic | `sanity-unit` | General helpers, resource checks, basic menu controls, and saved configuration/profile checks. The separate main-menu smoke also belongs to this job. It requires the full runtime, resources, Xvfb, and software rendering; it is not a pure unit test. |
| Common / local game | `sanity-common` | Existing offline Local Play checks: session setup, modes, roster/team behavior, rounds, rendering, animation, weapons, and world interactions where automated coverage exists. Includes both model checks and runtime journeys; this group does not certify complete solo-game end-to-end coverage. |
| Network / server-client | `sanity-network` | Host/client setup, transport, security, admission, authoritative state, replication, reconnect, directory interaction, and service/process lifecycle. Hosted-network solo continuation remains in this group, not Common. |

- The Linux jobs use the exact selectors `^sanity-unit$`, `^sanity-common$`, and `^sanity-network$`. Every registered test must be in one primary group, including tests without previous labels. Classify mixed suites by their behavior, not their filename or an existing `network`/`networking` label. Split registration where needed to separate basic settings checks from local-match journeys without dropping cases.
- Configuration checks use the existing `data/config.script` and `data/persons.json` formats. This grouping does not introduce INI support or change persistence rules.
- Each Linux job builds in its own disposable container from the source-selected tool digest. The jobs do not share a mutable build tree. The returned runtime bundle does not contain the CTest build tree, so independent jobs compile separately rather than transfer it. A failed group does not cancel the other matrix jobs.
- `docker/build.sh` accepts an optional `CTEST_LABEL_REGEX` when `RUN_TESTS=ON`. A selected group with no tests fails through CTest. With no selector, callers retain full-suite execution, including pull-request and ARM64 checks. CTest failure diagnostics retain their existing collection rules and have separate group artifact names.
- Platform is an execution overlay, not a fourth primary CTest label. Windows MSVC x64, Linux ARM64, and Apple Silicon and Intel x86_64 macOS retain their existing suites and platform-specific verification. They intentionally overlap the thematic groups. The Debug lint-equivalent build remains separate.
- All three Linux groups, the Debug build, and all platform jobs must pass before the `sanity` tag advances. These are post-integration gates. Pull-request wiring is unchanged. The existing macOS GUI/live cross-OS deferrals and ARM hardware acceptance limits still apply.

### Windows transport runner

- Develop validation temporarily uses the GitHub-hosted `windows-2025` image instead of `self-hosted-windows`. This restores the previous hosted image label without changing the tool image. Linux and macOS runner selections are unchanged.
- The workflow starts the hosted runner's Docker service before using the current `windowsservercore-ltsc2025` tool image. Windows image publication already uses `windows-2025`. Windows cross-compilation and packaging stay in their existing Linux jobs.
- The hosted runner supplies Windows PowerShell, Git for Windows Bash, `jq`, Visual Studio, and the Windows SDK. The [Windows helper](../docker/run-windows-native-transport.ps1) selects and records the installed compiler and SDK, then mounts them read-only. No exact host toolchain version is assumed.
- The two Windows PowerShell steps use `-ExecutionPolicy Bypass` for the step process and its children only. They do not change persistent user or machine policy. Organizational Group Policy takes precedence; if it blocks script execution, stop and ask the policy owner for an approved runner configuration. Do not override it. Both steps retain terminating-error handling. The build/test step also propagates native exit codes.
- Build and all existing native CTests stay inside the disposable Windows container. The build/test step has a 45-minute limit, separate from the existing tool-image publication wait. Checkout's default clean removes old untracked build output before each run. Failed jobs upload available CTest `LastTest.log` and `LastTestsFailed.log` for seven days; the upload does not mask the original failure.
- Native Windows execution remains mandatory after a push to `develop` and before `sanity` advances. Configuration checks do not establish host compatibility or a passing Windows run. This job is not a pre-review or pre-merge gate.

### Linux build capacity and phase logs

`docker/build.sh` accepts `CMAKE_BUILD_PARALLEL_LEVEL` as a positive integer. It limits concurrent build jobs, not container CPU use or CTest concurrency. If the value is unset or empty, the build uses `nproc`. CMake rejects invalid values.

Measure available host capacity and concurrent workloads before selecting a value. Confirm which runners share a host or Docker daemon; runner names do not establish this. Pass the selected value into the build container, for example:

```sh
bash docker/run-with-daemon-workspace.sh \
  -e CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL}" \
  -e BUILD_TESTING=ON -e RUN_TESTS=ON \
  duel6r-build:local
```

The build logs UTC phase starts and ends, elapsed seconds since script start, exit status, selected build jobs, and visible CPUs. Compilation and CTest starts include bounded load and memory snapshots, plus readable cgroup v2 CPU, CPU-set, and memory values. These values describe the visible namespace; they do not establish physical-host identity, exclusive capacity, or all ancestor limits. No environment dump or continuous monitor is collected. Failed phases retain the command's exit status and existing CTest diagnostics.

## Nightly package verification

The Linux ARM64 and Windows Wine journeys check the rendered main menu with no
players selected, select two fixture people through the real roster controls,
enter Local Play, decline the statistics confirmation, and observe the first
live arena and two ranking entries. The ARM64 smoke stops there; Wine also
checks the live F4 ranking toggle. A missing package, unsupported runtime,
failed checkpoint, early exit, or missing or mismatched receipt is not a pass.
These checks do not replace Develop - Sanity or any required or deferred native
acceptance.

- **macOS:** Each architecture uses the existing native build, CTest, packaging,
  and non-GUI packaged checks. `macos/build.sh` packages the app before
  `tests/MacPackagedTests.py` runs checks against a byte-identical relocated app
  copy. Only after those checks pass does the test add `native_packaged_checks`
  to the external `build-info.json` (Apple Silicon) and also to
  `build-info-x86_64.json` (Intel), with the exact ZIP digest. The sealed ZIP is
  not amended. `gui_executed: false` is required; this is not GUI evidence.
  Interactive automation is separate follow-up #250.
- **Linux ARM64:** The native ARM job builds a distinct
  `duel6r-linux-aarch64.tar.gz` at the captured SHA. The smoke validates and
  extracts that tarball in a fresh offline native ARM64 container with private
  Xvfb, software OpenGL, and a disposable runtime and home. It verifies the
  candidate receipt before uploading the tarball and its `.sha256` as workflow
  artifacts only. The tarball is not added to the shared release; this result
  does not establish Pi 5 hardware behavior.
- **Evidence and gates:** Wine and ARM64 retain their available app logs,
  checkpoint frames, package identity, and a receipt only after success. The
  macOS jobs retain their existing package metadata and failure diagnostics.
  In both modes, the read-only **Verify the shared nightly archives and producer
  reports** job downloads the exact combined ZIP supplied to Wine by artifact
  ID and checks its digest. It downloads each macOS ZIP and external metadata
  together, checks source and architecture in both metadata and nested report,
  and requires `checks: passed`, `gui_executed: false`, and the exact ZIP digest.
  Only after all checks pass does it upload the three verified ZIPs for handoff
  by immutable artifact ID. The release job downloads only that ID, with artifact
  digest mismatches treated as errors, before any mutation. ARM64 failure
  blocks only its candidate upload, not the shared release or staging
  deployment.
- **Retries:** The combined ZIP transport and verified handoff are named by
  attempt and selected by ID from their producer jobs, so a failed-jobs retry
  can reuse still-retained outputs from a successful job. Each Mac architecture
  uploads one stable, replaceable artifact in the current run only after its
  native build and checks pass. The gate never selects ZIP and metadata across
  attempts. If required transport artifacts have expired, rerun the producers
  (or start a new dispatch). The non-nightly macOS package artifact names and
  contents are unchanged.

### Native verification without release

An authorized operator can dispatch the reviewed candidate branch without moving
`sanity` or `nightly`. First make the reviewed commit available at the named
branch tip in the repository. Use its **full commit SHA**, not the base commit
of an uncommitted worktree. The existing dispatchable workflow must be
registered on the default branch. For example:

```sh
CANDIDATE_SHA='<full reviewed and published candidate branch commit SHA>'
printf '{"verify_only":true,"candidate_sha":"%s"}\n' "$CANDIDATE_SHA" |
  gh workflow run develop-nightly.yml --repo mkapusnik-apps/duel6r \
    --ref feature/issue-243-linux-only-ci --json
```

Verification requires both the dispatched workflow SHA and source SHA to match
the pin. If the branch moves before dispatch resolves, the source job fails
before checkout/build. Normal publication is still `sanity`-only and does not
accept a candidate SHA. Verification runs on disposable hosted runners and
builds the matching Linux amd64, Linux ARM64, and Windows cross tool images
locally from the pinned checkout's Dockerfiles. It requires runner capacity,
working Docker, space and time for a cold Windows cross tool build, and access
to the recipes' upstream dependencies; it does not require the candidate's
tool images to exist in GHCR. Nothing is pushed to GHCR. The verification job
performs the same real downloads and provenance checks as publication mode.
Release and directory deployment jobs are skipped entirely, so the dry run
uses no contents/package write token, publication PAT, or cloud identity.

If the default Apple Silicon runner (`macos-15`) does not schedule, an operator
can opt in to one checkpoint verification attempt on `macos-26` from
`feature/issue-243-linux-only-ci` only. Set `CANDIDATE_SHA` to the new
reviewed commit at the published branch tip, then run:

```sh
printf '{"verify_only":true,"candidate_sha":"%s","use_macos_26_arm64":true}\n' "$CANDIDATE_SHA" |
  gh workflow run develop-nightly.yml --repo mkapusnik-apps/duel6r \
    --ref feature/issue-243-linux-only-ci --json
```

The opt-in is rejected outside verification mode or on any other branch.
Pinned verification without the opt-in still works on other branches.
The opt-in changes only the Apple Silicon build host, not the deployment
targets (macOS 14 for Apple Silicon and macOS 13 for Intel). Intel remains on
`macos-15-intel`; publication and Develop - Sanity retain their existing runners.
This option does not imply runner availability or trigger an automatic retry.
Equivalent evidence still requires both native macOS package jobs, the Linux
ARM64 and Wine smokes, and the read-only gate to succeed at the same pinned SHA.
Remove this checkpoint-only option in a reviewed follow-up before final
readiness unless retention is formally approved.

Collect the run URL, pinned SHA, outcomes and evidence artifacts for both
native Mac jobs and the native Linux ARM64 job, and confirm the read-only
gate passed while release and deployment were skipped. For the Mac jobs,
retain both ZIPs and their build-info files; report their results as non-GUI only.

For isolated verification without a workflow dispatch, use candidate archives
and the matching source checkout:

```sh
# Check producer outputs; this does not execute the macOS package.
# Use BUILD_INFO=build-info.json for arm64, or build-info-x86_64.json for x86_64.
python3 docker/nightly-native-smoke.py verify "macos-$ARCH" \
  "/path/to/duel6r-macos-$ARCH.zip" "$SOURCE_SHA" "/path/to/$BUILD_INFO"

# On native AArch64 Linux with a local native Docker daemon and matching build image.
bash docker/run-nightly-arm64-smoke.sh "$TOOL_IMAGE" \
  /path/to/duel6r-linux-aarch64.tar.gz "$SOURCE_SHA" /path/to/new-arm-evidence
```

### Windows x64 Wine compatibility smoke

- The smoke downloads the existing combined nightly ZIP built at the captured SHA. It validates and extracts the archive into a fresh installation and runs only the root Windows `duel6r.exe` (x86-64 PE32+) from that installation. It does not rebuild or substitute the application. The source SHA comes from the workflow's build input; the harness records it alongside the ZIP and executable SHA-256 digests.
- The Linux amd64 smoke image is built locally from `docker/nightly-windows-smoke.Dockerfile`, separately from the source-selected cross tool image. Docker copies the ZIP and evidence through its API. The runtime has no network or host mounts, and uses a private Xvfb display, software OpenGL, a fresh `HOME` and Wine prefix, and only the extracted package plus a disposable two-person fixture with no preselected players.
- The bounded journey observes the main menu, selects two people through the Local Play UI, observes the statistics prompt and first playable arena, then presses F4 to hide and restore both live ranking entries before stopping without finishing the round. The job retains phase output, Wine/application/display logs, identity, and full frames (including the last available frame on a failed rendered-state check) for seven days in an artifact named for the run attempt. Bounded cleanup of the attempt's local Wine image is best effort and does not change the job outcome.
- Publication depends on smoke success. The read-only gate hashes its downloaded `duel6r-nightly.zip` and requires it to match the successful smoke's digest. Failure, a missing receipt, or a mismatch blocks publication and its dependent staging deployment.
- This is **compatibility smoke only**, not native Windows acceptance. It does not replace native Windows transport, graphical, audio, controller, or live cross-OS acceptance.

The same ZIP-in/evidence-out contract is available without publishing anything:

```sh
docker build --platform linux/amd64 -f docker/nightly-windows-smoke.Dockerfile -t duel6r-wine:local .
bash docker/run-nightly-windows-smoke.sh duel6r-wine:local /path/to/duel6r-nightly.zip \
  "$SOURCE_SHA" nightly-windows-smoke
```

Supply the full source SHA used to build the combined ZIP, and a new evidence directory. A successful run returns zero and writes `passed-zip-sha256.txt`. A failure returns nonzero and preserves available diagnostics without a successful publication receipt.

## Dedicated service boundary

- The [dedicated contract](../docs/network-play-first-release.md#public-dedicated-pilot) defines Linux x86-64 and Linux ARM64 packaged services. Linux x86-64, Windows x86-64, Linux AArch64/Pi 5 and experimental Apple Silicon macOS 14+ and Intel x86_64 macOS 13 Ventura+ clients use the same encrypted channel for either hosting kind. Dedicated Windows/macOS hosting remains outside scope.
- The existing Linux runtime bundle supplies the server component. The [dedicated Docker recipe](../docker/dedicated/Dockerfile) packages that same executable, helpers, resources and notices without another compilation. Its Ubuntu 24.04 runtime includes the shared binary's presentation libraries, but needs no display/audio devices. The container distribution is Linux amd64 only; separate ARM bundle support does not imply an ARM image.
- `ghcr.io/mkapusnik-apps/duel6r/dedicated-server` is the gameplay runtime package, separate from toolchains and the directory backend. After GitHub release assets succeed, nightly publishes `nightly` and `nightly-<full-source-SHA>` from the captured `sanity` source. A tag-invoked release run publishes `release` and `release-<full-source-SHA>` from its source. Branch pushes alone do not publish a server image; there is no `latest` alias. Source tags can be refreshed on rerun; use a registry digest for an exact image.
- Publication reuses the run's existing Linux artifact. Nightly extracts the bundle root; release extracts its `build/` layout. Package write permission is limited to the publication job. The token needs write access to the new package; an operator must set public visibility if anonymous pulls are required. Run release publication sequentially. After partial failure, inspect release/package state and logs before rerunning; asset and image publication are not atomic. No gameplay deployment, registry retention policy, cloud identity, or new credentials are added. See [Compose and server operations](../docs/dedicated-container.md).
- An external operator supplies the direct gameplay listener and its connectable advertised endpoint under the [trust contract](../docs/network-trust-and-abuse-limits.md#encrypted-invite-only-public-pilot). Both hosting kinds use the common Mbed TLS EC-JPAKE channel and optional Password. No outer gameplay TLS frontend or PROXYv2 handoff is used. Source accounting uses the actual accepted TCP peer, not a peer-supplied source header. Plaintext traffic, legacy-profile retries and automatic unlocked retries remain prohibited.
- An unlocked connection encrypts traffic but does not authenticate the server against an active intermediary. A shared password does not distinguish one password holder from another. Directory HTTPS and its certificate verification are separate and remain required.
- The client uses an operator-supplied gameplay endpoint. Directory domains and compiled directory origins are not gameplay defaults. Repository preparation does not select a provider or domain, provision resources, or authorize billable activation.
- Native CLI and container results do not prove GUI or live cross-OS behavior. The Windows dedicated graphical journey remains required by the product acceptance contract; the macOS manual deferral below does not apply to Windows.

## ARM dedicated interoperability

- The ARM workflow builds both architectures from its source SHA. Its x86 companion job compiles only the existing client fixture and resolver. A tar artifact preserves their executable permissions and dynamic runtime dependencies. No x86 test campaign or shared image publication runs in that job.
- QEMU registers only `amd64`, with privileged preparation limited to the disposable GitHub-hosted ARM runner. The verification container is not privileged. It has no published ports, host trust store, user profile or Docker socket mount.
- Report the result as **native ARM service / QEMU-emulated x86 ELF client**. The production service and readiness probe stay native. The x86 client and its sibling resolver use emulation. Record the source SHA, workflow SHA and executable identities separately in the run logs.
- The existing public-dedicated process fixture runs its `--cross-architecture` selection. It owns direct loopback endpoints, protected passwords, resources and readiness sockets in one isolated container. It checks common-channel admission, controller state, Start, authoritative exchange, End, stale-session rejection and fresh reuse without a certificate relay or PROXY header. No external directory is needed. This is not a cloud deployment or physical Pi acceptance.
- Native ARM CTests must also exercise native ARM-client participation. The emulated x86 companion does not establish native ARM-client behavior or physical Pi GPU, input or audio acceptance.
- Automatic verification still runs after integration and gates `sanity`. Manual candidate verification does not add a branch-protection requirement. The operator must dispatch the authorized checkpoint and compare its run head before accepting evidence.

## Experimental macOS build and nightly

- The [macOS contract](../docs/macos.md) defines Apple Silicon macOS 14+ and Intel x86_64 macOS 13 Ventura+, Release, `gl1`, local play, and the approved Host, direct Join, and Browse IPv4 networking scope. The native execution exception includes automated network verification on each architecture. Linux and Windows keep their existing Docker paths.
- The reusable build uses separate GitHub-hosted native jobs: ARM64 on `macos-15` and Intel x86_64 on `macos-15-intel`. Generic Linux runner selections are unchanged. A failed job does not cancel the other architecture. The application and all bundled dependencies must preserve the target minimum: macOS 14.0 for ARM64 and macOS 13.0 Ventura for Intel. A newer build host does not change that minimum. Changing only the application deployment target is not sufficient.
- On both hosted macOS architectures, CI installs the Homebrew build tools: CMake, Ninja, and pkg-config. CI provisions Python 3.13 with `actions/setup-python@v7` using the host architecture. It passes the action's absolute `python-path` output as `D6R_PYTHON` to preparation and build helpers, prints the version, executable, and machine architecture, and checks the 3.13 version. Helpers use that executable for Python commands and pass it as `Python3_EXECUTABLE` to CMake. CTest lists the registered certificate-fixture and native-trust commands before test execution so the selected interpreter is visible. Direct native builds use the documented Homebrew `python@3.13` executable by default; to select another installed interpreter, export its absolute path as `D6R_PYTHON` before both helper commands. Do not rely on PATH alone to select CMake's interpreter.
- The native runner supplies Xcode and system tools, including make, Perl, patch, and curl. CI runs `D6R_MACOS_ARCH=<architecture> bash macos/prepare-runtime-dependencies.sh`. This [dependency helper](../macos/prepare-runtime-dependencies.sh) first runs the portable `MacPackagingTests.py` checks once, before expensive dependency compilation. It then builds a private runtime prefix from the [pinned source closure](../macos/runtime-sources.json), including multimedia libraries and OpenSSL. It verifies source checksums and notices and uses the target architecture and deployment floor. It does not use Homebrew runtime bottles. OpenSSL installation includes `install_sw` and `install_ssldirs`. The helper checks that the private `ssl/openssl.cnf` exists and is not empty, then runs the shared certificate preflight with the private OpenSSL executable. The preflight uses its own configuration and checks certificate/key readability and PEM/DER equivalence; it does not prove installation completeness or native SecTrust behavior. Each native job has a 90-minute limit for dependency compilation, application verification, and packaging.
- The [native build helper](../macos/build.sh) owns application tests, package checks, and dependency bundling. CI sets `D6R_MACOS_ARCH` to `arm64` or `x86_64` and invokes `D6R_SOURCE_REVISION="$(git rev-parse HEAD)" bash macos/build.sh` after dependency preparation. Package checks must enforce the architecture and its minimum macOS version for every bundled binary. Source-build configuration alone is not runtime compatibility evidence.
- The helper builds static Mbed TLS 3.6.7 from the [common pinned recipe](../docker/mbedtls/CMakeLists.txt) with the private hardware-only AES profile. Directory HTTPS uses a separate private shared libcurl 8.21.0 from [the source-pinned recipe](../macos/build-curl.sh), not the Homebrew libcurl keg. The recipe verifies archive SHA-256 `ad6f2f94934b38e31e48272833c99b891d045b4565fe942a53fbd27bd3910e16`, uses the private source-built OpenSSL, and enables Apple SecTrust and threaded asynchronous DNS without a CA bundle, CA path, or OpenSSL CA fallback. Both private dependency builds use the selected native SDK, target architecture, and its deployment target (14.0 for ARM64; 13.0 for Intel). The helper selects the private curl headers and dylib explicitly and records its configuration and identity in dependency build metadata.
- Keep certificate-chain and hostname verification enabled. Native trust checks must observe actual SecTrust evaluation; an HTTPS success with zero observed native evaluations is not proof of Apple system trust. The package must include the non-system dependency closure and licenses without a dependency on build-machine Homebrew paths.
- The reusable workflow passes `directory_default_url` to the helper as `D6R_DIRECTORY_DEFAULT_URL`. The helper must pass it to the same CMake option. The default is empty for develop validation and other unchannelled builds; the nightly caller supplies staging. A release-channel invocation must supply `https://duel.netusite.cz`; it must not infer the channel from `Release` optimization.
- Each job produces `build/macos/Duel 6 Reloaded.app` and `build/macos/duel6r-macos-<architecture>.zip` with its `.sha256` file. ARM64 keeps `build-info.json`; Intel supplies `build-info-x86_64.json` in the same output directory. CI transfers the archive and metadata, not the unarchived application. Develop validation artifacts last seven days. Nightly transport artifacts last one day.
- Failed jobs upload `macos-failure-diagnostics-<architecture>` for seven days. It contains the last 1 MiB of each available preparation, build, interpreter-listing, CTest, and package log, plus the complete CTest `LastTest.log` and `LastTestsFailed.log` when present. Phase headings identify the active operation. CTest failure output is limited to 32 KiB per test, with middle truncation; test failures still stop packaging. Do not upload dependency trees, test homes, certificates, private keys, or environment dumps. Full command output remains in the job log.
- Develop validation builds the integrated push SHA. Nightly builds use the captured `sanity` SHA for every platform. Publication waits for both macOS packages and the compatibility smoke of the combined Linux/Windows ZIP. The nightly workflow attaches only `duel6r-nightly.zip` (combined Linux/Windows), `duel6r-macos-arm64.zip`, and `duel6r-macos-x86_64.zip` to the release. It still generates and transfers the macOS `.sha256` and build-info JSON files through Actions artifacts, but does not attach them to the release.
- GitHub also [automatically includes source ZIP and tarball links](https://docs.github.com/en/repositories/releasing-projects-on-github/about-releases#about-releases). These are not uploaded assets. GitHub provides no supported release setting to disable them.
- No Apple signing identity, notarization credentials, or new repository secrets are required. The macOS artifact is experimental unsigned distribution, not verified platform support. Use the artifact's launch instructions and macOS approval procedure; do not disable system-wide security protections.
- Native automated transport, security, process, build, and package verification runs on both architectures after integration in Develop - Sanity at the push SHA. It must pass before `sanity` advances and the nightly scheduler is enabled; it is not a pre-review or pre-merge gate. Use the existing Mac job and application-owned CTest registration. Skipped, Linux-only, or other-architecture results do not establish native behavior for an architecture. No separate readiness workflow is required.
- The user performs actual Mac GUI and live cross-OS verification on both architectures after merge and the subsequent nightly publication, including manual launch, gameplay, saved-data, and visual checks. These checks are deferred, not passed. Native CLI results do not prove Finder launch, input, audio, rendering, graphical host/join, or live cross-OS gameplay. Actual release-asset evidence follows publication.

### GitHub-hosted Intel macOS runner

Intel builds use the standard GitHub-hosted `macos-15-intel` image. GitHub supplies a fresh VM with Xcode and the macOS SDK for each job. No dedicated Mac setup or persistent-workspace cleanup is required. See the [supported runner labels](https://docs.github.com/en/actions/reference/runners/github-hosted-runners#supported-runners-and-hardware-resources).

Develop - Sanity and Develop - Nightly inherit this selection through the reusable workflow. Source SHA, native tests, package names, and deployment minima are unchanged. Preparation rebuilds the private runtime from the checked-in source lock for Intel macOS 13.0; it does not use Homebrew runtime bottles. For manual native setup and interpreter selection, use [the native build procedure](../macos/README.md#native-developer-build).

## Storage cleanup safeguards

- Scheduled runs apply GHCR cleanup; manual runs default to a dry run. The workflow fully inventories all four tool packages and resolves `develop`, `sanity`, and `nightly` before deleting anything. It keeps the newest 10 versions, `latest`, legacy `develop` and protected exact-SHA tags, and **every** `tool-<64 lowercase hex characters>` tag.
- Immutable tool versions do not expire. This protects develop, sanity, nightly, and all release sources without a second version-derivation algorithm in cleanup. Storage grows only when tool inputs change. Any future pruning policy needs a separate change that preserves source reproducibility; do not manually delete these versions.
- GHCR cleanup needs `contents: read`, `packages: write`, and repository package Admin access to all four packages listed above. Ref, inventory, metadata, authentication, or authorization failures stop cleanup.
- Legacy Actions artifact cleanup is manual-only, defaults to `skip`, requires `actions: write`, fully paginates the inventory, and deletes only the exact legacy names listed in the workflow. It does not delete current transport artifacts, diagnostics, smoke evidence, Docker build records, or release assets.

This overview describes the pipeline's responsibilities and relationships, not procedures for implementing individual steps.
