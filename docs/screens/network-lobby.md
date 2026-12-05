# NET-04 — Network lobby and readiness

## Status, purpose, and requirements

Hosted Start accepts 1–15 connected participants and roster players under existing validity/readiness checks, without solo confirmation. NET-ADM-001–016 and NET-SOLO-001–006 own ongoing admission, eligible spawn and solo play in both hosting variants after dedicated controller commitment. Gameplay admission enters current NET-05, immediately participating or waiting for the next eligible round. Final outcome closes admission; lobby Return reopens it. Never-spawned waiting players retain admitted ownership into this lobby without match-participation result rows. Dedicated controller End/Leave/expiry retains its session-ending precedence and participants never acquire service-process ownership.

Admission closes and reopens under [NET-ADM-001 through NET-ADM-005](../network-play-first-release.md), not at host Start. New admission while gameplay runs enters `NET-05` directly. Lobby readiness behavior is unchanged. The player-host must be able to read publication availability and retry failed publication under NET-DIR-015 without ending the session. Functional acceptance uses NET-AC-007 and NET-DIR-AC-004.

### Public pilot functional contract

`NET-04-PUBLIC-CONTROLLER` and `NET-04-PUBLIC-GUEST` implement `NET-PUB-001`–`NET-PUB-015`. Dedicated lobby admission enters this screen from `NET-03`, including for the first participant. Dedicated round-one admission enters `NET-05` directly. The service-confirmed controller receives the existing host match controls; the guest receives existing guest controls. Public participants do not supervise a local server process. Current roster, readiness, settings, results, and player ownership contracts remain applicable.

Direct and browser-selected dedicated admission use the same confirmed roles and current authoritative destination. The first committed participant becomes controller in the prepared advertised nonzero session; offers/listings/client selection confer no role. Session identity remains the same through lobby, gameplay, results, reservations and same-session Return. An empty prepared session has no participants/controller/round and cannot start a match. End/expiry/restart invalidates old identity immediately; fresh distinct empty-session publication follows cleanup. The service owns publication and its memory-only owner credential independently of the controller. Directory failure must not stop the session or direct/Local Play; its failure/retry is operator-observable. Neither controller nor guest receives directory register/renew/remove or Retry publication operator actions. Player-hosted publication controls remain unchanged.

The controller uses the existing `End session for everyone?` confirmation. Confirm ends the session and returns the controller to `NET-01`; Cancel leaves the current state unchanged. The controller has no leave action that preserves the session for guests. Guest Leave retains existing behavior. Controller and guest contact loss both enter `NET-07`. Confirmed service terminal outcomes use `NET-08` or `NET-09` as specified by HSL-PUB-005 through HSL-PUB-010.

Functional acceptance: `NET-PUB-AC-001`–`NET-PUB-AC-004` and `HSL-PUB-AC-002` cover role assignment, permission denial, readiness, end confirmation, recovery, and terminal destinations. UX owns role labels and presentation without implying process ownership.

Presentation authority: [NET-04 UX contract](../design/screens/NET-04.md). `Host` is an approved user-facing name for the controller role. Admission, not a client-side choice, assigns that role.

This screen is implemented and accepted for issue #38 at checkpoint `e70a057819c97100b083c3cdaae5dc24566435cd`. It exposes participant ownership, local-player configuration, host-owned match settings, authoritative roster order, readiness, and retained session results. Issue #32 defines its authoritative setup and result states in [`docs/network-authoritative-headless-match.md`](../network-authoritative-headless-match.md).
Local-player configuration preserves `INP-001` through `INP-010` and implements `NIN-OWN-006` and `NIN-BOUND-003` in [`docs/network-authoritative-player-input.md`](../network-authoritative-player-input.md).
It implements `NET-VIS-001`, `NET-VIS-002`, `NET-VIS-009` through `NET-VIS-011`, `NET-VIS-AC-001`, `NET-VIS-AC-004`, and `NET-VIS-AC-005`. It consumes `CMP-VIS-001` through `CMP-VIS-004`, `CMP-VIS-AC-001`, and updated `AC-012` from [`docs/network-compatibility-and-admission.md`](../network-compatibility-and-admission.md).
It implements `NET-OWN-002` through `NET-OWN-009` and `NET-OWN-AC-002` through `NET-OWN-AC-005`. It consumes `ADM-OWN-001` through `ADM-OWN-006`, `ADM-OWN-AC-001`, `REP-OWN-001` through `REP-OWN-003`, `REP-OWN-AC-001`, `NIN-OWN-008`, `NIN-OWN-009`, `NIN-OWN-AC-001`, `NIN-OWN-AC-002`, and `TRU-OWN-001` through `TRU-OWN-007`.

Host admission enters from `NET-02`. A guest enters from `NET-03` only after complete validated production admission. Host Start match enters `NET-05`; final-summary Return to lobby enters here with readiness cleared. Confirmed guest Leave sends that guest to `NET-01`. Confirmed host End session sends the host to `NET-01` and guests to `NET-09`. Any unexpected host contact failure enters guest `NET-07`; only a valid End session notice accepted through the current established session enters guest `NET-09`.

A complete validated production admission must contain an exact final confirmation, valid host-clock calibration, and one complete valid initial lobby snapshot. The guest must receive all three inputs strictly before the single total connection deadline. The initial snapshot must match the confirmed participant identity and ordered owned-player identities. The snapshot production time must be valid under the calibration result.

## Representative layout

PR #83 review corrections supersede the earlier visual acceptance for this screen; replacement evidence is pending. Preserve both Team preferences under `NET-SET-001`–`NET-SET-003`, but expose no Team-control interaction targets in non-Team modes.

The retained-result variant [NET-04-R](../design/wireframes/NET-04/NET-04-R.svg) reserves approximately 215 logical pixels below current membership/settings for historical results. Keep membership separate from departed historical identities. Use bounded outcome headings with a winner count and `See outcome rows` when names do not fit. Before existing results, provide outcome rows for every available match and round outcome, with complete display names, player identities, scope, and `Departed` labels independent of current membership. Horizontal and vertical scrolling must expose all text, including 64 UTF-8-byte names, without splitting UTF-8 characters. Keep headings, position indicators, and footer actions visible. See `NET-RES-001`–`NET-RES-002` and screenshot entry `SS-025`.

Retained cumulative and per-round score tables use the same [score columns, formatting, and Team totals as NET-06](network-summary.md#score-columns), in their respective completed-match and per-round scopes. Keep the existing supporting detail: match settings and seed; round results and roster order; player identity, owner, rank, team, departure state, rounds played, shots, hits, wins, penalties, survival time, damage, and assisted damage; and cumulative team rank. Keep each field associated with its subject and scope, and keep complete names and identities accessible for duplicate or long names. Per-round detail must not invent a rank. Preserve complete values, fixed outcome labels, current membership/settings, existing result navigation, and lobby geometry.

- Use the scaled retro canvas with session endpoint, `Host` or `Guest`, and exact participant/player totals as specified by the presentation authority.
- Show participant Role, Connection, Readiness, and owned-player count in separate columns, such as `Guest | Reconnecting | Ready | 2`; do not combine these states into one ambiguous label.
- Show each admitted player as one existing slot in authoritative roster order.
- Label every roster slot with its roster position and owner.
- Show person and local-control editing only for slots owned by the current participant.
- Show another participant's person and ownership as read-only.
- Do not show an Add, Remove, or Transfer player-slot action.
- Show host roster-order controls next to the authoritative roster without changing an owner label.
- Show host match settings and authoritative roster order. Guests see host-owned controls as read-only.
- The representative host state shows 3 participants, 6 players, and one named unready guest.
- Preserve the readiness toggle, host-only Start match, and Leave or End session as appropriate.
- Host settings must contain only mode, level plan, round limit, Assistance, Quick Liquid, and Burnable Trees.
- Mode must offer Deathmatch, Predator, and Team deathmatch with two, three, or four teams and Friendly fire on or off.
- Round limit must accept only integers from 1 through 99.
- Level plan must offer Fixed level, Shuffle all levels, and Random level.
- The screen must not expose weapon enablement, ammunition ranges, level data, or gameplay definitions as host settings.
- The screen must not show a profile selector, profile column, profile value, or profile-editing action.
- Keep the screen content inside the shared 24-logical-pixel canvas margin.
- Use a fixed session header, a flexible two-column body, and a fixed status and action region.
- Allocate approximately two thirds of the body width to participants and authoritative roster content.
- Allocate the remaining body width to host match settings.
- Keep an 8-logical-pixel gap between the body columns.
- Keep participant and roster column headings visible while up to 15 participant or player rows scroll vertically.
- Keep each participant on one row and each authoritative roster slot on one row.
- Clip long names inside the applicable column without hiding Role, Connection, or Readiness.
- Keep the Start disabled reason visible as specified by the presentation authority.
- Present a retained result in a bounded result region below the session header and above the footer.
- Let retained-result rows scroll without moving the result labels or footer actions.

## Navigation and significant variants

- A participant edits only its own persons and controls; the host edits match settings and roster order.
- A person or control edit must apply only to one existing slot owned by that participant.
- A person or control edit must preserve the slot's player identity and owner.
- A host roster-order change must preserve every player identity and owner.
- A person edit, control edit, or host roster-order change must clear every participant's readiness.
- `NET-04` must not permit an admitted participant to add, remove, or transfer one player slot.
- A host-alone lobby is valid and may Start with `1 <= connected participants <= players <= 15` when each participant owns at least one valid player and all participants are connected and ready. One player alone is not a disabled reason and needs no extra confirmation.
- Any configuration, roster, admission, expiry, or intentional-leave mutation clears every participant's readiness and displays the reason.
- A disconnected admitted guest row changes Connection to `Reconnecting`, retains its prior readiness text, and blocks Start with `Waiting for <participant> to reconnect`.
- Reconnect restores prior readiness unless another clearing mutation occurred. Expiry or intentional Leave removes that participant and players and clears every remaining readiness value.
- Reconnect must restore the same reserved player identities and ownership.
- Intentional Leave or authoritative expiry must remove all slots owned by the participant.
- A removed player identity must not be reused for another player in the session.
- Lobby removals are one atomic batch: clear every remaining readiness value, perform no winner evaluation, retain the `Session only` result, and label affected retained rows `Departed`.
- Guest Leave opens `Leave session? Your players will be removed and you will return to Network.` Confirm removes the guest and enters guest `NET-01`; Cancel returns to the lobby.
- Host End session opens `End session for everyone?` Confirm sends host to `NET-01` and guests to host-ended `NET-09`; Cancel returns to the lobby.
- Admission remains available during active rounds and non-final delays, and closes at final outcome under NET-ADM-001 through NET-ADM-016; no new lobby join-in-progress control is added.
- Completed and interrupted result rows remain labeled `Session only`; departed rows show `Departed`; starting a new match clears the retained result and session end discards it.
- A completed result appears first in `NET-06` and remains available in this following lobby.
- A removal batch leaving one roster player continues in the match under solo rules and must not return here with an interrupted result. Separately approved interruptions retain their existing direct-lobby result mapping.
- An interrupted result must preserve the last completed-round number and outcome when one exists.
- A retained result must show result state, match outcome, last completed-round outcome, and cumulative ranking as separate labeled values.
- A retained completed match outcome must equal the configured final-round outcome.
- A retained interrupted match outcome must be `No winner`.
- A cumulative ranking leader must not receive a champion label or treatment.
- Invalid authoritative settings must show `Match settings are invalid. Correct the settings and try again.`
- Invalid authoritative settings must clear all readiness values.
- Invalid authoritative settings must keep the lobby editable for a later Start match request.
- Unavailable supported gameplay content must show `The match cannot start with the supported gameplay content. Restore the supported gameplay content and restart the application.`
- Unavailable supported gameplay content must clear all readiness values.
- Unavailable supported gameplay content must disable Start match for the remaining hosted session.
- Unavailable supported gameplay content must keep host-only `End session` available.

## Truthful copy, disabled reasons, and input

- Required separate labels include participant role, ownership, `Connected` or `Reconnecting`, readiness, and `Session only` where score history is visible.
- Retained result labels must identify result state, match outcome, last completed-round outcome, and cumulative ranking.
- Validation copy must not disclose a peer-supplied name, release value, capability, path, hash, count, credential, address, threshold, payload, or raw filesystem value.
- Example Start reason: `Waiting for Guest 2 to be ready.` Example Ready reason: `Assign a control to Cora`.
- Focus order follows participant-owned controls, Ready, host-owned settings where applicable, Start match, and Leave/End session. Read-only controls are skipped.
- Focus order must not include a hidden or disabled Add, Remove, or Transfer player-slot target because those actions do not exist after admission.
- Keyboard Tab or directional controller input traverses; Enter/Space/controller Confirm activates; Escape/controller Back focuses Leave/End session rather than silently abandoning the session.
- Each participant must be able to assign established keyboard and detected supported controller presets only to that participant's owned local players.
- The lobby must permit the same local control preset for more than one player owned by the same participant.
- A control change must keep the established controller-rescan, detection, and in-round non-reassignment behavior.
- Differences between installed profiles or cosmetic assets must not change readiness, show a compatibility warning, or block Start match. Accepted person changes still clear readiness under the existing rules.
- Person replacement and accepted colors, hair, and headband must follow NET-VIS-018–024 atomically. The lobby adds no profile selector, preview, or appearance-only action.

Current representative: [SS-018 — dedicated controller lobby](../design/screenshots/README.md#current-ss-018).
