# Network packages and deployments

## Authority and status

This document defines the product requirements for network packages, deployment instructions, reinstallation, and rollback. It does not establish implemented support or release readiness.

The following documents remain authoritative for their domains:

- The [first-release specification](../networking/session-play.md) owns the platform, hosting, network-environment, and user-journey contracts.
- The [compatibility contract](../networking/admission.md) owns protocol, release, capability, and content checks and their exact outcomes.
- The [trust policy](../networking/trust-and-abuse-limits.md) owns exposure restrictions, diagnostic constraints, and secret handling.
- The [service lifecycle contract](../networking/host-lifecycle.md) owns readiness, shutdown, and cleanup.
- The [Local Play specification](../OVERVIEW.md#local-play-and-shared-gameplay) owns existing local behavior.

This document does not redefine those contracts. The [current networking status](../architecture/session-runtime.md) remains subject to the experimental/prototype warning. Package availability, successful installation, and successful reinstallation do not prove playable end-to-end networking.

Requirement identifiers in this document are stable references.

## Terms

The player-hosted package and replacement requirements below remain authoritative for player-hosted packages. Current address, directory, password, and round-one admission behavior follows network play, NET-DIR, and NET-PASS. The retained operator-configured dedicated extension follows NET-PUB, TRU-PUB, and HSL-PUB. It does not turn a diagnostic transport command into a supported public service.

### Dedicated extension and directory boundary

NET-PUB-DEP-001 through NET-PUB-DEP-018 are retired. The former VM, Terraform, proxy deployment packet, cloud staging/production automation, fixed gameplay domains, sizing, costs, rollback campaign, and activation requirements are not part of the retained extension. Retired identifiers must not be reused.

The retained service uses an operator-configured endpoint under NET-PUB-017. Repository acceptance covers real secure admission, dedicated sessions, controller authority, recovery, cleanup, and current-design client integration. It requires no new domain, cloud deployment, provisioning, or billable activation. TRU-PUB still prohibits insecure exposure; no retired deployment requirement weakens that contract. HSL-PUB still distinguishes confirmed maintenance from ambiguous loss, and a restarted service does not restore an old session.

The operator supplies a directly listening common-channel service endpoint and optional protected password file under NET-PASS-014–018. No file or a valid empty file selects No password; a supplied invalid file fails before readiness/publication. Gameplay certificate/key provisioning, a TLS frontend, PROXYv2, pins, and trust prompts are not required. Configuration is loaded once and persists across fresh service sessions; operator restart applies replacement, and controllers cannot manage it. The client does not provision these inputs. This scope requires no new generic deployment recipe or dedicated distribution package. Controlled verification must still exercise the real service and client contracts.

Dedicated directory integration advertises the operator-configured common-channel endpoint, not a directory origin. Direct same-machine joining may use loopback; published endpoints follow NET-DIR-024. Service-owned publication follows NET-DIR-021–033, retaining common optional EC-JPAKE Password, consistent `none`/`password` metadata and immediate identity invalidation. Unknown, inconsistent, or retired Invite metadata must fail closed or be safely excluded. Both hosting kinds retain the disclosed unlocked first-contact limitation under NET-PASS-010. Directory HTTPS retains certificate-chain and hostname verification. This contract does not reactivate any retired gameplay cloud packet, fixed gameplay domain, provider, provisioning, account or billable operation. No live deployment is authorized by the channel change. Existing directory deployment and channel-origin selection remain unchanged; approval is not an implementation, execution, live-availability or release-readiness claim.

Package and endpoint replacement must follow CMP-CHANNEL-001–005 in [the compatibility contract](../networking/admission.md#common-secure-channel-compatibility). Instructions must distinguish the common gameplay endpoint from the former certificate-frontend endpoint and must not promise legacy-profile interoperability or recommend a retry through that profile. These requirements do not authorize provisioning or changing a live service.

The separately approved directory deployment remains governed by [NET-DIR-DEP](../networking/host-directory.md#directory-deployment) and its operations documentation. `https://duel.netusite.cz` and `https://staging.duel.netusite.cz` remain the approved directory origins, not dedicated gameplay defaults. This extension must not replace their domain mappings, deployment paths, channel selection, or authorization boundaries. No public gameplay service availability is claimed.

- **Complete package:** One target-platform package with the client, required player-hosted service components, runtime dependencies, and shipped resources.
- **Matching package set:** Complete Linux x86-64 and Windows x86-64 packages that satisfy the authoritative compatibility contract for one network release and gameplay-content set.
- **Local data backup:** A recoverable copy of the user's local people, statistics, profiles, and configuration taken before replacement.
- **Clean installation:** Installation into a location with no previous package files or restored user data.
- **Same-release reinstallation:** Offline replacement with a complete package of the same network release and shipped gameplay-content set on the same supported target platform.
- **Complete rollback:** Offline restoration of a saved previous complete package and that package's own pre-upgrade local data backup.

## Application executable and mode selection

- **NET-EXEC-001** Each application distribution must provide one shared application executable for graphical client operation and its approved headless server operations.
- **NET-EXEC-002** The application must start the graphical client when the command line contains no application option and no server option.
- **NET-EXEC-003** The application must select headless operation when the command line contains exactly one standalone `--server` argument, regardless of its position.
- **NET-EXEC-004** The application must select headless operation before graphical client initialization, window creation, renderer initialization, audio initialization, or local input-device initialization.
- **NET-EXEC-005** Graphical client operation must preserve valid startup console commands and their order under [CFG-003 through CFG-007](../configuration/console.md).
- **NET-EXEC-006** Headless operation must preserve existing server options, their validation, and their outcomes after the application removes the `--server` selector.
- **NET-EXEC-007** The application must reject a server option supplied without `--server` before graphical client initialization.
- **NET-EXEC-008** `duel6r --help` must describe graphical client launch and the explicit server entry point, then exit with status `0` without starting either mode.
- **NET-EXEC-009** `duel6r --server --help`, including valid dedicated-service help on approved service targets, must describe the applicable server operations with the shared executable name, then exit with status `0` without starting a service or reading password configuration.
- **NET-EXEC-010** The application must reject unknown application options, malformed or repeated `--server` selectors, and invalid server-option combinations with a non-secret standard-error message and exit status `1`.
- **NET-EXEC-011** A failed headless operation must not start the graphical client or show a graphical error dialog.
- **NET-EXEC-012** Shared executable availability must preserve the hosting and platform limits in [session play](../networking/session-play.md), [macOS](../platforms/macos.md), and [Raspberry Pi 5](../platforms/raspberry-pi5.md).
- **NET-EXEC-013** Player-hosted operation must use the shared executable in explicit server mode while retaining the separate owned service and the lifecycle contract in `network-host-service-lifecycle.md`.
- **NET-EXEC-014** Dedicated operation must retain NET-PUB, HSL-PUB, NET-PASS, NET-DIR, and TRU-PUB without changing readiness, admission, controller authority, publication, recovery, or secret protection.
- **NET-EXEC-015** Shared executable operation must preserve existing resource, working-directory, saved-data, and operator-configuration path behavior for each approved mode and platform.
- **NET-EXEC-016** Application distributions must not provide a separate `duel6r-server` application executable or an executable-name compatibility alias.
- **NET-EXEC-017** Application distributions must retain required helpers, runtime dependencies, resources, and notices.

`--server` selects the headless entry point. `--dedicated` retains its existing meaning within that entry point. `--server` alone does not enable transport or configure a dedicated service. Existing headless operation exit statuses remain unchanged, except that valid help exits with status `0`. The readiness probe retains its existing `ready` output and status `0` for confirmed readiness, or status `1` otherwise. Authoritative match operations retain the exit meanings in `network-authoritative-headless-match.md`. Headless operation does not require a display or an audio device. This does not require a package without presentation libraries.

Standalone double-hyphen arguments are application/server options, not startup console commands. Valid console-command arguments, including quoted commands and their ordering, remain supported. No `--client`, generic `--mode` interface, or additional compatibility alias is introduced.

## Package and deployment requirements

- **NET-DEP-001** The release must provide a complete package for Linux x86-64 and Windows x86-64.
- **NET-DEP-002** Each package must provide all components required for the approved player-hosted deployment without a development checkout.
- **NET-DEP-003** Published instructions must identify each package's target platform, runtime prerequisites, and installation procedure.
- **NET-DEP-004** Published instructions must support separate instances on one trusted machine and direct connection on a trusted private LAN.
- **NET-DEP-005** Published instructions must cover Linux and Windows participants in the same session, including each operating system as host on a private LAN.
- **NET-DEP-006** Published player-hosted package instructions must identify their server components as parts of player-hosted operation, not as the dedicated-pilot deployment.
- **NET-DEP-007** Published instructions must state the transport ports, default port, permitted configuration, and manual firewall requirements.
- **NET-DEP-008** Published instructions must state the current trust policy's secret-protection guarantees, first-contact limitations, and prohibited network exposures for the selected hosting mode.
- **NET-DEP-009** Published instructions must explain host startup, guest connection, confirmed readiness, cancellation, shutdown, and cleanup under the service lifecycle contract.
- **NET-DEP-010** Published instructions must identify available logs and diagnostics and their safe use under the trust policy.
- **NET-DEP-011** Published instructions must distinguish transport connection, participant admission, and playable-session evidence.
- **NET-DEP-012** A packaged Local Play session must start and complete without requiring or starting a network service.

The supported player-hosted environment is same-machine or LAN operation. Valid public-unicast IPv4 endpoints remain permitted without an Internet reachability or performance guarantee. The current trust policy defines wildcard or explicit selected listening coverage and protected admission. The retained operator-endpoint dedicated extension uses NET-PUB, HSL-PUB, and TRU-PUB. Packaging must not weaken either mode's security contract. The macOS and Raspberry Pi player-hosted platform contracts remain unchanged.

## Replacement and local data

- **NET-UPG-001** The user must end the network session before package replacement.
- **NET-UPG-002** All participants must stop their game instances and complete owned-service cleanup before package replacement.
- **NET-UPG-003** Each participant must replace the installation with a complete matching package and gameplay-content set before the group starts a new session.
- **NET-UPG-004** Published instructions must prohibit replacement of a running installation.
- **NET-UPG-005** Published instructions must prohibit mixing files from different package releases.
- **NET-UPG-006** Published instructions must require a local data backup before replacement.
- **NET-UPG-007** Same-release reinstallation must let the user restore local people, statistics, profiles, and configuration from that backup.
- **NET-UPG-008** Published instructions must identify the local data to back up and restore without overwriting the backup during replacement.
- **NET-UPG-009** Restored configuration that affects gameplay must satisfy the existing gameplay-content compatibility contract before admission.
- **NET-UPG-010** Published instructions must require verification of the installed package, restored local data, host readiness, guest admission, and clean shutdown after reinstallation.
- **NET-UPG-011** Published instructions must state that replacement starts a new session and does not restore an ended network session or session-only results.
- **NET-UPG-012** Rollback instructions must require the complete previous package and that package's own pre-upgrade local data backup.
- **NET-UPG-013** Rollback instructions must require all participants to stop before replacement and use a matching package set before they start a new session.
- **NET-UPG-014** Rollback instructions must not claim that a previous package can use local data changed by a newer package.
- **NET-UPG-015** Published instructions must state that older network prototypes have no supported migration path.

The replacement order is:

1. End the network session.
2. Stop every participant's game instance and complete owned-service cleanup.
3. Save each previous complete package and its local data backup.
4. Replace each installation with a complete package from the matching package set.
5. Restore applicable local data.
6. Verify the installed packages and restored data.
7. Start a new host session and admit matching guests.
8. Verify clean shutdown.

All installations must be stopped before replacement begins. Once they are stopped, host and guest packages may be replaced in either order. The group must complete replacement and verification before it starts a new session. There is no rolling upgrade.

Restoring local configuration does not exempt gameplay configuration from compatibility checks. A configuration difference can preserve local settings while correctly preventing network admission. Instructions must explain how users restore a common supported gameplay-content set before they connect. Network play must not modify local data to make a mismatch disappear.

The backup-and-restore policy does not authorize a data-format migration from an older network prototype.

## Source-to-target support matrix

The following matrix applies separately to Linux x86-64 and Windows x86-64.

Cross-platform play is supported by the first-release target. Transferring an installation or local data between operating systems is not an approved migration path in this document.

| Source | Target | Supported operation and boundary |
|---|---|---|
| No installation | Complete first-release target package | Clean installation; no prior data migration. |
| Complete target package with local data | Complete package of the same network release and shipped gameplay-content set | Offline same-release reinstallation with backup and restore. |
| Reinstalled target package | Complete saved pre-reinstallation package and its own pre-reinstallation data backup | Offline complete rollback; verify the restored package and data. |
| Older network prototype | First-release target package | No migration support; a clean installation is not evidence of prototype migration. |
| Different network release, including a skipped release | Target package | No approved cross-release upgrade path. |
| Newer package and newer data | Older package without its own pre-upgrade data backup | Unsupported downgrade; not the approved rollback procedure. |
| Running installation or mixed package files | Replacement or partial overlay | Unsupported procedure; stop all instances and use complete packages. |

- **NET-UPG-016** Published instructions must identify every supported source-to-target path from this matrix.
- **NET-UPG-017** Published instructions must explicitly identify unsupported in-place, downgrade, skipped-version, mixed-release, and mixed-content paths.
- **NET-UPG-018** Published instructions must state the enforced protocol version, network release ID, required capabilities, and gameplay-content policy by reference to the compatibility contract.
- **NET-UPG-019** Published instructions must identify compatible client/server combinations by exact network release and gameplay-content set, including both approved operating systems.
- **NET-UPG-020** An incompatible connection must fail with the applicable stable outcome from the compatibility contract.

An offline complete replacement at an existing installation location is not a live in-place update. The instructions must not permit a partial overlay or replacement while any participating instance remains active.

The approved rollback rule does not approve cross-release compatibility or data migration. First-release evidence can demonstrate rollback from same-release reinstallation. It must not claim a demonstrated upgrade from a previous network release that has no approved path.

## Client/server compatibility coverage

The compatibility contract remains the sole authority for compatibility values and checks. The [current protocol reference](../architecture/directory-and-admission.md#selected-person-appearance-encoding) specifies admission protocol `4`, network release ID `duel6r-network-r7`, host-composition `4`, replication `8`, and these unchanged required capabilities:

- `d6r.compatibility-admission.v1`
- `d6r.gameplay-manifest.v1`
- `d6r.session-identity.v1`

The network release ID is the only build-compatibility value. No separate build-version check, protocol range, or release range is authorized.

The target supports these operating-system combinations when the client and player-hosted service satisfy that exact contract and have equal canonical gameplay content:

| Player-hosted service | Participant client |
|---|---|
| Linux x86-64 | Linux x86-64 |
| Linux x86-64 | Windows x86-64 |
| Windows x86-64 | Linux x86-64 |
| Windows x86-64 | Windows x86-64 |

A mixed Linux and Windows session may use the matching package set. It must not mix incompatible releases or gameplay content.

An additional capability does not itself cause rejection. Presentation-only assets, profiles, local people, statistics, saves, controls, and documentation remain excluded from gameplay-content compatibility as defined by the compatibility contract.

Unsupported installation procedures do not introduce a new protocol error. Runtime checks reject the incompatibilities they can observe under the existing contracts. This specification does not require an updater, an installation-history detector, or a fabricated downgrade error.

Published instructions must map observable protocol, release, required-capability, invalid-manifest, and gameplay-content failures to the existing stable outcomes. They must not imply that an unsupported overlay is safe merely because its files happen to pass admission checks.

## Release claims

- **NET-DEP-013** Release-facing documentation must limit deployment claims to verified platform, architecture, hosting, network-environment, and replacement paths.
- **NET-DEP-014** Release-facing documentation must retain the experimental/prototype warning until complete end-to-end release validation approves its removal.
- **NET-DEP-015** Release-facing documentation must not describe packaging acceptance as playable-networking or release-readiness acceptance.

The approved target support matrix and the demonstrated evidence matrix are distinct. Missing execution evidence does not remove an approved target from scope. It prevents an acceptance or release claim for the unverified behavior.

Guaranteed Internet support, NAT traversal, relays, dedicated deployment outside the approved pilot, and changes to Local Play remain excluded. Deployment preparation does not authorize live activation. This specification defines no visual-design change.

## Packaging and final release gates

Package scope follows [network session play](../networking/session-play.md), [admission](../networking/admission.md) and the approved [platforms](../OVERVIEW.md#platforms-implementation-and-operation).

The existing service readiness, cleanup, trust, and compatibility contracts remain applicable when packaging evidence exercises those behaviors. Packaging work must not redefine them.

Acceptance of packages and operational instructions does not replace complete end-to-end release-candidate validation. The final release gate must approve the complete production path before release-facing text claims playable network support or removes the experimental/prototype warning.
