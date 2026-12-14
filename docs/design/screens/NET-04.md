# NET-04 — Lobby and retained results

Functional authority: [NET-04](../../screens/network-lobby.md), `NET-OWN-002`–`NET-OWN-009`, `NET-DIR-001`–`NET-DIR-007/015`, and `NET-PUB-001`–`NET-PUB-015`. Pilot states: `NET-04-PUBLIC-CONTROLLER` and `NET-04-PUBLIC-GUEST`. Structural sources: [NET-04](../wireframes/NET-04/NET-04.svg) and [NET-04-R](../wireframes/NET-04/NET-04-R.svg).

Both lobbies use the aligned-panel geometry below. Host Match Settings follows the Local Play [Game Settings layout](../../screens/wireframes/menu-main.md). The settings use a common presentation where practical, not common input behavior or settings ownership.

## Presentation and allocation

The [unified visual baseline](../../design.md#unified-network-presentation) applies to both wireframes.

- **UX-NET-04-001** In both hosting variants, keep `Network Lobby (Host)` or `NETWORK LOBBY` at the left of the title strip for the confirmed Host or Guest, respectively. In live ordinary NET-04, show the confirmed `host:port` once, right-aligned in the same strip, without an `Endpoint:` label or duplicate detail. Bound it by rendered width, preserving space beside the title; if needed, ellipsize the hostname at a UTF-8 character boundary and keep the port visible. The Guest keeps a `Guest` detail and the Host has no separate role detail. NET-04-R and frozen lobby backdrops keep their legacy endpoint details and list allocations. A frozen lobby behind reconnect or host-ended feedback appends ` • LAST CONFIRMED` to the role title. A reconnecting participant in a live lobby is not a frozen backdrop. Keep participant and player totals in their respective list headings.
- **UX-NET-04-002** The ordinary body must retain approximately two-thirds membership/roster and one-third host settings. The retained body uses the sidebar allocation below. Keep at least 8 logical pixels of clearance between body columns.
- **UX-NET-04-003** Participant and roster sections must use fixed headings above inset list bodies. Right-align the current admitted participant and player totals as bare, non-interactive numbers in the `PARTICIPANTS` and `PLAYERS AND CONTROLS` title strips, respectively. Use the session totals, including reconnecting reservations, not visible rows, local ownership counts, or historical result totals. NET-04-R uses a compact `PLAYERS AND CONTROLS` title strip above its roster and owned controls.
- **UX-NET-04-004** Role, Connection, Readiness, and Owned must remain separate participant columns.
- **UX-NET-04-005** Owned editable values must retain a field boundary distinct from remote read-only values.
- **UX-NET-04-006** Host settings must use the MENU-01 inset-value and square checkbox-state vocabulary with one target per setting, without adding spinner arrows or separate toggle targets.
- **UX-NET-04-007** Guest settings must retain a read-only explanation without actionable frames.
- **UX-NET-04-008** Existing actions must retain persistent boundaries, except NET-04-R's focus-dependent reorder action, which must retain its persistent host-only capability indication.
- **UX-NET-04-009** In both lobby layouts and hosting variants, the Host and Guest readiness buttons must name the action they offer: `Ready` when the local participant's authoritative readiness is `Not ready` and `Not Ready` when it is `Ready`. The Readiness column must still show each participant's current state as `Ready` or `Not ready`. In the ordinary lobby, align the toggle with the footer actions and match the retained lobby's bounds for the same role in both hosting variants. Keep the toggle and its target stable across readiness states. On the Host view, show the existing `Waiting for <participant> to be ready.` reason once, on that row immediately to the right of the toggle, whether it names `Host` or a numbered `Guest`. Keep the full reason clear of `Start match` and its focus outline. In both lobby layouts, place the existing `All participants are ready.` status once, to the left of `Start match` on the same row, without reserving a separate line for it. It is not an action or a focus stop. Keep other Start reasons and Guest read-only feedback in their existing placements. Omit the static optional-script notice in the lobby; the network restriction is unchanged.
- **UX-NET-04-010** NET-04-R must retain 215 logical pixels of height for results below current membership, to the left of the settings sidebar.
- **UX-NET-04-011** Keep the retained-result title strip and short state fixed above one table. Keep the table headings visible when rows scroll. Show existing navigation and position feedback only for overflowing axes; do not reserve a navigation row if the table fits.
- **UX-NET-04-012** Current membership and historical identities must remain in separate regions.
- **UX-NET-04-013** Added header copy and frames must reduce visible body rows before they cover results, readiness, or footer actions.
- **UX-NET-04-014** NET-04-R must identify host reordering before focus reaches that action.
- **UX-NET-04-015** Reorder help must retain the existing Tab/Up/Down or controller-direction access path followed by Enter/Space or Confirm.
- **UX-NET-04-016** Reorder help must remain non-interactive without a button frame or input target.
- **UX-NET-04-017** The actual Reorder action must retain baseline focus-dependent visibility, current-player identification, pointer behavior, and outcome.
- **UX-NET-04-018** Guests must retain the read-only roster explanation without host reorder help.

Reading order remains header, current membership/settings, retained results when present, feedback, and actions. Keep the banner/version even where the older retained-result diagram omits it for space. Keep baseline traversal, including visible focus retained on a disabled action without activation.

In both lobby layouts, label the existing host-only End session action `End for All`. Keep `Start match` before `End for All`. The new caption applies only to the lobby button, not its confirmation or any other screen.

Use the Local Play score table's aligned numeric columns and Team grouping inside the existing lobby panel, with menu typography and surfaces. Keep each named Team row adjacent to its nested players and separate adjacent groups. Place `Departed` beside the applicable name as text; do not infer a living or dead color. Do not import the arena backdrop, `End of Game` strip, or final-screen actions.

### Current host game-settings appearance

- **UX-NET-04-019** Keep the existing settings focus traversal. Only the displayed row may activate its setting by pointer. Its one target includes the label, inset value or state indicator.
- **UX-NET-04-020** In both `NET-04` and `NET-04-R`, use one vertical stack: Mode, Teams, Friendly fire, Assistance, Quick Liquid, Burnable Trees, and Rounds, followed by the network-only level plan and level rows. In `NET-04-R`, show the entire stack in a fixed right-hand panel beside the result, without a second settings column or settings scroll region.
- **UX-NET-04-021** Use a wide inset for Mode. Keep the Teams and Rounds labels beside compact right-aligned value fields. Keep the two level rows together with wide inset values. Do not add separate directional buttons or dropdown indicators.
- **UX-NET-04-022** Host cycling rows must show a plain `↻` at the trailing edge inside the inset value surface without a separate frame or target.
- **UX-NET-04-023** Friendly fire, Assistance, Quick Liquid, and Burnable Trees must align their 16-logical-pixel square state indicators to the left of their labels in the applicable stack.
- **UX-NET-04-024** Toggle rows must retain readable On or Off text as well as the square state indicator.
- **UX-NET-04-025** Round limit must show `Rounds 1–99` and its current value without a caret, focus underscore, or typing instruction.
- **UX-NET-04-026** Each setting must use one row-level focus keyline without separate label, value, or indicator focus stops.
- **UX-NET-04-027** In non-Team modes, the following rows in the same stack must move up without visible placeholders or interaction targets for the hidden Team rows.
- **UX-NET-04-028** Guest settings must follow the same grouping and show current values and On or Off text without Host cycle markers, actionable frames, or enabled checkbox treatment.
- **UX-NET-04-029** Full supported mode and level-plan values must remain readable at the standard text size in both layouts.
- **UX-NET-04-030** Long fixed-level names must remain inside the value area without covering the cycle marker or splitting UTF-8 characters.
- **UX-NET-04-031** Settings appearance must not add a help row, move the owning geometry defined below, or cover adjacent membership, results, status, or actions.

This presentation applies to player hosts and service-confirmed controllers. Preserve forward cycling, whole-row pointer press, no held repeat, existing Tab/directional traversal, Enter/Space/controller Confirm, host-only authority, readiness clearing, and content-blocked availability. Do not import local spinner or text-entry behavior. Keep the Level row available under every level plan and preserve its existing Fixed level selection behavior. Preserve existing Team preferences and reorder access.

### Ordinary and retained lobby geometry

These values use the existing 850 by 700 logical canvas and bottom-left origin. The SVG uses top-left diagram coordinates. Its low-fidelity text and example content do not prescribe production typography or a fixed capture dataset.

| Region | X | Width | Bottom | Top |
|---|---:|---:|---:|---:|
| Live ordinary title strip (endpoint right edge 820) | 26 | 798 | 548 | 566 |
| Live ordinary publication retry, player-hosted Host | 40 | 650 | 524 | 544 |
| Live ordinary Participants, player-hosted Host | 40 | 526 | 380 | 520 |
| Live ordinary Participants, dedicated Host | 40 | 526 | 380 | 540 |
| Live ordinary Participants, both Guest variants | 40 | 526 | 392 | 512 |
| Ordinary Players and Controls, Host (live or frozen) | 40 | 526 | 160 | 372 |
| Ordinary Players and Controls, Guest (live or frozen) | 40 | 526 | 196 | 384 |
| Live ordinary Host Match Settings, player-hosted Host | 578 | 238 | 160 | 520 |
| Live ordinary Host Match Settings, dedicated Host | 578 | 238 | 160 | 540 |
| Live ordinary Host Match Settings, both Guest variants | 578 | 238 | 196 | 512 |
| Frozen ordinary Participants, player-hosted Host | 40 | 526 | 380 | 482 |
| Frozen ordinary Participants, dedicated Host | 40 | 526 | 380 | 488 |
| Frozen ordinary Participants, player-hosted Guest | 40 | 526 | 392 | 482 |
| Frozen ordinary Participants, dedicated Guest | 40 | 526 | 392 | 476 |
| Frozen ordinary Host Match Settings, Host | 578 | 238 | 160 | 482 |
| Frozen ordinary Host Match Settings, Guest | 578 | 238 | 196 | 482 |
| Readiness toggle, Host, both layouts | 40 | 88 | 54 | 78 |
| Readiness toggle, Guest, both layouts | 40 | 220 | 54 | 78 |
| RetainedParticipants playerhostHost | 40 | 358 | 410 | 476 |
| RetainedParticipants playerhostGuest | 40 | 358 | 410 | 500 |
| RetainedParticipants dedicatedHostGuest | 40 | 358 | 410 | 476 |
| Retained Host Match Settings, both roles | 578 | 238 | 196 | 482 |
| Retained result, both roles | 32 | 534 | 135 | 350 |

- **UX-NET-04-032** Ordinary Participants must match the 526-logical-pixel Players And Controls width for both roles and hosting variants.
- **UX-NET-04-033** Extend both Participants and Host Match Settings upward into space reclaimed from the live ordinary endpoint detail. Align their tops below any player-hosted directory feedback or Guest detail and guidance.
- **UX-NET-04-034** The live dedicated Host has no guidance or publication row; the two taller panels use the available space immediately below the title strip. Live dedicated Guest guidance stays above both panels.
- **UX-NET-04-035** Keep the Players and Controls panel in its original bounds. The settings panel's lower edge stays aligned with the roster's, and the settings rows and their targets do not move. Preserve feedback and footer anchors.
- **UX-NET-04-036** Use the taller Participants body for more complete rows at the existing row height. Keep column headings and totals fixed as each list scrolls, and keep the final supported row accessible.
- **UX-NET-04-037** Live ordinary list scrolling uses the displayed capacity: five participant rows for player-hosted Host, six for dedicated Host, and four for either Guest. The roster still fits seven rows for Host and six for Guest.
- **UX-NET-04-038** Heading and inset bounds, row clipping and scrolling, and roster pointer targets must agree with the live layout. Keep the existing widths and columns. Frozen and retained layouts keep their original bounds and row capacities.
- **UX-NET-04-039** Keep the retained lobby's existing role-dependent participant and roster allocation, result top and bottom, and fixed feedback and footer bounds. Narrow only the result panel to make room for the settings sidebar, leaving a 12-logical-pixel gap. Keep the table, its focus outline, and existing navigation controls and feedback inside the result panel. If both axes overflow, the existing feedback may wrap within the panel without adding a focus stop or covering the fixed title, state or column headings. Result navigation follows UX-NET-04-011.
- **UX-NET-04-040** Dedicated retained Guest must use the dedicated header clearance and one visible participant row, not the ordinary player-hosted Guest's taller header allocation.
- **UX-NET-04-041** Layout row counts and header variants must not grant Host controls or publication rights to a Guest.
- **UX-NET-04-042** Fixed feedback, the readiness toggle, Start, Leave or End, and result-navigation targets must remain unobscured at both minimum viewports.

Ordinary participant rows retain their 18-logical-pixel pitch. The first live baseline is 56 logical pixels below its panel top. Frozen ordinary baselines start at 422 for Host and 416 for Guest. Retained baselines remain 416 for Host and dedicated Guest, and 440/422 for player-hosted Guest. Keep retained-result scrolling independent from current membership. Preserve full access to fifteen participants/players, owned-slot focus, reserved/reconnecting labels, readiness reasons, and all existing current-versus-historical identity rules. A layout flag must not substitute for the service-confirmed permission role.

In the retained sidebar, use the ordinary settings row bounds and spacing: 226 × 19 logical px, inset 6 px from the panel's left edge, with the first row bottom at 427 and 28 px between row starts. All nine Team rows and the row-level focus outline fit inside the panel. Keep a 492-logical-pixel table viewport within the narrowed result panel at the existing text size and row pitch. Preserve a fitting short table without a navigation row and keep all complete names, departure markers, and score values reachable when the table overflows.

## Player-hosted listing feedback

- Player-hosted status must distinguish the session from its directory listing.
- Live ordinary NET-04 shows the endpoint in the title strip and a standalone `Guest` role detail for the Guest. NET-04-R and frozen player-hosted views keep `Network session • <endpoint>` for Host and `Guest • Network session • <endpoint>` for Guest.
- It must use confirmed `Directory: Registering…`, `Directory: Listed`, or `Directory: Unavailable` state.
- Publication failure must keep the endpoint and lobby actions available without the static `Session is still running. Share the endpoint for direct connection.` line.
- Eligible Retry publication must remain with directory feedback and separate from Start match. In live NET-04 it uses the relocated header button and only that visible button's pointer bounds. NET-04-R keeps its existing bounds. F5 remains available under the existing rules.
- Pending publication retry must retain persistent progress and prevent duplicate activation.
- Retry publication must retain its position after existing lobby actions in traversal.
- Status overflow may take one body row without moving fixed results or actions.
- Listing feedback must not open a modal or promise endpoint reachability.
- NET-04-R and frozen backdrops retain their legacy listing presentation. Frozen backdrops do not expose an active retry target.

## Dedicated role presentation

- Do not show `Dedicated session` in the lobby header. The Guest keeps `Guest` as a detail; the Host has no separate detail label.
- Live NET-04 puts the bare endpoint in the title strip and places the Guest guidance alongside the role detail. NET-04-R and frozen backdrops keep `Endpoint: <endpoint>` on the existing separate bounded line and the original guidance placement.
- Do not show static Host consequence guidance in either lobby layout. The end confirmation communicates the consequence.
- Guest guidance must say `The host controls this session. It ends when the host leaves.`
- Guest guidance must wrap within at most two reserved header lines.
- A pilot Host must not be described as running the server process on this computer.
- Host controls must appear only after authoritative role confirmation.
- Dedicated participants must not receive Retry publication, listing-owner, or operator controls.
- Password and reconnect values must remain absent.
- The host-only end action must retain its everyone consequence confirmation.
- Guest Leave must retain its participant-only consequence confirmation.
- The UI must not add host transfer or migration.

Dedicated publication is service-owned. This screen requires no new passive publication-status region. Directory origin may be identified as origin context, but it must not become a continuing Listed claim inferred from selection. Ready idle directory sessions have no participant/controller lobby in the client; NET-04 appears only after actual admission. Both wireframes retain existing Host/Guest authority, settings, and consequences.

## Acceptance

Preserve complete headings, owned-slot editing, guest read-only settings, readiness reasons, result access, and footer at both minimum sizes. Long endpoints must stay inside the header. Maximum membership must scroll under fixed headings. Capture current Team settings with mixed toggle states and full cycle values on the controller, then constrained guest read-only context. The retained scoreboard must keep complete names, score values, and departure labels accessible on overflow; an ordinary completion does not cover the interrupted state. Multiwinner and departed-winner identity preservation remains an authoritative requirement, not a lobby display requirement. Preserve player-hosted publication recovery separately. Dedicated role and setting capture dependencies are in the [scoped matrix](https://github.com/mkapusnik-apps/duel6r/blob/dabdc89774962fac3e4951f46a6c5cfc6a18475a/docs/design/screenshots/README.md#dedicated-extension-scoped-capture-matrix).

## Product-eligible solo Start presentation

NET-SOLO and the hosting-specific functional contract own Start eligibility. UI state must follow that authority; participant count alone must not override it.

- **UX-NET-04-043** A product-eligible one-ready-player lobby must show the existing enabled Start match action without an obsolete solo-disabled reason or extra confirmation.
- **UX-NET-04-044** Solo Start must retain current action bounds, enabled/focused treatment, settings, and readiness feedback without a new control or policy setting.

Connection, validity, content, and readiness reasons remain when applicable. The representative must focus Start match in the actual eligible one-player state. Solo eligibility does not change the NET-04 or NET-04-R layout. Retained Team settings/results and guest read-only coverage remain in their existing rows.

Imported develop solo references UX-NET-04-032/033 map to UX-NET-04-043/044. UX-NET-04-032–042 define lobby geometry, not solo eligibility.
