# Raspberry Pi 5 (64-bit Linux)

## Supported scope

The approved target is Raspberry Pi 5 running 64-bit Linux, with Mesa V3D,
an X11/XWayland desktop, audio and keyboard/controllers. Local play, hosted and
joined player-hosted and dedicated network play, the server component and all packaged helper
processes are in scope. The existing Linux AArch64 package must also support
headless dedicated service operation under [NET-PUB](../networking/session-play.md#public-dedicated-pilot)
and [NET-EXEC](../distribution/network-packages.md#application-executable-and-mode-selection).
ARM64 clients must join either hosting kind through the common EC-JPAKE channel under NET-PUB without a service-type selector or mandatory gameplay certificate frontend.
Other experimental standalone server commands do not establish a supported deployment.
Existing gameplay, screen and player-hosted network contracts remain unchanged.
This document owns the platform requirements below; the cryptographic policy
remains in [directory-and-admission.md](../architecture/directory-and-admission.md#password-and-credential-protection).

- **PI5-001** Build the client, server, host supervisor and resolver for Linux
  AArch64 using the supported Docker build. Package resources and an architecture-
  specific SHA-256 inventory. Never label an ARM binary as x86-64.
- **PI5-002** Default Linux AArch64 to the existing `gl1` renderer (OpenGL 2.0
  compatibility), preserving its full rendering behavior including wireframe.
  Keep the x86-64 default `gl4` and explicit renderer overrides unchanged.
- **PI5-003** Permit secure sessions on Linux AArch64 only when the OS reports
  ASIMD and AES capabilities. Check before any TLS, entropy or DRBG initialization.
  Use upstream hardware AES for both key expansion and block operations. Preserve
  x86 AES-NI, protocol/ciphersuite, authentication, record limits and fail-closed
  behavior. Do not add software AES or plaintext fallback.
- **PI5-004** ARM clients must exchange encrypted application data with approved
  player-hosted and dedicated services through the common profile. ARM player-hosted
  peers and the ARM64 dedicated service must interoperate with approved x86-64 peers.
  Wrong passwords, tampering, replay, missing entropy
  and missing CPU capabilities must retain existing rejection behavior.
  A failed channel must not trigger a legacy-profile or unlocked retry.
  NET-PASS-010 owns the unlocked first-contact limitation in both hosting kinds;
  encryption alone must not be described as authenticated server identity.
- **PI5-005** On a physical Pi 5, the packaged application must complete the
  existing local-player loop and a cross-architecture network match: menu,
  profiles/Lua, controller discovery, movement/combat, water/elevators, round and
  final summaries, persistence and return to menu. Exercise Deathmatch, Predator,
  Teams/friendly fire and representative 2/15-player rosters. Confirm hardware V3D
  rather than llvmpipe, audible audio, and responsive input. Record resolution,
  OS/Mesa versions, frame timing and thermal conditions; no unmeasured FPS promise.

Non-goals: Raspberry Pi 4, 32-bit ARM, ARM Windows/macOS, new graphics backends,
repairing experimental ES2/ES3, UI redesign, changes to the common EC-JPAKE profile, cloud
deployment and automatic publication into the existing mixed x86 nightly ZIP.

Full platform support requires PI5-001–005;
cross-compilation or software-rendered screenshots alone are insufficient.

Physical Pi 5 verification is separate from the automated ARM64 package gate.

## Build and runtime baseline

Nightly runs full [native ARM64 acceptance](../../.github/workflows.md#arm-dedicated-interoperability)
at the captured `sanity` SHA before shared publication: native CTests (including
hardware AES), bundle inventory and Main Menu, and offline interoperability with
a QEMU-emulated x86 client. These checks do not gate the `sanity` tag. The
resulting ARM archive has no compiled directory default.

An independent Nightly job checks a separate, staging-configured ARM64 candidate
tarball at the same SHA.
The [automated Local Play smoke](../../.github/workflows.md#nightly-package-verification)
extracts that tarball in an offline native ARM64 container and stops at the first
playable round. The candidate is uploaded only after the smoke passes and does
not gate publication. Both archives are workflow artifacts only; neither is
published to the shared Nightly release. Neither job verifies physical Pi 5
hardware, including V3D, input, audio, or thermals.

The build uses Ubuntu 24.04 userspace. Use a native ARM64 Docker daemon on Pi 5
(or another AES-capable AArch64 host). No `-march=native` or global crypto ISA
flags are needed. The build chooses `gl1` automatically on Linux AArch64.

```sh
docker build -t duel6r-build:pi5 .
bash docker/run-with-daemon-workspace.sh \
  -e BUILD_TYPE=Release -e BUILD_TESTING=ON -e RUN_TESTS=ON \
  -e CLEAN_OUTPUT_DIR=ON duel6r-build:pi5
```

The resulting `build/` is a **separate** ARM64 bundle. Do not overlay x86 Linux
binaries in that directory. Validate `linux-aarch64.sha256sums` from its root.
The native ARM CI workflow retains the archive as a separate workflow artifact;
its software rendering checks are not physical Pi GPU certification.

Run through Docker as required by the repository. For a local X11/XWayland
desktop, pass the existing X authority cookie (do not disable access control),
DRM render device, audio socket/devices and controller devices using the host's
least-privilege permissions. Override the build image entrypoint, set the working
directory to the bundle and use `SDL_VIDEODRIVER=x11`. Do not set
`LIBGL_ALWAYS_SOFTWARE` for hardware acceptance. Runtime deployment and device
permissions must be verified on the actual target; headless CI uses dummy audio.
Native execution outside Docker is not part of the repository-supported workflow.

For an existing local X11/XWayland login with a PulseAudio-compatible server
(including PipeWire-Pulse), the following is the target-device launch recipe.
Set `XAUTHORITY` to that login's existing cookie file and select the actual V3D
render node; these paths are host-specific. Run it on the Pi, not through a
remote Docker daemon. This recipe still needs the physical-device acceptance
below; it is not a claim that host device access has been exercised in CI.

```sh
test -f "${XAUTHORITY:?Set XAUTHORITY to the existing desktop cookie file}"
RENDER_DEVICE=/dev/dri/renderD128
test -c "$RENDER_DEVICE"
test -S "${XDG_RUNTIME_DIR}/pulse/native"
docker run --rm \
  --user "$(id -u):$(id -g)" \
  --group-add "$(stat -c '%g' "$RENDER_DEVICE")" \
  --device "$RENDER_DEVICE" \
  -e DISPLAY -e SDL_VIDEODRIVER=x11 -e SDL_AUDIODRIVER=pulseaudio \
  -e XAUTHORITY=/tmp/desktop.xauth -e PULSE_SERVER=unix:/tmp/pulse-native \
  -v "$XAUTHORITY:/tmp/desktop.xauth:ro" \
  -v /tmp/.X11-unix:/tmp/.X11-unix:ro \
  -v "${XDG_RUNTIME_DIR}/pulse/native:/tmp/pulse-native" \
  -v "$PWD/build:/game" -w /game \
  --entrypoint /game/duel6r duel6r-build:pi5
```

The bundle must be writable by that user for `data/persons.json`. A controller
additionally needs its selected `/dev/input/eventN` (and, when applicable,
`/dev/input/jsN`) passed with `--device` and its numeric device group added with
`--group-add`; expose only intended controller devices. Do not use `--privileged`
or `xhost +`. Docker/SDL controller hotplug across replacement event nodes needs
target-device verification, not an assumption from keyboard-only smoke tests.

## Visual verification matrix

No layout, focus, pointer region or viewport rule changes. The unsupported-CPU
message on ARM is `Secure networking is unavailable. ARM AES and ASIMD are required.`;
the existing x86 message remains unchanged. Preserve
the [screen contracts](../screens/README.md), [design rules](../design/design-system.md) and their
existing stable wireframes. The new platform path potentially affects every
screen, so capture one representative per current wireframe at **1280×900** on
the Pi's V3D renderer after behavioral preflight and source review:

| Wireframes | Reachable representative |
| --- | --- |
| MENU-01-A, MENU-01-B | Non-Team / Teams setup, two assigned players |
| MENU-02 | Rejected one-player start |
| PLAY-01, MODE-01, MODE-02, PLAY-05 | Live Deathmatch, Predator, Teams and rising water |
| OVER-01, OVER-02, OVER-03 | Tab scores, non-final round summary, limited final summary |
| CONS-01, CONS-02 | Console over menu / live arena |
| NET-01, NET-02, NET-02-P | Network entry, editable host, pending host |
| NET-03-E, NET-03 | Editable join / connecting |
| NET-04, NET-04-R | Lobby / retained completed result |
| NET-05, NET-05-C, NET-05-S, NET-05-R | Live network arena, confirmation, status, resync |
| NET-06, NET-07, NET-08, NET-09 | Final summary, reconnect, failure, host ended |
| NET-10 | Loaded browser results |

For retained current captures, record
the source SHA, binary hash, scenario, OS/Mesa/GPU, viewport, artifact path,
and PNG hash. Missing captures block the visual gate. No capture is claimed by
this plan. Independent security review must assess the new AES dispatch path;
routine developer tests do not satisfy that independent gate.
