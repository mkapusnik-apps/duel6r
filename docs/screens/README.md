# Screen inventory

This inventory is authoritative for product screens and materially distinct full-screen visual states.

`NET-02` owns IPv4 wildcard and explicit multiple-address host setup. Its functional states are `NET-02-listen-all`, `NET-02-listen-explicit`, `NET-02-listen-empty`, `NET-02-listen-invalid`, and `NET-02-listening-popup`, defined in [network-host-setup](network-host-setup.md). They add no full-screen identity. [NET-HOST-IF-001 through NET-HOST-IF-024](../network-play-first-release.md#host-listening-address), [HSL-IF-001 through HSL-IF-005](../network-host-service-lifecycle.md), and [NET-DIR-017 through NET-DIR-020](../network-host-directory.md) govern selection, startup, and concrete endpoint publication. UX owns current unified host-settings presentation in [NET-02](../design/screens/NET-02.md). `NET-04` consumes existing publication-unavailable feedback; `NET-08` consumes existing startup errors. Neither requires a new screen identity.

The experimental macOS target enters `NET-01` from `Network (F2)` by pointer or F2 under [the macOS network contract](../macos.md#network-entry). `MENU-01-MAC-LOCAL` and `MENU-02-MAC-LOCAL` are retired historical-only states. No screen is added; the main-menu wireframes and unrelated message variants remain unchanged. Native automated network acceptance is mandatory after integration in `Develop - Nightly` and gates nightly publication, not pre-review, merge, or advancement of `sanity`. Actual Mac GUI, live cross-OS gameplay, and visual verification follow the deferred boundary in [macos.md](../macos.md#acceptance-boundaries). [NET-01 presentation](../design/screens/NET-01.md) owns the compact modal and removal of explanatory text. Apple Silicon macOS 14+ may join either hosting kind; dedicated hosting remains excluded.

The current target uses hosted solo Start and ongoing admission with common Password, mixed directory and bound selection. NET-PASS-001–018 and NET-PASS-AC-001–005 own both hosting kinds' Password and common unlocked first-contact limitation. TRU-PUB owns their single current player-hosted EC-JPAKE channel without a gameplay certificate frontend, PROXYv2 requirement, pin, or trust prompt. `NET-03` removes the Direct service-type selector; `NET-10` permits dedicated joining on all supported client platforms. NET-ADM-001–016 and NET-SOLO-001–006 own immediate first-round versus next-eligible-round spawn, opposition and final closure in both hosted variants after dedicated controller commitment. `NET-05-waiting-for-next-round` is Connected admitted ownership without an owned actor, not lobby or spectator mode. `NET-10` retains dedicated idle/reserved context and bound NET-03 setup; its Mac/Pi dedicated-unsupported state is retired. No new full-screen ID, workflow dialog or generic widget is introduced. UX owns presentation, exact affected SVGs and the coordinated matrix; historical evidence is not relabeled.

Historical acceptance and artifacts retain their original checkpoint and scenario. They do not establish acceptance of the reconciled candidate's changed entry, setup, admission, security, role, or recovery paths. Team must supply affected-criterion evidence for the frozen candidate under the applicable acceptance timing. Unchanged behavior may reuse evidence with its original provenance and an impact assessment. The affected unified-connection Windows dedicated graphical journey in NET-PUB-AC-006 follows the explicit [user-owned post-merge/nightly deferral](../network-play-first-release.md#deferred-windows-graphical-verification), separately from the directory feature's distinct-endpoint deferral. It remains deferred, not passed, and does not block feature readiness or feature-scope acceptance. Native automatic checks remain mandatory in Develop - Nightly after integration and before publication.

## Public dedicated pilot functional states

The public pilot uses the existing screen IDs. Its canonical behavior is in [network-play-first-release.md](../network-play-first-release.md), [network-trust-and-abuse-limits.md](../network-trust-and-abuse-limits.md), and [network-host-service-lifecycle.md](../network-host-service-lifecycle.md). The functional public-mode sections in the screen documents govern these variants. Earlier LAN-only copy and representative screenshots do not establish acceptance of public variants. Existing layout notes remain read-only UX context for this extension; UX owns revised presentation in `docs/design`.

| Screen | Functional state IDs | Functional coverage |
|---|---|---|
| `NET-01` | `NET-01-PUBLIC-ENTRY` | Public Join and preserved player-hosted Host and browser entry |
| `NET-03` | `NET-03-PUBLIC-EDIT`, `NET-03-PUBLIC-CONNECTING`, `NET-03-dedicated-selected` | Common unbound Direct or selected locked hosting/protection/endpoint/expected identity, common optional Password, cancellation; no service-type selector |
| `NET-10` | `NET-10-dedicated-idle`, `NET-10-dedicated-reserved` | Prepared ready empty session and authoritative reservation occupancy/capacity; same platform eligibility for either hosting kind |
| `NET-04` | `NET-04-PUBLIC-CONTROLLER`, `NET-04-PUBLIC-GUEST` | Authoritative controller assignment and permissions |
| `NET-05`, `NET-06` | `NET-05-PUBLIC`, `NET-05-waiting-for-next-round`, `NET-06-PUBLIC` | Hosting-aware active/Connected-waiting match, solo presentation and summary actions |
| `NET-07` | `NET-07-PUBLIC-RECONNECT` | Guest or controller reservation without migration |
| `NET-08` | `NET-08-PUBLIC-SECURITY`, `NET-08-PUBLIC-MAINTENANCE`, `NET-08-PUBLIC-CONTROLLER-EXPIRED` | Common-channel encryption/incompatibility failure and confirmed terminal service outcomes |
| `NET-09` | `NET-09-PUBLIC-CONTROLLER-END` | Confirmed controller End session |

`NET-02` remains the player-hosted setup contract, including its current optional password and eligible public-address behavior. No public administrator screen or new Local Play screen is introduced.

NET-01 provides Host, Join and Back under NET-ENTRY-001–005; Join opens mixed NET-10, whose Direct connect remains independent. NET-03 applies revised NET-JOIN-PUB-001/006/008–011 and AC-001/002 with common NET-PASS-001–018 and AC-001–005. NET-JOIN-PUB-002/003–005/007/012–019 and AC-003 are retired and must never be reused; invitation-only TRU-PUB identifiers are retired by the trust contract. NET-10-dedicated-unsupported is retired and must not restore the Mac/Pi exclusion. Dedicated and player-hosted joins retain the current lobby or immediate/Connected-waiting match destination under NET-ADM-011. Controller loss retains the original 30-second scoped reconnect without password-as-resume authority or migration; explicit departure ends the session. Current grey/bevel presentation and all unrelated geometry remain fixed.

Browse sessions retains dedicated publication under NET-PUB-002/014/017/024–025 and NET-DIR-021–033. Prepared nonzero zero-occupancy identity, first committed controller, same-session Return, immediate invalidation and fresh preparation after cleanup remain unchanged. The service owns publication independently of controller presence; no participant operator rights are added. Browser hosting/protection/endpoint/identity stay validated and locked. Both hosting kinds use consistent Password/No password metadata; protected selection focuses Password, No password selection focuses local setup. Legacy v1 remains player-hosted-only; retired Invite data is safely excluded or fails closed. All supported clients can enter eligible dedicated setup. Direct remains explicitly unbound and erases binding/secrets. CMP-CHANNEL-001–005 own legacy-channel rejection and coordinated package/endpoint replacement. No live deployment, new domain, account or authority migration is authorized. Historical acceptance retains its original scope, not proof of the changed connection path.

The [NET-03 UX contract](../design/screens/NET-03.md) owns the revised common editable Direct reference and retained selected-hosting context. UX must align affected NET-03-E/P/B/connecting references to NET-JOIN-PUB-001 without preserving an editable server-type selector or implying a Direct role before admission. No new screen ID is required. UX owns which structural variants remain necessary and their coordinated implementation evidence.

### Public pilot visual evidence scope

This section owns the screenshot acceptance scope for the public-hosting extension. It does not change gameplay, recovery, result, maximum-name, maximum-player, or accessibility requirements. It does not replace the full network-release evidence gate.

- **NET-PUB-VIS-AC-001 — Public representatives:** Public-mode visual evidence may use an ordinary real active match for `NET-05-PUBLIC`, an ordinary real completed summary for `NET-06-PUBLIC`, and the resulting real retained lobby for `NET-04-R`. Each representative must show the applicable public-session context and its actual state without fabricated results. UX must assess the changed public copy, role/action presentation, readability, and containment at the existing representative and minimum evaluation viewports.
- **NET-PUB-VIS-AC-002 — Separate legacy coverage:** The public representatives must not be recorded as evidence for the combined degraded-network, Invisibility, and held-weapon scenario in `SS-019`; the 14 Predator winners with maximum-length names in `SS-020`; or the five winning departed players and continuation scenario in `SS-025`. Keep the legacy scenarios and their evidence status separate. The compact retained scoreboard does not display winner detail; authoritative outcome preservation under `NET-RES-001` still applies. Repeating those extreme screenshots is not required solely to demonstrate public-session copy.
- **NET-PUB-VIS-AC-003 — No defect waiver:** This limited scope must not waive a defect observed in a public representative, minimum-viewport coverage, or a required public recovery state. Public `NET-03` must satisfy its approved input-affordance presentation. During active-round recovery, `NET-07` must retain `Match continues while you reconnect` and `Reserved players receive no input and remain in play` under its existing contract. Corrections require new affected-state evidence and UX reassessment at the corrected checkpoint.
- **NET-PUB-VIS-AC-004 — Evidence boundaries:** Each public artifact and assessment must identify its immutable checkpoint, observation context, screen/state, and viewport. Earlier legacy artifacts must retain their original checkpoint and assessment status. Neither an ordinary public screenshot nor an older legacy artifact establishes current functional regression acceptance. If a change affects legacy presentation or behavior beyond public-session copy, team must obtain an impact assessment and replacement evidence for the affected criteria before relying on that coverage.

The UX-owned capture matrix must distinguish retained dedicated-extension states from unchanged develop coverage and identify unresolved defects and unverified scenarios. It must use current design, not the retired production-prefilled pilot representation. The former fixed seventeen-row campaign is not the current acceptance scope. UX owns the current wireframe references and proportionate affected-state matrix. No new screen ID or fixed screenshot count is introduced. Unchanged valid artifacts retain original provenance; changed setup, role, security, and recovery states require applicable current evidence. Legacy extreme gameplay/result coverage remains separately identified rather than repeated solely for dedicated-session context.

`NET-PUB-AC-006` defines all supported clients' common-channel journeys. `NET-VIS-AC-003`, `NET-RES-AC-001`, responsiveness/recovery criteria, and unrelated screen contracts remain unchanged. Common-channel security, Windows graphical dedicated evidence under its bounded user-owned deferral, functional regression, and live-deployment evidence remain separate obligations. Visual-scope completion alone establishes none of those outcomes and must not support a complete network-release claim.

## Existing inventory and context
The target baseline uses the shared arena view requirements in `docs/features.md`.
The product has no implemented URL routes.
Each route value below therefore names a reproducible local workflow.
`NET-01`–`NET-09`, the `MENU-01` Network action, and the related `MENU-02` and `CONS-01` backgrounds are implemented and accepted for issue #38 at checkpoint `e70a057819c97100b083c3cdaae5dc24566435cd`.
Issue #30 defines protocol, compatibility, admission, and exact outcome copy for the implemented `NET-02`, `NET-03`, and `NET-08` states.
Issue #30 does not implement these graphical screens.
Issue #31 defines hosted-service lifecycle states, exact outcome copy, precedence, Retry eligibility, and destinations for `NET-02`, `NET-08`, and the intentional-end boundary of `NET-09`.
Issue #31 does not implement graphical network UI and does not add a wireframe.
Issue #32 defines authoritative headless match behavior, fixed result and failure copy, and states for `NET-04`, `NET-05`, `NET-06`, and `NET-08`.
Issue #32 does not implement graphical network UI and does not add a wireframe.
Issue #34 defines stable replicated identities and presentation-independent state replication for the same durable screen identities.
Issue #34 does not implement graphical network UI and does not add a wireframe.
Issue #35 implements presentation-ready responsiveness, correction, degraded-network, resynchronization, and recovery handoffs for the existing `NET-05` target.
Issue #35 does not add or change a rendered screen, layout, graphical state, or wireframe.
Issue #38 implements graphical consumption and accessibility for the issue #35 handoffs.
The accepted issue #38 implementation includes graphical presentation, focus, controls, disabled reasons, screenshots, and visual conformance for these states.
Parent issue #27 remains open. Issues #40 and #41 still own supported packaging and complete release-candidate validation. This implementation status does not claim a complete playable network release.
First-release network setup selects persons and controls without profile selectors.
Network match and retained arena contexts use built-in visuals with synchronized selected-person colors, hair, and headband under NET-VIS-018–024.
Broader profile parity in issue #84 does not authorize file/asset/script transfer or new profile-selection UI; the [network-play contract](../network-play-first-release.md#selected-person-appearance-ownership-and-lifetime) owns this bounded appearance extension.
Host startup and guest Connect finalize each participant's displayed local-player count for admission.
An admitted participant may edit person and control values only on existing owned slots.
`NET-04` provides no individual add, remove, or transfer action.
Reconnect restores the same reserved slot identities and ownership.

The implementation supports desktop display viewports only.
PR #83 review corrections require new acceptance for NET-04, NET-05 and NET-06. Existing owning documents remain canonical; no screen migration is introduced. Two explicit structural variants supplement the inventory: [NET-04-R retained lobby result](../design/wireframes/NET-04/NET-04-R.svg), owned by [NET-04](network-lobby.md), and [NET-05-C explicit confirmation](../design/wireframes/NET-05/NET-05-C.svg), owned by [NET-05](network-match.md). Their screenshot entries are `SS-025` and `SS-026`; `SS-018`–`SS-020` require replacement evidence. These variants implement `NET-SET-001`–`NET-SET-003`, `NET-RES-001`–`NET-RES-002`, their acceptance criteria, and existing confirmation requirements.
Each screen uses one desktop wireframe because the implementation does not define a mobile layout.
The `MENU-01` visual baseline was updated on 2026-08-23 from the approved retro menu direction in the connected Stitch project.
The update changes the menu presentation and control layout without adding a screen or changing product behavior.
The 2026-08-24 Game Settings update adds a default-enabled Burnable Trees checkbox below Quick Liquid and moves Rounds down by one row.
This update affects `MENU-01`, the menu background in `MENU-02`, and the visible menu area in `CONS-01`.
This update does not add a screen or a wireframe.
The 2026-08-26 approved menu presentation preserves that 850 by 700 logical layout while uniformly scaling and centering it, replacing the black matte with one session-persistent blurred gameplay still under a 55% black scrim, and adding a black canvas keyline.
The same presentation appears in `MENU-01`, behind messages in `MENU-02`, and below the unscaled full-width console in `CONS-01`.
This presentation change invalidates the prior representative screenshots for those three existing wireframes but does not add a screen or wireframe.
The 2026-08-29 Rounds update changes the visible focus, empty, restored-zero, and session-retained-value states in `MENU-01`.
This update does not add a screen or wireframe.
The `MENU-01` representative screenshot must show the applied positive value after gameplay returns during the same application session.
The corrected 2026-08-31 round-progress update changes only the non-final limited-match state of `OVER-02`.
The update adds `Rounds: <played>|<total>` in a dedicated row above the score heading strip.
The update right-aligns the label 16 px inside the round-summary panel's right bound.
The update hides the top-center arena progress while the summary is visible and restores it when the next round begins.
The update does not add a screen or a wireframe.
The 2026-08-31 consolidated Teams update gives `MENU-01` two conditional-layout wireframes.
The non-Team wireframe hides the Team settings and uses standard roster rows.
The Teams wireframe shows both Team settings and uses the selected team-count colors.
The update does not add a full-screen state or a new screen identifier.
The localized roster-order update keeps these two wireframes because one must show the controls absent and one must show them present.
The non-Team wireframe hides `Equalize` and `Shuffle` and removes their interaction targets.
The Teams wireframe shows the full `Equalize` and `Shuffle` labels.
The approved 2026-09-01 Team score-overview update affects the Team variants of `OVER-01` and non-final `OVER-02`.
The update adds an 8 px separator band with a centered 2 px rule between adjacent team groups.
The update does not change non-Team score overviews or `OVER-03`.
The update does not add a screen or a wireframe.
The consolidated-person-list update replaces the separate Elo and available-person panels with one `PERSONS` panel.
The update affects both `MENU-01` wireframes and does not add a screen or wireframe.
The approved PR #58 refinement splits the Persons and Players combined region 50:50.
Persons and Players each use 315 logical px, both 5 px setup-panel gaps remain, and Game Settings remains unchanged.
The refinement affects both `MENU-01` wireframes and does not add a screen or wireframe.
The localized PR #60 refinement puts the person-name field and `Add` in one row.
It puts `Remove`, `<<`, and `>>` in a separate row that aligns with the Teams roster-order row.
The person-action row keeps the same position when roster-order controls are hidden.
The refinement affects both `MENU-01` wireframes and does not add a screen or wireframe.
The localized PR #62 refinement moves the person-name row down by one standard list row.
It expands the Persons list by one standard list row.
It gives the person actions, roster-order actions, and batch controller-detection action one common button height with visible caption padding.
It renames the batch controller-detection action to `Detect All` and keeps `D` for each row action.
The refinement affects both `MENU-01` wireframes and does not add a screen or wireframe.
The localized PR #65 refinement puts `Remove` at the bottom-left and `>>` at the bottom-right of Persons.
It puts `<<` at the bottom-left and `Detect All` at the bottom-right of Players.
It centers `Equalize` and `Shuffle` as one group in the available span between the Players edge controls.
The refinement affects both `MENU-01` wireframes and does not add a screen or wireframe.
### Common arena and final-result presentation

The [PLAY-01 common arena contract](play-fullscreen.md#common-arena-presentation-contract) owns `PRES-ARENA-001`–`PRES-ARENA-012` and `PRES-ARENA-AC-001`–`PRES-ARENA-AC-005`. These requirements apply to `PLAY-01`, `PLAY-05`, `MODE-01`, `MODE-02`, `NET-05`, and their retained arena context. They cover water, world anchors and layers, status quantities, animations, effects, and world freeze/recovery. `REP-PRES-010` supplies the network-state obligation. They do not change the authoritative 60 Hz simulation or gameplay rules.

The [OVER-03 common final-screen contract](overlay-game-over.md#common-final-screen-contract) owns `SUMMARY-VIEW-001`–`SUMMARY-VIEW-007` and `SUMMARY-VIEW-AC-001`–`SUMMARY-VIEW-AC-005`. `OVER-03` and `NET-06` retain their IDs and distinct functional journeys but share the compact OVER-02-derived arena/scoreboard presentation for finite Deathmatch, Predator, and Team matches. Required network data/actions do not require a large shared window or empty local allocations. Local `UI-GAME-001`–`UI-GAME-007` retain final team identification, completion notice, and readable round progress.

The functional states are `OVER-03-final-wait`, `OVER-03-completed`, `NET-06-completed-host`, and `NET-06-completed-guest`. `NET-06-PUBLIC` remains the hosting-context variant. No new top-level screen or match action is added. Non-final summaries, active-round score access, local persistence, and network ownership/result lifetime retain their contracts.

UX owns the common whole-screen design, affected screen specifications, structural wireframes, and one coordinated evidence matrix under [docs/design](../design/README.md). Legacy final-screen diagrams do not constrain the common screen to separate local arena and network menu designs. The functional contract does not choose between those visual contexts. Current visual coverage must distinguish changed final screens and arena effects from reusable unaffected artifacts. Historical screenshots do not establish the common presentation's acceptance.

| Screen ID | Screen or state | Specification | Wireframe | Functional requirements | Primary source |
|---|---|---|---|---|---|
| `MENU-01` | Main menu and session setup; expanded consolidated person list; aligned and equal-height action buttons; conditional Team settings and roster-order controls; implemented Network entry | [Specification](menu-main.md) | [Non-Team and Teams wireframes](wireframes/menu-main.md) | `SET-001`–`SET-091`, `AC-011`, `AC-040`–`AC-051`, `AC-053`–`AC-069`, plus `NET-AC-002`, `NET-AC-009`, `NET-AC-015` | Current: `docs/features.md`; `docs/network-play-first-release.md`; context: `source/Menu.cpp` |
| `MENU-02` | Menu blocking message over implemented Network footer | [Specification](menu-message.md) | [Wireframe](wireframes/menu-message.md) | Existing local requirements plus `NET-AC-015`, `NET-AC-017` | Current: `source/Menu.cpp`; `docs/network-play-first-release.md` |
| `PLAY-01` | Live shared arena gameplay for 2–15 players | [Specification](play-fullscreen.md) | [Wireframe](wireframes/play-fullscreen.md) | `LIF-001`–`LIF-022`, `INP-012`–`INP-017`, `PLY-001`–`PLY-010`, `ENV-001`–`ENV-013`, `CMB-001`–`CMB-020`, `BON-001`–`BON-020`, `SCO-001`–`SCO-018`, `UI-001`–`UI-020` | Target: `docs/features.md`; context: `source/WorldRenderer.cpp` |
| `MODE-01` | Predator live gameplay | [Specification](mode-predator.md) | [Wireframe](wireframes/mode-predator.md) | `MOD-PR-001`–`MOD-PR-008`, `UI-001`–`UI-020` | `source/gamemodes/Predator.cpp` |
| `MODE-02` | Team live gameplay and ranking | [Specification](mode-team.md) | [Wireframe](wireframes/mode-team.md) | `SET-020`–`SET-021`, `SCO-005`–`SCO-006`, `SCO-013`–`SCO-017`, `MOD-TM-001`–`MOD-TM-011`, `UI-001`–`UI-020` | `source/gamemodes/TeamDeathMatch.cpp` |
| `PLAY-05` | Sudden-death rising water | [Specification](play-sudden-death.md) | [Wireframe](wireframes/play-sudden-death.md) | `ENV-002`–`ENV-007`, `ENV-009`–`ENV-013`, `UI-001`–`UI-020` | `source/Round.cpp:146-200` |
| `OVER-01` | Score-tab overlay | [Specification](overlay-score-tab.md) | [Wireframe](wireframes/overlay-score-tab.md) | `SCO-018`, `MOD-TM-010`–`MOD-TM-011`, `UI-011` | `source/Game.cpp:62-83` |
| `OVER-02` | Round-over summary | [Specification](overlay-round-over.md) | [Wireframe](wireframes/overlay-round-over.md) | `LIF-011`–`LIF-017`, `MOD-DM-001`–`MOD-DM-003`, `MOD-PR-005`–`MOD-PR-008`, `MOD-TM-005`–`MOD-TM-011`, `UI-012`, `UI-RND-001`–`UI-RND-010`, `AC-052` | Target: `docs/features.md`; context: `source/Game.cpp:130-169`, `source/WorldRenderer.cpp:120-178,514-547` |
| `OVER-03` | Local final result using the common whole-screen presentation | [Specification](overlay-game-over.md) | [UX owner](../design/README.md) | `LIF-018`, `SCO-022`–`SCO-023`, `UI-013`–`UI-014`, `UI-GAME-001`–`UI-GAME-007`, `AC-070`–`AC-072`, `SUMMARY-VIEW-001`–`SUMMARY-VIEW-007` | `docs/features.md`; `docs/screens/overlay-game-over.md` |
| `CONS-01` | Console over menu with implemented Network footer | [Specification](console-menu.md) | [Wireframe](wireframes/console-menu.md) | Existing console requirements plus `NET-AC-015`, `NET-AC-017` | Current: `source/console/ConsoleRenderer.cpp`; `docs/network-play-first-release.md` |
| `CONS-02` | Console over gameplay | [Specification](console-gameplay.md) | [Wireframe](wireframes/console-gameplay.md) | `CFG-001`–`CFG-002`, `CFG-008`–`CFG-020` | `source/console/ConsoleRenderer.cpp` |
| `NET-01` | Network-entry modal over main menu; Host, Join, and Back | [Specification](network-entry.md) | [Wireframe](wireframes/network-entry.md) | `NET-ENTRY-001`–`NET-ENTRY-005`, `NET-ENTRY-AC-001`–`NET-ENTRY-AC-004`; existing `NET-AC-001`, `NET-AC-002`, `NET-AC-003`, `NET-AC-015`, `NET-AC-017`, `NET-AC-019` | Current entry: `docs/screens/network-entry.md`; network scope: `docs/network-play-first-release.md` |
| `NET-02` | Implemented host setup | [Specification](network-host-setup.md) | [Wireframe](wireframes/network-host-setup.md) | `NET-AC-001`, `NET-AC-002`, `NET-AC-003`, `NET-AC-004`, `NET-AC-005`, `NET-AC-009`, `NET-AC-015`, `NET-AC-016`, `NET-AC-017`, `NET-AC-019`; `NET-HOST-IF-001`–`NET-HOST-IF-012`; `NET-HOST-IF-AC-001`–`NET-HOST-IF-AC-006`; `NET-VIS-001`–`NET-VIS-002`, `NET-VIS-009`–`NET-VIS-011`; `NET-VIS-AC-001`, `NET-VIS-AC-004`–`NET-VIS-AC-005`; `NET-OWN-001`; `NET-OWN-AC-001`; `INP-001`–`INP-010`; `NIN-OWN-006`; `NIN-BOUND-003`; issue #30 `AC-001`, `AC-009`, `AC-012`, `AC-017`, `AC-018`, `AC-020`, `AC-024`, `AC-025`, `ADM-OWN-001`, `ADM-OWN-AC-001`; `CMP-VIS-001`–`CMP-VIS-004`; `CMP-VIS-AC-001`; `TRU-BIND-001`–`TRU-BIND-007`; issue #31 `HSL-IF-001`–`HSL-IF-003`, `HSL-AC-003`–`HSL-AC-010`, `HSL-AC-014`, `HSL-AC-016`–`HSL-AC-019` | Current: `docs/network-play-first-release.md`; `docs/network-authoritative-player-input.md`; `docs/network-compatibility-and-admission.md`; `docs/network-trust-and-abuse-limits.md`; `docs/network-host-service-lifecycle.md` |
| `NET-03` | Implemented join setup and connecting | [Specification](network-join.md) | [Wireframe](wireframes/network-join.md) | `NET-AC-001`, `NET-AC-002`, `NET-AC-004`, `NET-AC-005`, `NET-AC-007`, `NET-AC-008`, `NET-AC-009`, `NET-AC-016`, `NET-AC-017`, `NET-AC-019`; `NET-VIS-001`–`NET-VIS-002`, `NET-VIS-009`–`NET-VIS-011`; `NET-VIS-AC-001`, `NET-VIS-AC-004`–`NET-VIS-AC-005`; `NET-OWN-001`–`NET-OWN-003`; `NET-OWN-AC-001`–`NET-OWN-AC-002`; `INP-001`–`INP-010`; `NIN-OWN-006`; `NIN-BOUND-003`; issue #30 `AC-002`–`AC-023`, `ADM-OWN-001`, `ADM-OWN-AC-001`; `CMP-VIS-001`–`CMP-VIS-004`; `CMP-VIS-AC-001` | Current: `docs/network-play-first-release.md`; `docs/network-authoritative-player-input.md`; `docs/network-compatibility-and-admission.md` |
| `NET-04` | Implemented lobby, readiness, and retained completed or interrupted result | [Specification](network-lobby.md) | [Wireframe](wireframes/network-lobby.md) | `NET-AC-004`–`NET-AC-008`, `NET-AC-013`–`NET-AC-014`, `NET-AC-016`–`NET-AC-019`; `NET-VIS-001`–`NET-VIS-002`, `NET-VIS-009`–`NET-VIS-011`; `NET-VIS-AC-001`, `NET-VIS-AC-004`–`NET-VIS-AC-005`; `NET-OWN-002`–`NET-OWN-009`; `NET-OWN-AC-002`–`NET-OWN-AC-005`; `INP-001`–`INP-010`; `NIN-OWN-006`, `NIN-OWN-008`–`NIN-OWN-009`; `NIN-OWN-AC-001`–`NIN-OWN-AC-002`; `NIN-BOUND-003`; issue #30 `ADM-OWN-001`–`ADM-OWN-006`, `ADM-OWN-AC-001`; `REP-OWN-001`–`REP-OWN-003`; `REP-OWN-AC-001`; `TRU-OWN-001`–`TRU-OWN-007`; issue #32 `AHM-AC-003`–`AHM-AC-007`, `AHM-AC-019`–`AHM-AC-026`, `AHM-AC-029`, `AHM-AC-032` | Current: `docs/network-play-first-release.md`; `docs/network-authoritative-player-input.md`; `docs/network-state-replication.md`; `docs/network-trust-and-abuse-limits.md`; `docs/network-authoritative-headless-match.md`; `docs/network-compatibility-and-admission.md` |
| `NET-05` | Implemented network match shared arena and round-result phase, including degraded-network and visible-correction variants | [Specification](network-match.md) | [Wireframe](wireframes/network-match.md) | `NET-AC-004`, `NET-AC-005`, `NET-AC-007`, `NET-AC-009`–`NET-AC-014`, `NET-AC-016`–`NET-AC-019`; `NET-VIS-003`–`NET-VIS-011`; `NET-VIS-AC-002`–`NET-VIS-AC-005`; `REP-028`, `REP-041`, `REP-AC-002`, `REP-AC-012`; `REP-PRES-001`–`REP-PRES-006`; `REP-PRES-AC-001`–`REP-PRES-AC-003`; `CMP-VIS-001`–`CMP-VIS-004`; `CMP-VIS-AC-001`; `INP-011`–`INP-016`; `NIN-OWN-006`; `NIN-BOUND-003`; `NIN-COMP-AC-001`–`NIN-COMP-AC-004`; issue #32 `AHM-AC-012`–`AHM-AC-015`, `AHM-AC-019`, `AHM-AC-024`, `AHM-AC-032`; issue #35 `NRP-BUD-001`–`NRP-BUD-007`, `NRP-PRS-001`–`NRP-PRS-011`, `NRP-REC-001`–`NRP-REC-012`, `NRP-AUT-001`–`NRP-AUT-006`, `NRP-AC-001`–`NRP-AC-014` | Current: `docs/network-play-first-release.md`; `docs/network-state-replication.md`; `docs/network-compatibility-and-admission.md`; `docs/network-authoritative-player-input.md`; `docs/network-authoritative-headless-match.md`; `docs/network-responsiveness-and-recovery.md` |
| `NET-06` | Completed network result using the common whole-screen presentation | [Specification](network-summary.md) | [UX owner](../design/screens/NET-06.md) | `SUMMARY-VIEW-001`–`SUMMARY-VIEW-007`; `NET-AC-010`, `NET-AC-011`, `NET-AC-014`, `NET-AC-016`–`NET-AC-018`; issue #32 `AHM-AC-016`, `AHM-AC-020`–`AHM-AC-023`, `AHM-AC-029`, `AHM-AC-032` | `docs/screens/overlay-game-over.md`; `docs/network-play-first-release.md`; `docs/network-authoritative-headless-match.md` |
| `NET-07` | Implemented guest reconnect | [Specification](network-reconnect.md) | [Wireframe](wireframes/network-reconnect.md) | `NET-AC-006`, `NET-AC-009`, `NET-AC-011`, `NET-AC-012`, `NET-AC-013`, `NET-AC-014`, `NET-AC-016`, `NET-AC-017`, `NET-AC-019`; `NET-VIS-003`–`NET-VIS-010`; `NET-VIS-AC-002`–`NET-VIS-AC-004`; `NET-OWN-002`–`NET-OWN-003`, `NET-OWN-008`–`NET-OWN-009`; `NET-OWN-AC-002`, `NET-OWN-AC-005`; `REP-AC-004`; `REP-PRES-001`–`REP-PRES-006`; `REP-PRES-AC-001`–`REP-PRES-AC-003`; `TRU-OWN-007` | Current: `docs/network-play-first-release.md`; `docs/network-state-replication.md`; `docs/network-trust-and-abuse-limits.md` |
| `NET-08` | Implemented connection, session, or authoritative-match failure | [Specification](network-failure.md) | [Wireframe](wireframes/network-failure.md) | `NET-AC-002`, `NET-AC-007`–`NET-AC-009`, `NET-AC-011`, `NET-AC-013`, `NET-AC-016`, `NET-AC-017`, `NET-AC-019`; issue #30 `AC-005`–`AC-010`, `AC-017`–`AC-023`, `AC-025`; issue #31 `HSL-AC-003`, `HSL-AC-006`, `HSL-AC-008`–`HSL-AC-011`, `HSL-AC-013`–`HSL-AC-016`, `HSL-AC-018`; issue #32 `AHM-AC-025`–`AHM-AC-031` | Current: `docs/network-play-first-release.md`; `docs/network-compatibility-and-admission.md`; `docs/network-host-service-lifecycle.md`; `docs/network-authoritative-headless-match.md` |
| `NET-09` | Implemented host-ended session outcome | [Specification](network-host-ended.md) | [Wireframe](wireframes/network-host-ended.md) | `NET-AC-003`, `NET-AC-009`, `NET-AC-014`, `NET-AC-016`–`NET-AC-019`; `NET-VIS-003`–`NET-VIS-010`; `NET-VIS-AC-002`–`NET-VIS-AC-004`; `REP-PRES-001`–`REP-PRES-006`; `REP-PRES-AC-001`–`REP-PRES-AC-003`; issue #31 `HSL-AC-012`–`HSL-AC-013` | Current: `docs/network-play-first-release.md`; `docs/network-state-replication.md`; `docs/network-host-service-lifecycle.md` |

| `NET-10` | Player-hosted and dedicated session browser | [Specification](network-browser.md) | [UX contract](../design/screens/NET-10.md) | `NET-DIR-001`–`NET-DIR-033`; `NET-DIR-AC-001`–`NET-DIR-AC-005`, `NET-DIR-AC-007`–`NET-DIR-AC-009` | Current: `docs/network-host-directory.md`; AC-006 remains player-hosted coverage |

## Functional network navigation

```text
MENU-01 → NET-01 → Host → NET-02 → NET-04
                   Join → NET-10 → Direct connect or eligible listing → NET-03 → NET-04/NET-05
NET-01, editable NET-02, NET-10, or editable Direct NET-03 Back → MENU-01
editable browser-selected NET-03 Back → NET-10
NET-02 startup Cancel → editable NET-02 with setup retained and no listener
NET-02 Starting → Cancel only; no setup edits, second Start, lobby, listening, or ready claim
NET-02 startup failure after cleanup → NET-08 → eligible Retry, retained NET-02, or MENU-01
NET-03 connection Cancel → editable NET-03 with setup retained
NET-04 → NET-05 → completed NET-06 → following NET-04
NET-05 active-round or non-final-summary interruption → NET-04; never NET-06
NET-04 guest Leave confirm → guest MENU-01; Cancel → NET-04
NET-05 guest Leave session confirm → guest MENU-01; Cancel → NET-05
NET-06 guest Leave confirm → guest MENU-01; Cancel → NET-06
NET-08 → eligible Retry, Edit NET-02/NET-03, or contextual exit (NET-10 for browser-selected origin; otherwise MENU-01)
guest disconnect from NET-04, NET-05, or NET-06 → NET-07
NET-07 success → current authoritative NET-04/NET-05/NET-06
NET-07 guest Leave or dedicated controller End confirm → MENU-01; Cancel → NET-07 with deadline unchanged
NET-07 retryable resolution/refusal/unreachable/reset/timeout/host-crash/machine-or-listener-loss/temporary/no-response → remain NET-07
NET-07 terminal rejection or deadline expiry → NET-08 with reconnect Retry disabled
host End session confirm from NET-04/NET-05/NET-06 → host MENU-01; guests accepting valid notice → NET-09
NET-09 Return to main menu → MENU-01
host-local supervised hosted-service failure → host NET-08; guests remain NET-07 until terminal rejection/expiry
player-host application shutdown, crash, or forced termination → no guest NET-09 claim
dedicated controller received normal-shutdown request → intentional controller-end outcome
dedicated confirmed controller-expiry or maintenance notice → NET-08, reconnect Retry disabled
dedicated unconfirmed contact loss → NET-07 against the unchanged deadline
```

Only `Network (F2)` on `MENU-01` opens `NET-01`. `Play (F1)` remains local-only and does not enter this graph. New admission remains available during active rounds and non-final round-end delays when otherwise eligible. The first non-final outcome changes spawn eligibility; the final-round outcome closes admission through the final delay and summary. Lobby Return reopens admission. Dedicated session-ending and cleanup rules retain their existing precedence. Neither hosting mode permits host or controller migration. Browser failure can return to `NET-10` for refresh without blocking direct Join.

## Optional Stitch mapping

This mapping was reviewed on 2026-09-06 against canonical source SHA `ba35e6b5b3a1beafdcc761b27cc454c3d0235e01`.
The optional project is `projects/1219346282527961142`.
Its title is `Duel 6 Reloaded`.
Its visibility is private.
The authenticated access role is `OWNER`.
The mapping contains all 20 active stable screen IDs and all 21 active wireframes.
The mapping treats the repository as authoritative.
The mapping does not include retired `PLAY-02`, `PLAY-03`, or `PLAY-04` artifacts.
The mapping does not change the separate implementation screenshot manifest.

The classification describes only the value of the Stitch artifact for the current canonical wireframe.
`current` means that the reviewed artifact represents the complete current wireframe without a known discrepancy.
`partial` means that the artifact represents the primary task or hierarchy but does not establish complete conformance.
`exploratory` means that the artifact provides a visual direction that the product has not approved.
`stale` means that a later canonical change superseded part of the artifact.
`conflicting` means that the artifact contradicts current canonical intent.
`unavailable` means that the reviewed project has no applicable artifact.

| Stable screen ID | Stable wireframe ID | Product status | Stitch screen artifact | Classification | Current limitation |
|---|---|---|---|---|---|
| `MENU-01` | `MENU-01-A` Non-Team | Implemented | `681ae093051749fd922ab74454f47121` | `stale` | The artifact remains a retro-menu reference, but it predates the current three-panel layout, scaled photographic background, consolidated Persons list, action alignment, and implemented Network footer. |
| `MENU-01` | `MENU-01-B` Teams | Implemented | `e26294cba3d946a0af458bcf33c275a0` | `stale` | The closest second menu exploration does not identify the Teams variant and does not establish the current conditional controls or Team setup. |
| `MENU-02` | `MENU-02` | Implemented | `ec20957d0fef4060aa75de4b05750eb3` | `stale` | The artifact predates the implemented Network footer and is not implementation evidence. |
| `PLAY-01` | `PLAY-01` | Implemented | `16de03a3b36e4447bbb1d28317b7bfea` | `partial` | The artifact is a useful native-baseline reference, but Stitch does not establish current 15-player implementation conformance. |
| `PLAY-05` | `PLAY-05` | Implemented | `323a56ca56204f669cc4c13bc14b44b9` | `partial` | The artifact represents sudden death in one shared arena, but it does not establish all current water, status, and overlay details. |
| `MODE-01` | `MODE-01` | Implemented | `0229745065204f29905aa41ad0b09bd8` | `partial` | The artifact represents Predator play, but it does not establish complete native rendering and HUD conformance. |
| `MODE-02` | `MODE-02` | Implemented | `50a748fc2039487986e9480120c909ec` | `partial` | The artifact represents Team play and ranking, but it does not establish complete current Team identity and HUD conformance. |
| `OVER-01` | `OVER-01` | Implemented | `172c3e16a6424bf1a7d95723038f3e43` | `stale` | The read-back does not confirm the later Team-group separator treatment. |
| `OVER-02` | `OVER-02` | Implemented | `46c697bc75274ba9a668b0641e077dc0` | `stale` | The read-back does not confirm the later separator treatment or current right-aligned round-progress row. |
| `OVER-03` | `OVER-03` | Implemented | `371ac0d850314ed49e0b6575e53caeac` | `stale` | The artifact predates the current limited Deathmatch notice and final round-counter size and containment requirements. |
| `CONS-01` | `CONS-01` | Implemented | `d0ea32a65fe54e7b955fd41df3e59c17` | `stale` | The artifact predates the implemented Network footer and is not implementation evidence. |
| `CONS-02` | `CONS-02` | Implemented | `45c9fba682d940b1bd3c38196d530800` | `partial` | The artifact represents the console over one gameplay context, but it does not establish complete native console and shared-arena conformance. |
| `NET-01` | `NET-01` | Implemented | — | `unavailable` | The Stitch project has no applicable network-entry artifact. |
| `NET-02` | `NET-02` | Implemented | — | `unavailable` | The Stitch project has no applicable host-setup artifact. |
| `NET-03` | `NET-03` | Implemented | — | `unavailable` | The Stitch project has no applicable join or connecting artifact. |
| `NET-04` | `NET-04` | Implemented | — | `unavailable` | The Stitch project has no applicable lobby artifact. |
| `NET-05` | `NET-05` | Implemented | — | `unavailable` | The Stitch project has no applicable network-match artifact. |
| `NET-06` | `NET-06` | Implemented | — | `unavailable` | The Stitch project has no applicable completed-summary artifact. |
| `NET-07` | `NET-07` | Implemented | — | `unavailable` | The Stitch project has no applicable reconnect artifact. |
| `NET-08` | `NET-08` | Implemented | — | `unavailable` | The Stitch project has no applicable failure artifact. |
| `NET-09` | `NET-09` | Implemented | — | `unavailable` | The Stitch project has no applicable host-ended artifact. |

This review used read-only project, inventory, and screen read-back operations.
No mass regeneration was useful because the available Stitch artifacts remain supplementary references and the implemented network UI has separate accepted evidence.
No Stitch mutation was made.
The mapping describes its historical checkpoint. It does not cover NET-10 or establish current conformance for changed network states.
This Stitch mapping does not establish runtime implementation, network implementation, product acceptance, or screenshot completion by itself.

## Coverage rules

The current authoritative inventory contains 21 stable screen IDs, including NET-10. UX owns the current wireframe and screenshot matrix; the historical 20-screen mapping above does not define its coverage.
Issue #16's 14-screen checklist is historical: it includes retired `PLAY-02`–`PLAY-04` and omits `NET-01`–`NET-09`.
It must not define the authoritative inventory or implementation screenshot coverage.

- Each listed screen must have one linked wireframe.
- Each wireframe must have exactly one representative screenshot entry, either conforming implementation evidence or a planned downstream capture.
- Minor loading, empty, disabled, focus, and error variants must stay in the applicable screen specification.
- A new full-screen flow state or a material layout change must receive a stable screen ID.
- An overlay that materially changes the primary task must receive a stable screen ID.
- Screenshot status must remain `Pending` until the requested implementation state is reached and captured.
- Planned target screens must use `Planned` until downstream implementation exists; planned entries are not current evidence.

`PLAY-02`, `PLAY-03`, and `PLAY-04` are retired identifiers.
They must not be reused for another screen.
`PLAY-01` is authoritative for each mode and each supported player count.

Unresolved functional and visual decisions are consolidated in [GitHub issue #7](https://github.com/mkapusnik-apps/duel6r/issues/7). The current implementation remains authoritative until those decisions are made and implemented.
