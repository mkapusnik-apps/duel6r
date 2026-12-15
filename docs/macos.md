# Experimental macOS local and network play

## Product scope

This document owns the macOS platform contract. [features.md](features.md) remains authoritative for local-game behavior. The macOS target is experimental implementation support, not verified platform support.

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

MAC-NET-003 and MAC-NET-005 through MAC-NET-008 are retired historical requirements for the former local-only notice. `MENU-01-MAC-LOCAL` and `MENU-02-MAC-LOCAL` are historical-only states, not routes in a network-capable build. [The existing screen inventory](screens/README.md) remains authoritative; no new screen is added. [UX-NET-01-006](design/screens/NET-01.md#presentation-requirements) solely owns the replacement platform-scope copy.

The existing [network-play](network-play-first-release.md), [directory/password](network-host-directory.md), [trust](network-trust-and-abuse-limits.md), and [hosted-service lifecycle](network-host-service-lifecycle.md) contracts remain authoritative. Both hosting kinds use the same player-hosted EC-JPAKE channel without a service-type selector or mandatory gameplay certificates. NET-PASS-010 owns their common unlocked first-contact limitation; this does not change directory HTTPS verification. Dedicated hosting remains excluded on macOS. LAN is supported; other valid IPv4 connections are permitted without a public reachability guarantee. No automatic NAT, firewall, or routing changes are permitted. Other platforms must retain the same approved common-channel safeguards.

## Acceptance boundaries

### Experimental implementation acceptance

- **MAC-AC-001** Build and package evidence must identify each supported Mac architecture, its minimum macOS version (14 for Apple Silicon; 13 Ventura for Intel x86_64), `gl1`, and a complete unsigned `.app` at an immutable source revision. The application and its bundled dependencies must support the target architecture and its minimum macOS version.
- **MAC-AC-002** Packaging and launch-path review establish that application resources do not depend on the caller's working directory and that person data uses MAC-SAVE-001 rather than the application bundle.
- **MAC-AC-003** Automated behavioral results and source review establish pointer and F2 entry to NET-01, available Host/direct Join/Browse journeys, unchanged Local Play selection, and unaffected network entry on other platforms. These results do not substitute for deferred native GUI verification.
- **MAC-AC-004** Nightly publication configuration must provide macOS applications for both supported architectures and preserve existing artifacts. Each published macOS artifact must identify its architecture, minimum macOS version, immutable source revision, and experimental status.
- **MAC-AC-005** Relevant regression results and review show that the extension preserves other platforms and unrelated functional requirements.

Declarative package and publication behavior may use source/configuration review and relevant build checks. These checks do not establish successful Finder launch, macOS input, audio, rendering, or gameplay.

### Mandatory native automated network acceptance

Working-branch CI runs only Linux/Docker checks. The existing ARM, macOS, and Windows automatic checks run in `Develop - Sanity` after integration into `develop`. These checks must pass before the integrated revision qualifies for `sanity` and nightly publication.

**MAC-NET-AC-001 through MAC-NET-AC-005 are mandatory post-integration automatic checks in `Develop - Sanity`, not prerequisites for pre-review, experimental implementation acceptance, or merge.** They are not covered by the manual Mac deferral. Evidence must identify the immutable integrated revision, native Mac architecture/OS/toolchain, artifact and dependency identities, command, fixtures, and actual outcomes. Compilation, echoed expectations, symbol presence, skipped tests, or Linux-only execution do not establish native behavioral parity.

These criteria apply to both Apple Silicon and Intel x86_64. Architecture-dependent behavior must have native evidence for the applicable Mac architecture. Shared behavioral evidence may be reused when execution paths are invariant. Apple Silicon-only or Linux-only results do not establish Intel macOS platform behavior. Both architectures retain MAC-NET-013 through MAC-NET-015, including hardware-only AES and fail-closed startup without loss of Local Play.

- **MAC-NET-AC-001 — Secure transport:** Native real common-channel handshakes and application-data exchange pass for matching-password and unlocked sessions with both hosting kinds. Wrong-password, tamper, replay, and incompatible-channel cases reject without a legacy or unlocked retry; entropy and capability failures fail closed. Source review and native proof establish hardware AES key expansion and block operations and capability gating before TLS/RNG initialization. Tests must never override a negative physical capability result.
- **MAC-NET-AC-002 — Process lifecycle:** Native separate-process tests cover readiness, startup cancellation, port conflict, timeout, normal shutdown, abrupt parent termination, unexpected server termination, and owned descendants. Listener release and absence of orphans require positive process-identity/ownership evidence, not elapsed time alone. Resolver tests cover resolution, cancellation, deadline, retained cleanup ownership during delayed termination, and parent death. Spawn inheritance must be restricted, and arguments must contain no secrets.
  The supported fault boundary is HSL-FAULT-001 through HSL-FAULT-007 in the [hosted-service lifecycle contract](network-host-service-lifecycle.md#supported-supervision-fault-boundary). Native tests must include application SIGKILL with a stopped server and guardian loss with a runnable server, preserving the three-second deadline and positive cleanup confirmation.
- **MAC-NET-AC-003 — Platform boundaries:** Native tests use production IPv4 sockets for eligible interfaces, allowed/rejected addresses, bind, stale addresses, ports, and cancellation; exercise production secure-random success and failure paths; and establish canonical manifest equality and unsafe-filesystem rejection. All existing resource, traversal, protocol, and validation bounds remain unchanged.
- **MAC-NET-AC-004 — Package and independence:** Native packaged-application tests exercise the service, supervisor, resolver, dependency closure, and helper/resource lookup independently of working directory, including application paths containing spaces. Verify directory-origin selection and failure independence, MAC-SAVE-001 through MAC-SAVE-005, and network non-persistence. Separate-instance tests must isolate save data rather than accidentally share a Local Play save.
- **MAC-NET-AC-005 — Semantic compatibility and regression:** Native Mac CLI tests consume the same deterministic compatibility, admission, and authoritative fixtures as Linux and Windows. Provenance must include release/content identities, acceptance and rejection outcomes, and semantically equal authoritative results under AHM-AC-018. Relevant Linux, Windows, and Raspberry Pi regressions remain required. This is native fixture/golden comparison, not live cross-OS gameplay evidence.

### Deferred macOS runtime verification

- **MAC-AC-006** On an approved Mac, the user can obtain the nightly artifact, approve and launch the unsigned application from Finder, reach the menu, quit, and relaunch without a resource-path failure.
- **MAC-AC-007** On that Mac, the existing local-player loop works with keyboard and supported controllers, audible sound, combat, pickups, water and elevators, round progression, summaries, and return to menu in Deathmatch, Predator, and Teams.
- **MAC-AC-008** On that Mac, person data survives restart and application replacement without requiring bundle write access.
- **MAC-AC-009** On that Mac, the existing menu, shared arena, and summary presentation remains usable and conforms to the approved UX specifications, preserving full-drawable rendering and pointer alignment.
- **MAC-NET-AC-006 — Deferred graphical and live interoperability:** Using the actual published nightly, the user verifies Mac player-hosted Host, direct Join, Browse and password flows to either hosting kind, owned-player input, round-one admission, progression, summaries, reconnect, and intentional End. Live combinations include Mac host/Linux guest, Linux host/Mac guest, Mac host/Windows guest, Windows host/Mac guest, separate instances on the same Mac, and Mac client admission to an approved Linux dedicated service. Actual GUI and visual verification follows the existing UX matrix; separate instances must not accidentally share save data. Shared gameplay checks need not be repeated solely for a hosting label; dedicated authority and session-ending differences require relevant coverage.

The user owns manual Mac verification after merge and the subsequent nightly publication. MAC-AC-006 through MAC-AC-009 remain **deferred, not passed**. MAC-NET-AC-006 is **partially user-observed, not passed**, as described below. Untested flows and platform combinations, complete Mac GUI and visual assessment, and post-fix live cross-OS verification remain deferred. The absence of these deferred checks does not block pre-review, experimental implementation acceptance, or merge readiness. Native automated MAC-NET-AC-001 through MAC-NET-AC-005 remain mandatory after integration and gate `sanity` and nightly publication; other merge gates remain separate. Actual nightly publication evidence for MAC-AC-004 follows publication; pre-merge review assesses its configuration only. No pre-merge claim may state that the unpublished artifact was verified.

Nightly [verifies each architecture's ZIP against its native packaged non-GUI checks](../.github/workflows.md#nightly-package-verification), using the external build metadata from the existing native build, CTest, and packaging workflow. The report must record `gui_executed: false`. Interactive macOS automation is separate follow-up #250; this gate does not satisfy deferred Finder, gameplay, presentation, or live interoperability criteria.

Runtime observations must identify the nightly artifact, immutable source revision, Mac architecture, macOS version, and relevant display and input context. Team coordinates any UX evidence within the existing UX-owned matrix. Existing wireframes remain specification inputs; this extension does not require a redesign or an independent duplicate screenshot campaign.

The deferred criteria apply to both Apple Silicon and Intel x86_64. Evidence from one architecture does not establish native GUI or live interoperability on the other architecture. Adding Intel support does not mark these checks as passed or move them before merge and nightly publication.

The user's 2017 13-inch MacBook Pro running macOS Ventura 13.7.4 is a planned Intel manual verification target, not a verified device or a passed acceptance result.

### Current reported runtime observations

The user reports a live test of the current nightly with a Windows host and a macOS client. The user observed successful connection, lobby entry, match start, and entry to gameplay. Crouch and facing worked. Jump moved the player to the upper map edge before the player fell. The held weapon appeared smaller and incorrectly positioned compared with Local Play. Projectiles appeared smaller.

These observations establish partial live interoperability only. They do not establish complete gameplay or visual conformance. The report does not identify the nightly artifact, immutable source revision, Mac architecture, macOS version, or display and input context. The tested nightly and its provenance remain unknown.

Post-fix verification is supplied for frozen candidate `cb4dbd95c897570292d6f29e8edbc985427fb8ec`: developer Docker GL4/GL1 checks, source review, focused independent QA, and the accepted [bounded Linux Pistol visual comparison](https://github.com/mkapusnik-apps/duel6r/blob/a1948bcc2a2bddd5419105f2726de4cf7b5f4f34/docs/design/screenshots/README.md#network-weapon-projectile-and-jump-restoration). Team reports all required hosted macOS, Windows, ARM, Linux, and Feature Ready checks successful at that candidate. This evidence supports the bounded restoration, not native GUI or live Windows-host/macOS-client verification of the original unknown nightly. The original user observations remain unchanged. Post-fix macOS GUI and Windows-host/macOS-client live verification remain deferred until after merge and matching nightly publication. Native automatic checks follow the post-integration timing above.

## Execution policy boundary

The approved macOS work permits a narrow native macOS execution exception for building, packaging, testing, and running this target where Docker cannot provide the required macOS environment. DevOps owns the corresponding repository instruction wording through team. The exception does not change the Docker-only policy for other platforms. Product acceptance does not authorize execution by the product role.
