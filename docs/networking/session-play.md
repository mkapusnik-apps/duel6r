# First-release network play target specification

## Scope and authority

The product supports player-hosted and operator-configured dedicated sessions through the same encrypted client connection and optional Password procedure. NET-PASS-001–018 own common input, operator configuration and secret handling. TRU-PUB owns the common maintained EC-JPAKE channel and its unlocked first-contact limitation. Neither hosting kind requires a gameplay certificate frontend, certificate enrollment, pin, or trust prompt. NET-PUB replaces dedicated-hosting exclusions only for this extension. Player-hosted service ownership does not apply to dedicated participants. Both modes apply hosted solo and ongoing admission under NET-SOLO-001–006 and NET-ADM-001–016 while retaining compatibility, gameplay, ownership, readiness, results and recovery except for the explicit controller/service-lifecycle differences below. Local Play, directory channel origins and unrelated current-design structure remain unchanged. Target support does not establish implementation, live availability or release acceptance.

## Public dedicated pilot

A **session controller** is the first successfully admitted participant in a dedicated session. This participant has the existing host's match-control permissions but does not own the server process. A **pilot environment** is one independently configured operator service environment; it is not a required cloud staging or production deployment. The service clock supplies the existing host-session clock for dedicated sessions.

The dedicated service must support Linux x86-64 and the existing Linux ARM64 (AArch64) packaged target. Linux ARM64 support uses the package and runtime baseline in [raspberry-pi5.md](../platforms/raspberry-pi5.md). Secure ARM64 operation must satisfy PI5-003. Linux x86-64, Windows x86-64, Linux AArch64 including Raspberry Pi 5, and experimental Apple Silicon macOS 14+ and Intel x86_64 macOS 13 Ventura+ clients must join either hosting kind under their existing platform contracts. Dedicated Windows and macOS hosting remain excluded. Current Local Play and platform acceptance boundaries remain unchanged.

The service is a headless publishing variant of a hosted session: it prepares one ready empty session before first admission and publishes that session under the [directory contract](host-directory.md). The client uses an operator-supplied common-channel endpoint through Direct connect or a selected dedicated listing. The service may listen directly under the existing IPv4 listening policy without a certificate frontend or proxy. No gameplay domain, compiled gameplay endpoint, cloud provider, provisioning, or billable activation is selected by this contract. Current directory origins remain directory endpoints, not dedicated-gameplay defaults.

- **NET-PUB-001** Each pilot environment must provide at most one active session.
- **NET-PUB-002** Before first admission or directory publication, the service must prepare exactly one ready empty session with a nonzero session identity. The first authorized, compatible committed admission must use that same prepared and advertised identity.
- **NET-PUB-003** The service must assign session-controller authority to exactly that first admitted participant.
- **NET-PUB-004** Concurrent admission attempts must not create multiple sessions or multiple controllers.
- **NET-PUB-005** Later admitted participants must join the existing session as guests in its current authoritative lobby, immediate-play or Connected-waiting match state under NET-ADM-001–016.
- **NET-PUB-006** The controller must have the existing host permissions for match settings, roster order, match start, return to lobby, and session end.
- **NET-PUB-007** A guest must not acquire controller authority through a request, reconnect, controller departure, or service restart.
- **NET-PUB-008** After first committed controller admission, dedicated sessions must apply the same hosted 1–15 connected/valid/ready participant and owned-player Start conditions, NET-SOLO-001–006 and NET-ADM-001–016 as player-hosted sessions, retaining exact compatibility, authoritative gameplay and session-only results. Dedicated controller End/Leave/expiry remains session-ending under NET-PUB/HSL-PUB and takes precedence over ordinary roster-reduction solo rules.
- **NET-PUB-009** A confirmed controller Leave or End session must end the session for every participant.
- **NET-PUB-010** An unintentional controller disconnect must use the existing fixed 30-second reconnect reservation without transferring controller authority.
- **NET-PUB-011** Controller reservation expiry must end the dedicated session instead of transferring control or continuing without a controller.
- **NET-PUB-012** Guest departure and reconnect must retain the existing guest lifecycle behavior.
- **NET-PUB-013** Session end must discard session-only results and invalidate all session identities and reconnect credentials.
- **NET-PUB-014** After session cleanup, the service must prepare a fresh distinct ready empty session and its listing for a new first authorized participant. The ended identity must be invalid immediately, without waiting for directory removal or expiry.
- **NET-PUB-015** A service restart must not restore an ended session or its controller authority.
- **NET-PUB-017** Join setup must support an operator-supplied hostname or IPv4 endpoint and separate port through unbound Direct connect or a selected dedicated listing. Direct setup must use the common channel without a server-type selector. Browser-selected setup must retain its hosting kind, endpoint and expected nonzero session identity; it must not replace a selected endpoint or silently become a direct attempt.
- **NET-PUB-018** The application must not connect until the user requests Connect.
- **NET-PUB-019** The application must not fall back from a failed connection to another endpoint, session, legacy secure-channel profile, plaintext connection, or unlocked password attempt.
- **NET-PUB-020** Public connection, security checks, admission, clock calibration, and initial-state validation must share the existing single 10-second connection deadline.
- **NET-PUB-021** Dedicated session behavior must preserve offline Local Play and the current player-hosted journey, platform contracts, listening modes, directory origins, and host settings.
- **NET-PUB-023** Normal controller application shutdown must request session end; when the service cannot receive that request, the existing controller reservation expiry must end the session.
- **NET-PUB-024** A prepared empty dedicated session must have zero participants, zero players, no controller and no round. Its nonzero identity must remain the same through first committed admission, lobby, gameplay, results, reservations and same-session Return to lobby. Offers, listing metadata and client selection must grant no authority; exactly the first committed admission becomes controller and concurrent later committed admissions become guests.
- **NET-PUB-025** A prepared empty dedicated session with zero participants/players and no controller must not start a match. Only after committed controller admission may the service accept Start under the hosted connected, valid, ready and owned-player conditions in NET-SOLO-001. No extra solo confirmation is required.

End, controller expiry and restart must invalidate the old identity immediately. Cleanup precedes preparation/publication of a fresh distinct identity. Old and new directory rows may coexist after lost removal, but an old selected identity must be rejected before authority allocation, never redirected to the fresh session. An idle selected session may become lobby or first-round while setup is open; actual authority determines the admitted role and destination while the selected identity remains fixed. The service owns publication and its memory-only owner credential independently of the controller. Directory failure must not stop gameplay, direct joining or Local Play. A published dedicated endpoint must be valid DNS or concrete non-loopback unicast IPv4 with a valid separate port, never wildcard, directory origin or fictional local interface. Direct same-machine joining may use loopback. Both hosting kinds use the current player-hosted EC-JPAKE Password/No password channel without an outer certificate requirement. Unlocked first contact does not authenticate the server against an active intermediary. All stages share the single absolute 10-second attempt; no stage restarts the deadline. The controller cannot manage the operator password.

NET-PUB-016 and NET-PUB-022 are retired; no hard-coded gameplay hostname or production prefill is required. Retired identifiers must not be reused. The public security policy remains authoritative in [trust-and-abuse-limits.md](trust-and-abuse-limits.md). Dedicated service and confirmed interruption behavior remains authoritative in [host-lifecycle.md](host-lifecycle.md). [Network deployments](../distribution/network-packages.md) distinguishes this repository extension from live operation and the separately approved directory deployment.

### Deferred Windows graphical verification

For the unified client connection, the user owns manual native Windows graphical verification after merge and the subsequent nightly publication. This deferral covers the affected Windows dedicated Direct and Browse journeys, Password handling, confirmed controller and guest behavior, recovery, and End consequences under NET-PUB-017–021. These checks remain **deferred, not passed** until the user supplies actual results. Their absence does not block pre-review, feature-scope product acceptance, PR readiness, or merge. The functional criteria and eventual native graphical evidence remain required.

The user evidence must identify the published nightly artifact and immutable source revision, Windows target and display/input context, actual service endpoint/session, scenarios, and observations. Linux GUI results, Linux screenshots, Windows cross-compilation, and native headless/CLI checks must not be reported as native Windows graphical success. This deferral does not extend to unrelated Windows validation, waive a known defect, replace independent QA or the coordinated visual assessment, or establish full supported-platform acceptance. Mandatory native Windows/macOS/ARM64 checks run in Develop - Nightly after integration and must pass before nightly publication.

This document is the authoritative product target for issue [#28](https://github.com/mkapusnik-apps/duel6r/issues/28), a subtask of [#27](https://github.com/mkapusnik-apps/duel6r/issues/27). It defines approved first-release network-play scope and journeys, not implemented behavior. The current code remains an experimental scaffold with no playable network support, as documented in [`session-runtime.md`](../architecture/session-runtime.md). The enforced trusted-loopback/private-LAN deployment boundary and abuse limits are defined in [`trust-and-abuse-limits.md`](trust-and-abuse-limits.md).

The target network screens in [`docs/screens`](../screens/README.md) implement this product specification. Existing local behavior remains governed by [`OVERVIEW.md`](../OVERVIEW.md#local-play-and-shared-gameplay), which intentionally makes no network-support claim.

The authoritative player-hosted service lifecycle target is in [`host-lifecycle.md`](host-lifecycle.md).

The authoritative headless match target is in [`authoritative-match.md`](authoritative-match.md).

The canonical state-replication target is in [`state-replication.md`](state-replication.md).

The authoritative player-input target is in [`player-input.md`](player-input.md).

The authoritative responsiveness and recovery target is in [`responsiveness-and-recovery.md`](responsiveness-and-recovery.md).

The authoritative package, deployment, reinstallation, and rollback requirements are in [`network-packages.md`](../distribution/network-packages.md).

## Terminology and clock

- **Participant:** One admitted game instance. The host is one participant; every other participant is a guest.
- **Connected participant:** An admitted participant with a currently accepted transport connection.
- **Local player:** A player controlled from a participant's machine with that participant's person and control assignment.
- **Roster player:** One combatant in the authoritative session roster. Every roster player belongs to exactly one participant until removal.
- **Host:** The participant that creates the session, owns the authoritative server process, configures the match, and controls session progression.
- **Guest:** A participant admitted through the host's direct endpoint.
- **Endpoint:** A host address plus port. A guest directly enters a connectable host address or hostname.
- **Listening mode:** `Listen on all` binds IPv4 wildcard `0.0.0.0` on the selected port. Explicit mode binds each selected eligible local IPv4 address on that port.
- **Individual listening choice:** One eligible assigned IPv4 address on a local interface. An interface with multiple eligible addresses has multiple choices.
- **Lobby:** The pre-match and between-match state showing admission, connection, ownership, roster, readiness, and host settings.
- **Ready:** A participant's confirmation of the current configuration. Clearing mutations invalidate every participant's readiness.
- **Session:** The period from confirmed host startup until intentional host End session, host-local supervised service failure, or application shutdown.
- **Host session clock:** The authoritative monotonic clock used for connection, disconnect, reservation, expiry, and same-instant ordering decisions.
- **Supported release/content:** The exact network release ID and exact canonical gameplay-content manifest required by the host.

All normative deadlines and precedence rules in this document are evaluated on the host session clock. Downstream issues own transport, clock synchronization presentation, and implementation mechanics; they may not change the user-visible boundaries.

## Directory and admission authority

The [host directory contract](host-directory.md) owns listing and browsing for both hosting modes, their consistent Password/No password metadata and common optional password procedure. NET-ADM-001–016 below own ongoing admission and spawn eligibility in both modes; phase and admission availability remain independent. These requirements replace earlier blanket exclusions of browsing, passwords, public IPv4 endpoints and join-in-progress in downstream documents. LAN is the supported gameplay environment; other valid IPv4 connections are permitted without an Internet reachability or performance guarantee. Both hosting kinds use the same encrypted channel and disclosed first-contact limits under NET-PASS-010. The invitation concept, option and wire envelope are retired under NET-PASS-018. Directory metadata and listing-owner authorization grant neither gameplay endpoint trust nor controller/operator authority.

## First-release scope matrix

| Dimension | Supported target | Explicitly unsupported |
|---|---|---|
| Platforms | Linux x86-64, Windows x86-64, Linux AArch64/Pi 5 and experimental Apple Silicon macOS 14+ and Intel x86_64 macOS 13 Ventura+ clients join either hosting kind under their platform contracts; dedicated Linux x86-64 and Linux ARM64 packaged services | Dedicated Windows/macOS hosting; other targets; blanket hardware or verified-platform claims |
| Cross-platform play | Approved platforms using the same supported release and gameplay content; platform-specific acceptance boundaries apply | Other targets; blanket claims of verified interoperability |
| Network environments | Same-machine and LAN support; other valid IPv4 connections permitted; encrypted dedicated pilot | Guaranteed Internet reachability or performance, NAT traversal, relays, public-service safety claims |
| Connection method | IPv4 wildcard or explicit listening addresses; direct join; central mixed player-hosted/dedicated browser; operator-endpoint dedicated direct or bound join | Automatic LAN discovery, matchmaking |
| Hosting | Player-hosted authoritative session; public dedicated pilot under NET-PUB | Other dedicated deployment and host migration |
| Identity and access | Session-local participant identity; common encrypted EC-JPAKE channel and optional Password in both hosting modes; disclosed unlocked first-contact limitation | Authenticated unlocked server identity; mandatory gameplay certificates/pins; accounts, cloud identity, ranked identity; retired invitation admission |
| Lobby cardinality | 1–15 admitted participants and 1–15 roster players; a host-alone lobby is valid | Empty or over-capacity admitted lobby |
| Match start | 1–15 connected participants and 1–15 roster players; each participant owns at least one player; existing readiness and validity checks | Starting with a disconnected guest or an ownerless participant |
| Degraded match | One remaining roster player continues under hosted solo-round rules | Replacing an established outcome because of departure |
| Admission | Lobby, active rounds, and non-final round-end delays; immediate first-round spawn only strictly before its outcome, otherwise next eligible round | New admission during final round-end delay or final summary; spectators |
| Compatibility | Exact network release ID and canonical gameplay content | Cross-release or cross-content compatibility |
| Player visuals | Built-in visuals with synchronized selected-person colors, hair, and headband | Peer profile files, custom artwork/animations, scripts, and a separate profile selector |
| Results | Session-only network results retained until a new match starts or the session ends | Local statistics or Elo writes |

Lobby invariants are `1 <= admitted participants <= roster players <= 15`. Match start invariants are `1 <= connected participants <= roster players <= 15`, with every participant owning at least one player and every participant connected, valid, and ready. A started match continues with one remaining roster player under NET-SOLO-001 through NET-SOLO-006; that reduction alone is not an interruption.

These hosted rules apply to player-hosted sessions and dedicated sessions after committed controller admission. Prepared dedicated idle remains zero-player/controllerless with no Start. Dedicated controller End, Leave and expiry override ordinary solo continuation. Local Play SET-006/SET-007 and its two-player minimum remain unchanged.

Same-machine support means separate running instances communicating through the production transport. It does not wrap or alter the local-only Play journey.

## Host listening address

- **NET-HOST-IF-001** `NET-02` must provide a control labeled `Interface:` that opens a multiple-choice popup.
- **NET-HOST-IF-002** The popup must list IPv4 loopback and eligible assigned private or public unicast IPv4 addresses that are available on local interfaces.
- **NET-HOST-IF-003** Individual choices must not include wildcard, unspecified, multicast, link-local, unassigned, network, or broadcast addresses.
- **NET-HOST-IF-004** Each opening of the Network journey from Local Play must enable `Listen on all` by default.
- **NET-HOST-IF-005** The application must retain the listening mode and explicit selected set with the other host setup during the Network journey.
- **NET-HOST-IF-006** Explicit mode must use the selected set without substituting another address or falling back to wildcard mode.
- **NET-HOST-IF-007** Before explicit startup, the application must validate every selected address against current local interface information.
- **NET-HOST-IF-008** If an explicit selected address is no longer eligible, the application must keep `NET-02` editable and require the host to correct the selection.
- **NET-HOST-IF-009** Selecting a listening address must not change a host interface, route, firewall, Docker network, port forwarding, or other network infrastructure.
- **NET-HOST-IF-010** The Port field must keep initial focus in editable `NET-02`.
- **NET-HOST-IF-011** `Interface:` must follow Port in the keyboard and controller focus order.
- **NET-HOST-IF-012** Local interface enumeration must not discover or list another host or session.

- **NET-HOST-IF-013** The popup must provide a checkbox labeled `Listen on all` and a checkbox for each individual choice.
- **NET-HOST-IF-014** While `Listen on all` is enabled, individual choices must appear checked and disabled.
- **NET-HOST-IF-015** Wildcard startup must delegate interface coverage to the operating system and must not depend on successful individual-address enumeration.
- **NET-HOST-IF-016** The first switch to explicit mode in a Network journey must select every currently eligible individual choice.
- **NET-HOST-IF-017** Explicit mode must let the host independently select or clear each individual choice.
- **NET-HOST-IF-018** An empty explicit selected set must block Start session in editable `NET-02`.
- **NET-HOST-IF-019** Returning from wildcard mode to explicit mode must restore the explicit selected set after its first initialization.
- **NET-HOST-IF-020** After explicit-set initialization, a newly available address must remain unselected until the host selects it.
- **NET-HOST-IF-021** An unavailable selected address must remain identifiable as an invalid selection until the host clears it or it becomes eligible again.
- **NET-HOST-IF-022** Reopening the Network journey from Local Play must discard the prior listening mode and explicit selected set.
- **NET-HOST-IF-023** Changing a popup checkbox must update retained setup without starting a service.
- **NET-HOST-IF-024** Closing the popup must retain checkbox changes.

Wildcard mode covers current and later IPv4 interfaces according to operating-system behavior. Individual checkmarks in wildcard mode show coverage, not an explicit bind set. Enumeration failure must not disable `Listen on all`. Explicit mode has no automatic expansion after initialization. The selected port applies to every selected address. [HSL-IF-004](host-lifecycle.md) owns all-or-nothing startup. [NET-DIR-017 through NET-DIR-020](host-directory.md) own the advertised connectable endpoint. Neither mode guarantees Internet reachability or security.

## Ownership and configuration

- The host starts and owns the player-hosted authoritative session and direct endpoint.
- The host configures mode, level or rotation, rounds, other approved match settings, and authoritative roster order.
- Each participant configures only its own local persons and controls and must own at least one roster player while admitted.
- The lobby labels each participant's role, connection state, readiness, owned players, and authoritative roster positions separately.
- Host-owned settings are read-only for guests. Participant-owned player controls are editable only by that participant.
- Every gameplay action and state transition is validated and applied by the authoritative host simulation.

- **NET-OWN-001** Each participant must select its local player count before host startup or guest connection begins.
- **NET-OWN-002** Admission must commit the participant's exact ordered player identities and ownership.
- **NET-OWN-003** The set of player identities owned by an admitted participant must remain unchanged while that participant remains admitted.
- **NET-OWN-004** An admitted participant must not add, remove, or transfer an individual player slot in `NET-04`.
- **NET-OWN-005** An admitted participant may change the person or local control assigned to one of its existing player slots in `NET-04`.
- **NET-OWN-006** A change under NET-OWN-005 must not change that slot's player identity or owner.
- **NET-OWN-007** A host roster-order change must not change a player identity or owner.
- **NET-OWN-008** Intentional participant Leave or authoritative reservation expiry must remove all player slots owned by that participant.
- **NET-OWN-009** A removed player identity must not be reused during the session.

### Team setting preferences

- **NET-SET-001** The network lobby must preserve the host's Team setting preferences across mode changes according to `SET-042` and `SET-043` in [Match setup](../match/setup.md).
- **NET-SET-002** When Deathmatch or Predator is selected, the authoritative match settings must apply no teams and no Friendly Fire.
- **NET-SET-003** When the host selects Team deathmatch again, the authoritative match settings must apply the retained Team setting preferences.

Preference retention does not change host-only setting permissions or readiness invalidation.

## Lobby, readiness, and admission

- A host-alone lobby with one or more host-owned players is valid and may Start when the existing validity and readiness checks are satisfied; no solo confirmation is required.
- Start must remain disabled until every admitted participant, including the host, is connected, valid, ready, and owns at least one player. Once a newcomer readies, an unchanged existing participant does not need to confirm again.
- In an initial or post-match lobby in either hosting kind, successful admission must preserve every existing participant's readiness. The newcomer starts `Not ready`.
- Changing a person, control, host match setting, or roster order in `NET-04` clears every participant's readiness.
- A participant must add or remove local player slots before host startup or guest connection begins.
- An admitted guest declared disconnected remains admitted as `Reconnecting`. Its prior Ready value is retained, but Start is blocked with `Waiting for <participant> to reconnect`.
- A successful reconnect restores the retained Ready value unless another readiness-clearing mutation occurred after disconnect.
- Reconnect expiry or intentional Leave removes the participant and players and clears every remaining participant's readiness.
- New admission must follow NET-ADM-001 through NET-ADM-016.

### Ongoing admission and spawn eligibility

Match phase and admission availability are independent. A started match may remain Open; a final outcome closes admission before its final delay and summary.

- **NET-ADM-001** The host must permit new admission in the lobby, all active rounds, and non-final round-end delays, subject to existing password, compatibility, capacity, and ownership checks.
- **NET-ADM-002** The host must close new admission when it establishes the final-round winner or no-winner outcome, before the final round-end delay.
- **NET-ADM-003** An admission must commit strictly before the final outcome to succeed. At an equal host-clock instant, an outcome or round start takes precedence over admission. At the first non-final outcome, admission remains available but immediate first-round spawn is no longer eligible.
- **NET-ADM-004** The host must keep admission closed through the final round-end delay and final summary, including a one-round match. Later active rounds and non-final delays remain open.
- **NET-ADM-005** Returning to the lobby, including after an approved interruption, must reopen admission under the existing lobby checks.
- **NET-ADM-006** An ongoing admission must append all selected players as one admission without exceeding 15 participants or 15 roster players. It must preserve existing player identities, ownership, roster order, teams, and state.
- **NET-ADM-007** Admission committed strictly before the first-round outcome must spawn each new player immediately with normal initial life, air, random enabled weapon, ammo, protection, and spawn indicators. Other ongoing admissions must use that normal initialization exactly once at their eligible round start under NET-ADM-013. Placement must use the applicable arena and Team starting area; it does not guarantee safety from hazards.
- **NET-ADM-008** Immediate first-round arrival must keep the existing Predator; each arriving Predator-mode player enters as a non-predator with normal non-predator initial ammo. New Team players use appended roster positions without changing existing teams. At an eligible new-round start, the normal mode initialization applies to the participating roster.
- **NET-ADM-009** Admission must not restart the round, reset other players, rewind world state, or restart water or sudden-death timers. Newly spawned players participate in combat and winner evaluation under NET-SOLO-001 through NET-SOLO-006. An established sudden-death state remains active; waiting players must not affect it.
- **NET-ADM-010** New players receive statistics only for rounds they actually participate in. A completed round counts as played only after that player spawns in it; survival time begins at spawn. Waiting accrues no statistics or results. Never-spawned players must have no match-participation result rows. Results retain stable identities and actual round membership.
- **NET-ADM-011** A new guest must receive confirmed ownership, valid clock calibration, and a complete current authoritative snapshot within the existing connection deadline. Admission during gameplay enters `NET-05`, either immediately participating or `NET-05-waiting-for-next-round`, not a false lobby or spectator state. Lobby admission enters `NET-04`. No second match-start readiness vote may pause or restart gameplay.
- **NET-ADM-012** Reconnect preserves current reserved state and spawn eligibility; it must not spawn a waiting player early or duplicate a spawn. New admission must not grant control of reserved or existing identities. This release does not add accounts or cross-connection person authentication.
- **NET-ADM-013** An admission committed at or after the first-round outcome waits for the first round start strictly after its admission. Admission during a later active round or non-final delay uses the same rule. A round start at the same instant is not eligible.
- **NET-ADM-014** Waiting players retain admitted identity, ownership, and capacity but have no active body, gameplay input, damage, pickups, winner eligibility, survival time, or results in the current round. Replication must distinguish Waiting from living, dead, and removed players.
- **NET-ADM-015** At the eligible round start, each nonremoved waiting player must spawn exactly once through normal round initialization with all pending and retained input cleared. A reserved disconnected player spawns under existing no-input reservation rules. Leave or expiry cancels pending spawn; reconnect cannot bypass eligibility.
- **NET-ADM-016** Admission during a final active round after the immediate first-round window may succeed as waiting, but must not create an extra round. Final outcome closes further admission. Never-spawned players preserve their admitted ownership into the following lobby without match-participation results.

### Hosted solo-round rules

- **NET-SOLO-001** Hosted Start accepts 1–15 connected participants and roster players under the existing ownership, validity, and readiness checks. Local Play's minimum-player rule is unchanged.
- **NET-SOLO-002** Opposition uses spawned, nonremoved current-round membership, including dead players and disconnected reserved players. Deathmatch requires at least two such players; Predator requires the Predator and at least one non-predator; Team deathmatch requires at least two represented teams. Waiting and removed players are excluded.
- **NET-SOLO-003** Without opposition, the round stays playable and must not automatically award a victory to the surviving player or team. Normal simulation, hazards, timers, and input continue. When opposition exists, normal mode winner rules apply.
- **NET-SOLO-004** With no living current-round players, the service establishes a completed `No winner` round without victory, including when Leave or expiry removes the last living player. Waiting players do not prevent that outcome. The normal round-end delay and configured round limit apply.
- **NET-SOLO-005** Before an outcome is established, removal that eliminates opposition returns the current round to solo rules. Reducing the roster to one does not interrupt the match. An already established outcome is immutable.
- **NET-SOLO-006** Every new round reevaluates opposition from its spawned nonremoved membership; eligible waiting arrivals can establish opposition. Admission alone must not count as participation before spawn.

## Compatibility contract

The [admission contract](admission.md) owns the exact [release identity](admission.md#admission-version-and-release-contract), [gameplay-content manifest](admission.md#canonical-gameplay-content-manifest), and [rejection copy](admission.md#initial-outcome-identifiers-and-copy). The [authoritative match contract](authoritative-match.md#network-script-policy) owns script exclusion.

## Default network visuals

The **default network visual set** is the built-in player artwork, animation mapping, entity-resource mapping, and background-selection behavior for network play. Player artwork uses the accepted selected-person appearance below; it is not a single monochrome palette.

The **base appearance** is the selected person's resolved colors, hair style, and headband setting before Team or temporary gameplay overrides. The initiating participant's client resolves its own selected persons using `PER-006`–`PER-010` in [OVERVIEW.md](../OVERVIEW.md#local-play-and-shared-gameplay). Receiving clients do not resolve those persons against their own profiles.

The **eligible background list** is the stable ordered list of locally available built-in backgrounds that can satisfy the existing fallback behavior in `LIF-009`.

- **NET-VIS-001** First-release network setup must let each participant select local persons and controls.
- **NET-VIS-002** Network setup must keep existing person and control selection without a separate profile selector, editor, preview, or profile column.
- **NET-VIS-003** Each client must use the default network visual set for every player in a network match.
- **NET-VIS-004** A client must derive each player animation and entity visual from replicated canonical state and the default network visual set.
- **NET-VIS-005** A client must not run a second gameplay simulation to derive network presentation.
- **NET-VIS-006** The same supported release and replicated canonical state must select the same player animation and entity visual on each client.
- **NET-VIS-007** Every client must render each player's accepted base appearance using the built-in artwork. A receiver's local profiles must not replace that appearance or select different artwork or animations.
- **NET-VIS-008** The default network visual set must apply authoritative Team colors, Predator opacity, invisibility, and other replicated visual gameplay states. The `shit thrower` temporary effect must use the existing local brown appearance while active and restore the applicable base/Team appearance when it ends or resets. Its duration, slowdown, and opacity behavior must remain unchanged.
- **NET-VIS-009** A missing, changed, or additional profile or cosmetic asset must not block admission.
- **NET-VIS-010** A client must not load a peer-selected profile, file, or script as a network-visual fallback.
- **NET-VIS-011** If a client cannot load a required default network visual resource, the client must not start network play and must retain the existing required-resource failure behavior.
- **NET-VIS-012** A client must use the level's named background when that background is locally usable.
- **NET-VIS-013** When the level has no locally usable named background, the client must select one background from the eligible background list by a deterministic pseudo-random mapping.
- **NET-VIS-014** The mapping in `NET-VIS-013` must use only the replicated session, match, round, and level logical identities and the eligible background list.
- **NET-VIS-015** Equal identities and equal eligible background lists must select the same fallback background on each client of the supported release.
- **NET-VIS-016** The mapping must give each background in an eligible background list a selection opportunity as the identity inputs change.
- **NET-VIS-017** The fallback selection must remain presentation-only and must not use the authoritative gameplay seed, change canonical state, require a replicated background field, or load peer content.

### Selected-person appearance ownership and lifetime

- **NET-VIS-018** The initiating client must resolve a base appearance once when it configures a selected local player: use the person's exactly matched local profile, or the existing randomized skin when no profile matches. It must retain that resolved value through retries of the unchanged configuration. Missing or malformed required local profile files retain the existing local resource-failure behavior; this extension adds no profile repair flow.
- **NET-VIS-019** Only the participant that owns a player slot may supply its base appearance, together with that slot's person selection. The service must validate and retain exactly one accepted base appearance per admitted player identity. Host roster composition must preserve each owner's supplied appearance; a host or dedicated service must not resolve remote names against its own profiles or replace another owner's appearance.
- **NET-VIS-020** Appearance values must be limited to the ten existing configurable body-part RGB colors (hair top/bottom, body inner/outer, hand inner/outer, trousers, shoes, face, and headband), the existing Normal/None/Short hair choice, and a boolean headband setting. Each RGB channel must be an integer from 0 through 255; base colors must be opaque. Headband outline/shading must follow the unchanged local rules. Appearance data must not contain a profile/resource identity, path, filename, script, custom asset, or participant-selected opacity, geometry, or animation.
- **NET-VIS-021** A permitted `NET-04` person replacement must resolve a new base appearance and apply the person and appearance atomically, preserving player identity and owner and clearing readiness under the existing rules. A no-op selection, control-only edit, host roster reorder, match-setting change, or local profile-file change must not reroll or replace an accepted base appearance. There is no independent post-admission appearance-edit action.
- **NET-VIS-022** The service must keep accepted base appearances through rounds, waiting admission and eligible spawn, disconnect reservations, reconnect, resynchronization, summaries, and same-session Return to lobby/new match until an accepted person replacement or player removal. Waiting appearance is retained without creating a body. Team overrides follow `MOD-TM-003`–`MOD-TM-004` after base selection; authoritative mode/team changes do not overwrite the stored base. Transient effects reset under existing round rules. Removal/session end discards the service's appearance state; it must not write local profiles or saves.
- **NET-VIS-023** Missing, incomplete, out-of-range, or otherwise invalid appearance data must not be committed, clamped, independently randomized, or silently replaced by a default. An invalid initial proposal uses the existing `malformed-request` outcome before allocation; invalid or unauthorized post-admission proposals follow existing connection-policy handling without applying the proposed edit. Invalid replicated appearance follows `REP-065`–`REP-067`, retaining the last complete accepted state. A valid absent-profile randomized appearance is not invalid data or a cosmetic compatibility mismatch.
- **NET-VIS-024** Full snapshots and equivalent incremental state must retain the same accepted appearance for every current player slot, including waiting slots, and restore the same current gameplay appearance after recovery. Clients must not upload a newly resolved appearance on reconnect or use receiver profiles as fallback. Appearance selection and presentation must not consume authoritative gameplay randomness, alter simulation/results, enable optional scripts, or change sound/background policy.

This extension covers only the bounded appearance values in `NET-VIS-018`–`NET-VIS-024`. It overlaps the colors/hair/headband consistency goal in issue #84; custom assets, profile transfer, new selection UI, accounts, and scripts remain outside scope. Wire encoding, schema/version constants, and release-ID publication remain implementation-owned under the [compatibility contract](admission.md#admission-version-and-release-contract).

## Timing, failures, and precedence

### Host startup

- Host startup has a 10-second deadline on the host session clock from Start session activation.
- Success requires confirmed listener/session readiness strictly before the deadline. At or after 10 seconds, startup fails and no listener may remain.
- Cancel before success returns to editable `NET-02`, retains endpoint and local-player setup, and leaves no listener or session.
- A specific confirmed startup failure is shown instead of a generic timeout when known before the deadline.
- Issue #31 defines exact supervision states, startup outcomes, Retry rules, cleanup, and fixed copy without changing these boundaries.

### Guest connection

Initial snapshot references mean the current authoritative lobby or match state under NET-ADM-011. The common encrypted channel and password exchange share the same absolute connection deadline under NET-PUB-020; no stage restarts it.

- Hostname/address and port validation remains inline in editable `NET-03`; invalid input does not begin the connection clock.
- A connection attempt has one 10-second total deadline. It covers resolution, transport connection, compatibility, capacity, host admission, clock calibration, and current initial snapshot validation.
- Production success must include exact final confirmation, valid host-clock calibration, and one complete current lobby or match snapshot, including waiting ownership when applicable.
- The guest must receive all three success inputs strictly before the deadline. It may validate queued predeadline inputs after the deadline without starting or awaiting a new exchange.
- Missing calibration or another success input at the deadline must produce `Connection timed out.` unless a higher-precedence result was established first.
- A frame received at or after the deadline cannot replace timeout or a complete valid predeadline result.
- Cancel returns to editable `NET-03` and retains endpoint and local-player setup.
- `NET-08` Retry repeats the same retained attempt when still valid; Edit setup returns to editable `NET-02` or `NET-03` with permitted setup retained. The [exit destination](../screens/network-failure.md#exit-and-contextual-return) depends on the failure's origin.

### Initial admission precedence and fixed copy

User Cancel and local inline validation take precedence before any host or transport result. Once a valid request reaches the host, the host evaluates the first applicable admission result in this fixed order:

1. malformed request — `Connection request rejected.`;
2. trust or authorization rejection — `Connection not authorized.`;
3. release mismatch — `Network release mismatch. Use the same supported game release as the host.`;
4. invalid gameplay-content manifest — `Gameplay content manifest is invalid. Use the host's exact supported gameplay content.`;
5. gameplay-content mismatch — `Gameplay content mismatch. Use the host's exact supported gameplay content.`;
6. new admission closed under NET-ADM-002 — use the fixed final-admission-closed reason owned by [compatibility and admission](admission.md#initial-outcome-identifiers-and-copy), without a first-round cutoff claim;
7. capacity reached — `Session is full.`;
8. other host policy rejection — `Host rejected the connection.`;
9. success.

The host stops at the first applicable result. A complete valid rejection received before the deadline takes precedence over a later generic transport symptom.

A complete valid production success received before the deadline has the same precedence. Final confirmation alone is not complete production success.

Without a complete result, initial connection outcomes use this order:

1. name-resolution failure — `Host name could not be resolved.`;
2. unreachable or refused connection — `Host unreachable.`;
3. reset or closed transport before a complete admission response — `Connection ended before admission completed.`;
4. no complete result at the deadline — `Connection timed out.`

All copy is fixed and non-disclosing. It never interpolates a peer-supplied release ID, manifest path, credential, policy value, payload, or other untrusted value.

### Reconnect outcome precedence

Player-hosted sessions have no guest-observable unexpected host-termination signal. Dedicated terminal notices follow HSL-PUB. In either mode, loss of contact, silence, connection refusal, unreachable host, reset, timeout, host crash, host-machine loss, listener loss, temporary transport failure, or no response is ambiguous. None proves session end. Every such outcome keeps the participant in `NET-07` and permits retries against the original fixed 30-second deadline.

When reconnect outcomes compete, apply this fixed precedence:

1. valid intentional host End session notice accepted through the current established session → host-ended `NET-09`;
2. accepted reconnect strictly before the deadline → current authoritative prior state;
3. terminal reconnect rejection → `NET-08` with Retry disabled;
4. retryable ambiguous failure → remain in `NET-07` against the unchanged deadline;
5. deadline expiry → `NET-08` with `Reconnect time expired. The session could not be restored.` and Retry disabled.

Terminal reconnect rejection means an authoritative response establishes an invalid or expired reconnect credential, missing reservation or removed participant, or compatibility/trust rejection. Its fixed non-disclosing copy is one of:

- `Reconnect authorization failed. This session cannot be restored.`;
- `Reconnect reservation is no longer available. This session cannot be restored.`;
- `Network release mismatch. This session cannot be restored.`;
- `Gameplay content mismatch. This session cannot be restored.`

Reconnect authorization checks do not disclose whether a reservation, participant, or credential exists. A failed/wrong/all-zero credential or wrong session, participant, or reservation scope leaves the valid reservation and its original deadline unchanged; only the offending connection closes under rate policy. Successful consume invalidates before restoration and replay fails. Expiry, participant removal, session end, explicit cancellation, and correctly scoped replacement invalidate the credential; replacement invalidates the old credential before a replacement can become usable. Every credential/scope failure uses exactly `Reconnect authorization failed. This session cannot be restored.`

No isolated guest state may claim that the host ended the session or that players were removed without a valid host-end notice accepted through the current established session or an authoritative terminal rejection.

The host application's local supervisor may detect that its own hosted service stopped unexpectedly. That host-only observation routes the host application to `NET-08` with exactly `Hosted session stopped unexpectedly.` It is never transmitted, inferred, or reused as evidence of host end for guests; isolated guests remain in `NET-07` until terminal rejection or deadline expiry.

## User journeys and destinations

### Host and startup

1. `MENU-01` → `Network (F2)` → `NET-01` → Host → editable `NET-02`.
2. Start session shows truthful pending state for at most 10 seconds.
3. Cancel → editable `NET-02` with setup retained and no listener.
4. Confirmed success → `NET-04`; specific failure or timeout → `NET-08`.

### Join

1. `NET-01` → Join → `NET-10` → Direct connect or eligible browser selection → editable `NET-03`.
2. Inline-invalid endpoint remains in `NET-03`; valid Connect starts the 10-second attempt.
3. Cancel → editable `NET-03` with endpoint and local-player setup retained.
4. Confirmed admission → current authoritative `NET-04` or `NET-05` under NET-ADM-011; failure → `NET-08` with the applicable recovery actions above.

### Lobby, match, summary, and return

1. Valid admitted participants may change the person or control for an existing owned player slot in `NET-04`. They must not add, remove, or transfer an individual player slot. Every permitted configuration change clears readiness.
2. Start is enabled only when all match-start cardinality, ownership, connection, compatibility, and readiness requirements hold.
3. Start enters authoritative shared-arena `NET-05`; NET-ADM-001 through NET-ADM-005 control admission.
4. Normal completion enters `NET-06`; host Return to lobby moves connected participants to `NET-04` with readiness cleared.
5. Session-only result rows remain visible in summary and lobby until a new match starts and clears them or the session ends.
6. An approved interruption returns connected participants directly to `NET-04`. It does not enter `NET-06`.

### Explicit cancel, leave, and end actions

- Guest departure from `NET-04` requires the [lobby confirmation](../screens/network-lobby.md#navigation-and-significant-variants). Confirm → guest `MENU-01`; Cancel → current lobby.
- Guest `Leave session` during `NET-05` requires confirmation: `Leave session? Your players will be removed immediately and the match will continue without reconnect.` Confirm → guest `MENU-01`; Cancel → active match.
- Guest `Leave` from `NET-06` uses the lobby consequence copy and destination.
- Guest `Leave session` in `NET-07` requires `Leave session? Your reserved players will be removed now and reconnect will stop.` Confirm → `MENU-01`; Cancel → reconnect continues against the unchanged deadline. The [dedicated controller's reconnect action](../screens/network-reconnect.md#public-pilot-functional-contract) retains its own confirmation and End semantics.
- Host End in `NET-04`, `NET-05`, or `NET-06` requires `End session for everyone?` Confirm → host `MENU-01`; guests that accept the valid notice see blocking `NET-09`. Cancel → current state.
- Only a valid intentional host End session notice accepted through the current established session shows guest `NET-09`. Its [exit action](../screens/network-host-ended.md) returns directly to `MENU-01`.
- Back from `NET-01` → `MENU-01` without changing local setup or starting a network service. Only explicit [main-menu Network entry](../screens/network-entry.md#entry-actions-and-outcomes) opens `NET-01`.

## Guest disconnect and reconnect

- The host declares a guest disconnected at host clock time `D`; the reservation begins at `D` and has deadline `D + 30 seconds`.
- A reconnect is accepted only when the host accepts restored identity and transport strictly before `D + 30 seconds`. At or after the deadline, the reservation expires.
- Displayed seconds are `ceil(deadline - now)` while positive. The active reconnect state therefore shows `30` through `1`, never active `0`.
- Repeated attempts use the original deadline and never extend or restart it.
- After a successful restore, a later newly declared disconnect creates a new reservation and new 30-second deadline.
- Successful reconnect restores only the current authoritative lobby, match, or summary state; it never rewinds or makes an older snapshot current.
- During an active round, simulation, timers, hazards, connected inputs, combat, scoring, solo/winner rules, and round progression continue. Spawned reserved players receive no input, remain valid targets, and count as current-round membership. Reserved waiting players remain waiting until their eligible start and have no body or current-round winner role.
- Normal damage, death, score, and winner rules apply during reservation.
- Retryable resolution, refusal, unreachable, reset, temporary transport, and no-response outcomes remain in `NET-07` for the full remaining reservation. Terminal outcomes follow the fixed precedence above.

## Lifecycle-specific atomic removal

At each host session clock instant, applicable confirmed intentional leaves and authoritative reservation expiries form one atomic removal batch. Removal itself adds no kill, death, assist, penalty, or other combat statistic. Intentional host End session takes precedence over every removal batch and discards session results. A host-local supervised service failure also ends host processing and discards the host's session result without creating a guest-observable host-end signal.

- **Lobby:** Remove the batch, label departed rows in any retained result, and clear every remaining participant's readiness. Do not evaluate a winner. The retained completed result remains until a new match starts or the session ends.
- **Active round:** Remove the batch, then perform exactly one evaluation under NET-SOLO-002 through NET-SOLO-005 if no outcome exists. One remaining roster player continues under solo rules; waiting players do not supply opposition. An established outcome remains unchanged.
- **Non-final round summary:** Preserve the completed round outcome. After the batch, continue to the next round with one or more roster players and reevaluate opposition at its start. A reduction to one does not produce an interrupted result.
- **Final summary:** Never reevaluate or replace the completed match outcome because of departure. Remove the batch and retain the completed result with affected participant/player rows labeled `Departed`.

An isolated guest reaching its local deadline enters `NET-08`; it does not claim authoritative removal or host end. Only a running host applies authoritative expiry batching on its own session clock.

## Session-only result lifecycle

`NET-06` uses the [common final-screen presentation](../screens/overlay-game-over.md#common-final-screen-contract) under `SUMMARY-VIEW-001`–`SUMMARY-VIEW-007`. Shared appearance and ranking presentation do not change the result meanings, permissions, retention, or persistence rules below.

- Authoritative network results are labeled `Session only` and never write local statistics, Elo, people, profiles, or saves.
- Result state, match outcome, last completed-round outcome, and cumulative rankings are distinct values.
- For a completed result, the match outcome equals the configured final round outcome.
- For an interrupted result, the match outcome is `No winner`.
- An interrupted result keeps its last completed-round outcome when one exists.
- An interrupted result with no completed round has no last completed-round outcome.
- Cumulative rankings include only completed rounds. A ranking leader is not a match champion.
- `NET-06` shows the completed match's cumulative scoreboard. The following `NET-04` lobby shows the [compact retained scoreboard](../screens/network-lobby.md#retained-result).
- An interrupted result appears in the following `NET-04` lobby and does not appear in `NET-06`.
- Displaying the compact scoreboard must not change the authoritative result or the data retained and replicated under the [headless result contract](authoritative-match.md#session-only-result) and [REP-017](state-replication.md#session-lobby-and-match-state).
- A participant or player that leaves after results exist remains in those rows and is labeled `Departed`.
- **NET-RES-001** Each retained round outcome and match outcome must preserve its complete winner identities after participant or player removal.
- **NET-RES-002** Participants must be able to read every scored row's complete display name and score values in the retained `NET-04` scoreboard, including supported maximum-length names. Equal display names must not merge distinct scored rows.
- Starting a new match clears the prior retained result before the new match begins; results are not accumulated as persistent history.
- Intentional host End session, host-local supervised service failure, or application shutdown discards the host's session result set. An isolated guest does not infer that discard from transport failure.
- Interrupted matches do not create a persistent or locally recoverable result.

## Local-only preservation

- `Play (F1)` remains the existing local-only journey and starts no listener, server, client connection, or other network service.
- Local Play starts and completes without network availability.
- `Network (F2)` is distinct and must not replace, wrap, or redirect local Play.
- Network configuration, readiness, results, failures, and participant state do not mutate local persistent data.
- This specification does not add network behavior to [`OVERVIEW.md`](../OVERVIEW.md#local-play-and-shared-gameplay).

Local independence does not require a separate renderer appearance or final-screen design. Common arena and final-screen presentation follow `PRES-ARENA` and `SUMMARY-VIEW` in the [screen contracts](../screens/README.md#common-arena-and-final-result-presentation), without making Local Play a network session.

## Non-goals and explicit boundaries

- Guaranteed Internet play, NAT traversal, relays, firewall automation, automatic LAN discovery, or matchmaking.
- Accounts, cloud identity, ranked networking, network Elo, or persistent network statistics.
- Dedicated-server operation outside the approved pilot, host migration, new admission after the final-round outcome, or spectators.
- A guest-observable unexpected player-host termination signal. Dedicated terminal notices follow HSL-PUB; transport loss alone remains ambiguous in both modes.
- Cross-release or cross-content compatibility.
- Compatibility checks for presentation-only assets, local persistence, local controls, or documentation.
- Profile files, custom skin/animation assets, profile scripts, and a separate network profile selector; appearance values are limited to NET-VIS-018–024.
- Changes to existing local-only Play behavior.
