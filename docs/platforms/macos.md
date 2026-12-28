# Experimental macOS local and network play

## Product scope

This document owns the macOS platform contract. [OVERVIEW.md](../OVERVIEW.md#local-play-and-shared-gameplay) remains authoritative for local-game behavior. The macOS target is experimental implementation support, not verified platform support.

- **MAC-PLAT-001** The macOS application must run natively on Apple Silicon Macs on macOS 14 or later and Intel x86_64 Macs, including Intel Core i5 models, on macOS 13 Ventura or later.
- **MAC-PLAT-002** The macOS application must provide local play with the existing two-through-15-player roster and all existing local game modes.
- **MAC-PLAT-003** The macOS application must use the existing `gl1` renderer.
- **MAC-PLAT-004** The macOS extension must preserve the behavior, packaging, and renderer defaults of other platforms.

macOS versions earlier than 14 on Apple Silicon or earlier than 13 Ventura on Intel x86_64, IPv6 gameplay, dedicated hosting, new renderers, gameplay changes, visual redesign, Developer ID signed or notarized distribution, App Store distribution, and cross-platform save migration are outside this contract. The Intel target does not include every historical Core i5 Mac. The Mac must support the required macOS version for its architecture. The unsigned application retains ad-hoc integrity seals. Existing pointer mapping and full-drawable viewport behavior from PR #110 and PR #119 must be preserved.

## Application and distribution

- **MAC-DIST-001** The macOS distribution must provide an unsigned `.app` with its required runtime resources and dependencies.
- **MAC-DIST-002** The user must be able to launch the application from Finder without selecting a process working directory.
- **MAC-DIST-003** The nightly release must provide macOS applications for Apple Silicon and Intel x86_64 without removing the existing Apple Silicon or other-platform artifacts. The release may provide separate architecture-specific packages.
- **MAC-DIST-004** The artifact documentation must identify the target architecture, minimum macOS version, source revision, unsigned status, installation and launch procedure, and experimental verification status.
- **MAC-DIST-005** The launch instructions must explain the applicable macOS approval procedure without requiring the user to disable system-wide security protections.

## Saved data

- **MAC-SAVE-001** The macOS application must store `data/persons.json` under `~/Library/Application Support/Duel 6 Reloaded/` for the current user.
- **MAC-SAVE-002** The macOS application must create the required saved-data directories when they do not exist.
- **MAC-SAVE-003** The macOS application must preserve person records, roster membership, statistics, Elo data, and the played-round count across application restarts according to PER-002 through PER-005.
- **MAC-SAVE-004** The macOS application must not require write access to its `.app` to save person data.
- **MAC-SAVE-005** Replacing the macOS application with a nightly application must not replace or delete existing per-user person data.

MAC-SAVE-001 is the macOS-only location exception to PER-001. It does not change the saved-data format, save timing, missing-file behavior, or data locations on other platforms.

## Network entry

- **MAC-NET-001** The macOS application must provide the existing `Network (F2)` entry.
- **MAC-NET-002** Pointer activation of `Network (F2)` and the F2 key must enter `NET-01`.
- **MAC-NET-004** Enabling macOS networking must preserve Local Play and other-platform network entry.
- **MAC-NET-009** macOS must provide the existing Host, direct Join, and Browse contracts and their existing screen journeys.
- **MAC-NET-010** macOS must provide player-hosted hosting and join either player-hosted or dedicated sessions with other approved platforms using the same supported network release and gameplay content, preserving participant ownership, authoritative gameplay, and recovery contracts.
- **MAC-NET-011** Gameplay transport must remain IPv4, defaulting to loopback and permitting eligible assigned private or public unicast listening addresses under the existing interface and trust rules.
- **MAC-NET-012** The port must preserve the existing trust, password, admission, hosted-service lifecycle, and reconnect contracts, including containment, cancellation, secret protection, and bounded work.
- **MAC-NET-013** The application must detect usable hardware AES before any cryptographic context initialization, entropy polling, or cryptographic RNG initialization.
- **MAC-NET-014** AES key expansion and block operations must use hardware AES. Software AES and plaintext fallback are forbidden.
- **MAC-NET-015** Missing secure capability must fail closed for listener and connection startup while Local Play remains available.
- **MAC-NET-016** macOS distributions must use the existing directory-origin rules in NET-DIR-DEP-010 through NET-DIR-DEP-013.
- **MAC-NET-017** Network sessions must not write local person records, persistent statistics, Elo, or network results into Local Play saves.

MAC-NET-003 and MAC-NET-005 through MAC-NET-008 are retired historical requirements for the former local-only notice. `MENU-01-MAC-LOCAL` and `MENU-02-MAC-LOCAL` are historical-only states, not routes in a network-capable build. [The existing screen inventory](../screens/README.md) remains authoritative; no new screen is added. [UX-NET-01-006](../design/screens/NET-01.md#presentation-requirements) solely owns the replacement platform-scope copy.

The existing [network-play](../networking/session-play.md), [directory/password](../networking/host-directory.md), [trust](../networking/trust-and-abuse-limits.md), and [hosted-service lifecycle](../networking/host-lifecycle.md) contracts remain authoritative. Both hosting kinds use the same player-hosted EC-JPAKE channel without a service-type selector or mandatory gameplay certificates. NET-PASS-010 owns their common unlocked first-contact limitation; this does not change directory HTTPS verification. Dedicated hosting remains excluded on macOS. LAN is supported; other valid IPv4 connections are permitted without a public reachability guarantee. No automatic NAT, firewall, or routing changes are permitted. Other platforms must retain the same approved common-channel safeguards.

## Native verification policy

Working-branch CI and `Develop - Sanity` use Linux/Docker. `Develop - Nightly`
runs native automation after integration at the captured `sanity` SHA, for
both supported Mac architectures. It gates nightly publication; it is not a
pre-review, merge, or `sanity` gate. The [nightly workflow reference](../../.github/workflows.md#nightly-package-verification)
owns packaging and job order.

The native suites must exercise production transport and IPv4 behavior, the
[supervision fault boundary](../networking/host-lifecycle.md#supported-supervision-fault-boundary),
package and save independence, and [semantic determinism](../networking/authoritative-match.md#approved-platform-semantic-determinism).
Run process checks with a stopped server on application SIGKILL and a runnable
server on guardian loss; both retain the cleanup deadline and require positive
ownership and cleanup confirmation. Run package checks independently of working
directory, including paths with spaces, with separate save locations for each
instance. Exercise resolver cancellation and deadlines, transport rejection and
local capability failures without overriding a negative physical capability
result. Exercise directory-origin selection and failure independence. Native
CLI comparisons use the same release, content, and fixtures as Linux and Windows;
they establish fixture parity only.

Package verification must identify the integrated revision, native architecture,
OS/toolchain, artifact, dependencies and applicable fixture identities. Record
`gui_executed: false` in the automated package report. Native automation does
not establish Finder launch, GUI input, audio, rendering or live multiplayer.

### Deferred macOS runtime verification

The user owns manual Finder, gameplay, GUI and live interoperability checks
on the published nightly after merge. The checks cover both supported Mac
architectures and do not gate pre-review or merge. On each, exercise Finder
approval and launch, the Local Play loop in each mode with supported controls
and audible sound, save retention, full-drawable display, and pointer alignment.

Verify Host, Direct Join, Browse, Password, owned input, round-one arrival,
progression, summaries, reconnect and intentional End on the native UI. Cover
Mac with Linux and Windows in both host directions, separate same-Mac
instances, and Mac admission to an approved Linux dedicated service. Preserve
distinct save locations and exercise dedicated authority and session-ending
differences. Identify the nightly artifact and source revision, architecture,
macOS version and display/input context.

## Execution policy boundary

The approved macOS work permits a narrow native macOS execution exception for building, packaging, testing, and running this target where Docker cannot provide the required macOS environment. DevOps owns the corresponding repository instruction wording through team. The exception does not change the Docker-only policy for other platforms. Product acceptance does not authorize execution by the product role.
