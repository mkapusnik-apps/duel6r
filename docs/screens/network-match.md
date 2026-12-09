# NET-05 — Network match shared arena

## Status, purpose, and requirements

Current functional target: [NET-ADM-001 through NET-ADM-016 and NET-SOLO-001 through NET-SOLO-006](../network-play-first-release.md) permit hosted solo play and ongoing admission. `NET-05-live-arrival` spawns immediately only strictly before the first-round outcome, preserving world/mode/timers. Other ongoing admissions enter `NET-05-waiting-for-next-round`: Connected, undimmed arena, textual Waiting roster markers without owned actors or living/winner treatment. Persistent feedback is `Your players join next round.` when another round remains, otherwise `Waiting for the next match.` Authoritative eligible spawn or final outcome clears waiting feedback; final outcome uses existing completion presentation. Final active waiting adds no extra round, retains lobby ownership, and promises no next-match start. Existing leave/score actions remain unchanged.

### Public pilot functional contract

`NET-05-PUBLIC` applies the existing authoritative match behavior under `NET-PUB-008`. The dedicated controller has the existing host's session-control permissions, not service-process ownership. Controller End uses the confirmation and destinations in the [NET-04 public contract](network-lobby.md). Guest Leave preserves existing guest removal. Controller or guest contact loss enters `NET-07`; confirmed maintenance or controller-expiry notices enter `NET-08`; confirmed intentional controller end enters the other participants' `NET-09`. No public-mode action changes local statistics or Elo.

Functional acceptance: `NET-PUB-AC-002`, `NET-PUB-AC-003`, `NET-PUB-AC-006`, and `HSL-PUB-AC-002` cover gameplay permissions, confirmations, and these interruption outcomes. UX owns the public role and status presentation.

This screen is implemented and accepted for issue #38 at checkpoint `e70a057819c97100b083c3cdaae5dc24566435cd`. It presents the authoritative network match in the existing undivided shared arena. It implements `NET-AC-004`, `NET-AC-005`, `NET-AC-007`, `NET-AC-009` through `NET-AC-014`, `NET-AC-016`, `NET-AC-017`, and `NET-AC-018` in [`docs/network-play-first-release.md`](../network-play-first-release.md) alongside unchanged local gameplay presentation requirements. Its degraded-network, visible-correction, and recovery variants implement `NRP-BUD-001` through `NRP-BUD-007`, `NRP-PRS-001` through `NRP-PRS-011`, `NRP-REC-001` through `NRP-REC-012`, `NRP-AUT-001` through `NRP-AUT-006`, and `NRP-AC-001` through `NRP-AC-014` in [`docs/network-responsiveness-and-recovery.md`](../network-responsiveness-and-recovery.md).
It preserves `INP-011` through `INP-016` and implements `NIN-OWN-006`, `NIN-BOUND-003`, and `NIN-COMP-AC-001` through `NIN-COMP-AC-004` in [`docs/network-authoritative-player-input.md`](../network-authoritative-player-input.md).
It implements `NET-VIS-003` through `NET-VIS-017` and `NET-VIS-AC-002` through `NET-VIS-AC-008`. It consumes updated `REP-028`, `REP-041`, `REP-AC-002`, `REP-AC-012`, `REP-PRES-001` through `REP-PRES-009`, and `REP-PRES-AC-001` through `REP-PRES-AC-004` from [`docs/network-state-replication.md`](../network-state-replication.md). It consumes `AHM-PRES-001` through `AHM-PRES-003` and `AHM-PRES-AC-001` from [`docs/network-authoritative-headless-match.md`](../network-authoritative-headless-match.md). It also consumes `CMP-VIS-001` through `CMP-VIS-004`, `CMP-VIS-AC-001`, and updated `AC-012` from [`docs/network-compatibility-and-admission.md`](../network-compatibility-and-admission.md).

The host starts this screen from `NET-04` after all participants are ready and clears any prior retained result. Match completion enters `NET-06`; unexpected host contact failure enters guest `NET-07`. Only a valid End session notice accepted through the current established session enters guest `NET-09`.

The [common arena presentation contract](play-fullscreen.md#common-arena-presentation-contract) owns `PRES-ARENA-001`–`PRES-ARENA-012` and `PRES-ARENA-AC-001`–`PRES-ARENA-AC-005`. It applies to live play, both round-end phases, waiting views, and retained or restored arena context. Network settings, ownership, input, timing, solo/waiting rules, and outcome authority remain unchanged. Whole final-screen presentation follows [SUMMARY-VIEW](overlay-game-over.md#common-final-screen-contract), not the active-round or non-final score overlay.

Non-final round-summary content follows [UI-RND-011–013 and AC-RND-001](../features.md#status-ranking-and-shared-arena-view). [NET-05-R](../design/screens/NET-05.md#non-final-round-summary-parity) uses Local Play OVER-02 as its appearance reference while retaining this screen's network status, outcome/countdown, navigation, and role-specific controls. NET-05-R does not apply to the [final-round delay](#final-round-delay) or NET-06.

## Representative layout

- Fill the client with one undivided arena showing the complete level and all currently spawned players, including a one-player hosted round. Waiting roster entries have no actor.
- Preserve existing world, ranking, round progress, event, and player-status presentation.
- Add only the compact network status below without obscuring required play.
- The representative state is a six-player LAN Deathmatch at 1280 by 900 during a sustained degraded-network condition while complete canonical updates continue.
- Every local and remote player must use built-in network artwork with the accepted selected-person appearance under NET-VIS-018–024.
- Receivers must not use local profiles to replace accepted colors, hair, or headband, or use peer profiles/assets to select player animations or visual resources.
- Player names must remain distinct from player appearance selection.
- Use the level's named background when it is locally usable.
- When the named background is not locally usable, show the deterministic built-in fallback selected from the stable ordered eligible background list.
- Do not add fallback status copy, a fallback control, or layout space for fallback selection.

## Status hierarchy and allocation

- The arena must remain the primary visual region.
- The existing ranking, round progress, event text, and player status must remain above world imagery.
- A compact network status region must align to the bottom edge of the client.
- The network status region must keep a 16 px inset from the left, right, and bottom client edges during live play. Non-final summaries use the [NET-05-R network-only footer](../design/screens/NET-05.md#non-final-round-summary-parity).
- The network status region must use standard 16 px gameplay text.
- The network status region must use a flat translucent `info-surface` behind `info-text`.
- The network status region must keep 4 px of clear inner space around its text.
- The [shared status rule](../design.md#existing-network-constraints) governs the left-aligned role, hosting label and connection state, plus applicable directory and network-quality feedback.
- The degraded indication must have priority over the other status text when width is constrained.
- The degraded indication must not truncate, clip, scroll, or use an ellipsis.
- Other status phrases may wrap only at word boundaries.
- A wrapped status region must grow upward in 16 px rows.
- A wrapped status region must not exceed three rows.
- The status region must not make ranking, round progress, event text, player status, or session actions unreadable.
- A blocking confirmation panel must render above the network status region.

## Responsive behavior

- The gameplay renderer must fill each supported desktop client.
- The arena must remain one undivided view at each supported desktop viewport.
- The complete degraded indication must remain visible at the 1280 by 720 evaluation minimum.
- The status region must not change world scale, camera bounds, or player-specific allocation.

## Degraded, correction, and recovery states

- The supported state must show `Connected` without the degraded indication.
- The client must add `Network connection degraded.` after the sustained breach in `NRP-REC-001` or `NRP-REC-002`.
- The degraded indication must remain persistent while the degraded state applies.
- The degraded indication must not say that the participant disconnected.
- The degraded indication must not say that the host ended the session.
- The degraded state must keep presenting the latest complete accepted canonical state while updates continue.
- The degraded state must not dim, freeze, divide, or replace the arena.
- The degraded state must not add a modal panel or capture player input.
- A predicted local-player correction must keep one visible local-player sprite.
- The correction must move that sprite toward one latest accepted canonical position.
- The correction must finish within 150 ms after acceptance of that canonical state.
- The correction must not alternate between an older and a newer accepted position.
- The correction must not create a ghost, trail, flash, duplicate sprite, camera shift, or outcome effect.
- The correction must not change another player's visible state.
- The correction must not predict a shot, hit, pickup, bonus, damage, death, score, winner, or progression outcome.
- Authoritative outcomes must use their unchanged gameplay presentation.
- Full resynchronization may keep the last complete accepted frame as context.
- Retained resynchronization context must show `Last confirmed state`.
- Retained resynchronization context must show `Synchronizing current state…`.
- Retained resynchronization context must not show a percentage, partial-state count, or another recovery-progress value.
- Full resynchronization must replace retained context only with the latest complete valid full state.
- Recovery must not visibly rewind match time.
- Recovery must not repeat an event.
- Recovery must not restore a removed entity.
- The client must remove the degraded indication after all applicable budgets remain satisfied for three continuous seconds.
- The client must present current canonical state without the degraded indication within five seconds after supported conditions return.
- A closed guest transport must replace `NET-05` with `NET-07`.

## Interaction, focus, and accessibility

PR #83 corrected presentation requires replacement evidence. Return and Space during active gameplay must never activate an invisible session action. Only an explicitly opened confirmation captures confirmation input; opening input, key repeats, and held controller input must not accept a newly opened dialog or newly displayed round action. Keep the existing Confirm-then-Cancel order and initial focus. Tab toggles the pre-winner score overlay on a discrete press only, not release, repeat, or while a modal is open; it must not dismiss a completed round result.

The explicit confirmation variant [NET-05-C](../design/wireframes/NET-05/NET-05-C.svg), captured by `SS-026`, keeps a centered bounded consequence panel over the arena, with at least 16 px client inset and 8 px between controls. Wrap exact consequence copy within the panel. The existing six-player degraded representative `SS-019` must include authoritative Invisibility on both body and held weapon; Predator alone dims only the body.

- The network status region must be non-interactive.
- The network status region must not receive keyboard, controller, or pointer focus.
- The network status region must not add a pointer or touch target.
- The network status region must not capture gameplay input.
- The exact degraded text must provide the primary degraded-state cue.
- Color or motion may reinforce the degraded state but must not replace the text.
- The degraded text must remain continuously available and must not use a transient toast.
- The degraded text must keep the contrast of `info-text` on `info-surface` over every arena background.
- A movement correction must not use flashing feedback.
- Existing session-action focus and confirmation containment must remain unchanged.

## Navigation and significant variants

- Each participant's devices control only that participant's local players; all world and score outcomes are authoritative.
- Tab continues to show the applicable authoritative score overlay. Network score context is `Session only`.
- Guest `Leave session` opens `Leave session? Your players will be removed immediately and the match will continue without reconnect.` Confirm returns that guest directly to `MENU-01`; Cancel returns to active play. Leaving is immediate and is not a pause.
- Host `End session` opens `End session for everyone?` Confirm returns the host directly to `MENU-01` and guests that accept the valid notice enter host-ended `NET-09`; Cancel returns to active play.
- A guest transport loss replaces that guest's view with `NET-07`; other connected participants continue seeing the live arena and a textual reconnecting status for reserved players.
- Spawned reserved players receive no input; living reserved players remain valid targets. Dead and living spawned membership counts for opposition until removal. Waiting reserved players have no body or winner role and spawn only at their eligible start under existing no-input rules.
- Active-round same-clock Leave/expiry is removed atomically without combat statistics. Before outcome, evaluate once under mode-specific opposition/solo rules; one remaining roster player continues without interruption. An established outcome is immutable.
- Non-final-delay removal preserves the completed outcome and continues normal next-round progression with one or more roster players, reevaluating opposition at that start.
- Contact loss, silence, refusal, unreachable, reset, timeout, host crash, host-machine/listener loss, temporary failure, or no response shows guest `NET-07` for the full original deadline. Only an accepted intentional host End notice shows `NET-09`; there is no migration.
- A round outcome must start one six-second round-end phase.
- The first second must show that arena updates continue.
- The final five seconds must show a frozen round state and a countdown to the next round or, after the last round, to final results.
- In a non-final summary, use the authoritative remaining round-end time for [OVER-02's next-round countdown](overlay-round-over.md#states-controls-and-recovery) in both phases. Keep `World active • 1s` and `Round frozen` as distinct phase cues outside the score panel. Do not repeat the next-round countdown there.
- A non-final round must advance automatically when the countdown ends.
- The host may activate `Advance round` only after the round outcome exists and another configured round remains.
- A guest must not receive an `Advance round` action.
- An arbitrary key press must not advance a network round.
- Shift+F1 must not force advancement before a winner exists.
- Host `End session` must remain distinct from round advancement.
- Accepted host `End session` must discard all session-only results.

### Final-round delay

- After the authoritative outcome of the last configured round, retain `World active • 1s` during the first-second active phase. During the frozen phase show `Round frozen • Final results in <seconds>s` instead of a next-round countdown. Use the authoritative remaining delay rounded up to whole seconds; show `1s` as the minimum while the delay is visible.
- In both phases, omit `Advance round` entirely. It must not be a focus stop, pointer target, or activation through keyboard, controller, or a shortcut such as F9. The former button area and advance input must not trigger another session action. The host retains `End session`, the guest retains `Leave session`, and existing ranking navigation, phase-specific input ownership, and confirmation protections remain unchanged.
- On normal completion, enter [NET-06](network-summary.md) automatically when the existing authoritative delay ends. Do not start another round or require user input. Completed-result actions are available only in NET-06.

## Truthful copy, disabled reasons, and input

- The screen must never show `Paused for reconnect`; active-round simulation continues.
- Text must distinguish `Guest reconnecting (24s)` from an intentional departure or expired reservation.
- Existing gameplay controls remain unchanged. Session actions use deterministic keyboard/controller focus. Confirmation actions are `Leave session`/`Cancel` for guests and `End session`/`Cancel` for the host and do not capture player controls unless visibly open.
- No join, invite, migration, account, or persistent-statistics action may appear during the match.
- Phase and countdown text must remain visible without reliance on curtain motion or color.
- Only the host may receive focus on `Advance round` or `End session`.
- Local Play advancement, scripting, and persistence behavior must remain unchanged. Common arena and final-screen presentation follow `PRES-ARENA` and `SUMMARY-VIEW`.
- Solo feedback derives only from authoritative mode-appropriate opposition/outcome state. Solo play is not pause, victory, or failure. No living current-round players uses normal completed no-winner presentation, delay, and limit, including last-living death, Leave, or expiry; waiting does not prevent completion. With opposition normal mode winner rules apply.
- Waiting feedback stays above network status, wraps at 1280 × 720, and must not dim the arena, capture focus/input, or add a new action. Waiting excludes gameplay input, damage, pickups, winner/survival/statistics/result participation until normal eligible spawn.
- Each established keyboard or controller action must affect only an owned player through the network session.
- Move left, move right, jump, crouch, shoot, pick a weapon, and show status must keep their established meanings.
- Double-jump, weapon-pick eligibility and drop-first behavior, five-second status display, and dead-player input behavior must remain unchanged.
- A controller connection change during the round must not reassign a player automatically.
- The graphical client must collect local device input, but the authoritative service must not initialize a renderer, audio, or local input device.
- The client must derive player animation and entity visuals from complete read-only replicated state, accepted base appearance, and the built-in network visual set.
- The client must not create or advance a second gameplay simulation for presentation.
- A full snapshot and equivalent incremental state must select the same accepted appearance and current network visuals under REP-PRES-002–006.
- A full snapshot and equivalent incremental state must select the same fallback background when the replicated session, match, round, and level logical identities and eligible background list are equal.
- Reconnect and resynchronization must restore that same fallback background when those inputs remain equal.
- The authoritative gameplay seed must not select or change the fallback background.
- The authoritative service must not select, seed, or replicate the fallback as canonical state or include it in the session-only result.
- A profile or peer resource must not provide the fallback background.
- Network fallback selection must not change gameplay, results, or Local Play background behavior.
- Equal supported releases presenting the same replicated canonical state must select the same player skin, animation, and entity visual.
- Authoritative Team colors, Predator opacity, invisibility, and other replicated visual gameplay states must modify the default network visuals as defined by canonical state.
- Owner-resolved colors, hair, and headband customize built-in player artwork only through accepted state; receiver profiles must not change that appearance, animation, or visual resource.
- A client must not load a peer profile, file, or script as a visual fallback.
- Selected-person appearance follows NET-VIS-018–024. Profile files, peer assets/scripts, and new profile-selection UI remain outside scope.

## Observable acceptance and evidence

- A static artifact must show one complete 1280 by 900 client without external window chrome.
- The artifact must show six living players in one complete LAN Deathmatch arena.
- The artifact must show accepted colors, hair, and headband through built-in artwork for all six local and remote players.
- The artifact setup must disclose each owner's selected appearance; a receiver's missing or different profile must not replace accepted values.
- The artifact must not show a separate profile-selection control or peer-selected artwork.
- The artifact must show ranking, round progress, event text, and player status without status overlap.
- The AP-N representative artifact must show `Guest`, `LAN session`, and `Connected` under the shared status rule.
- The artifact must show the exact text `Network connection degraded.` during a sustained budget breach.
- The artifact must use a level with no locally usable named background and must visibly show the expected built-in fallback for the recorded identity tuple and eligible background list.
- The artifact must not show reconnect, disconnect, pause, or host-end copy.
- The artifact must keep the degraded indication fully readable without clipping or truncation.
- The canonical screenshot matrix must keep exactly one representative artifact for this wireframe.
- The evidence packet must record the replicated session, match, round, and level logical identities, the stable ordered eligible background list, named-background usability, and selected local background filename without adding that data to the UI.
- A supplementary recording should show supported remote motion, one visible local correction, degraded entry, and recovery clearance.
- The recording must show two supported clients with equal identity inputs and equal eligible lists presenting the same fallback background.
- The recording must show the same fallback after equivalent incremental state, reconnect, and resynchronization.
- A separate named-background segment must show every client using the locally usable named background instead of fallback.
- The recording should show that correction converges within 150 ms.
- The recording should show that degraded text clears only after three continuous supported seconds.
- The recording should show current canonical presentation without the degraded indication within five seconds of restored supported conditions.
- Functional evidence must measure all non-static timing, authority, state-integrity, player-count, and Local Play requirements.
- Functional evidence must vary controlled identity tuples and show that every item in the eligible background list can be selected.
- Functional evidence must show that fallback selection uses no gameplay RNG, canonical background field, profile fallback, or peer content and does not change canonical state or results.

The [legacy SS-019 degraded-state recipe](https://github.com/mkapusnik-apps/duel6r/blob/dabdc89774962fac3e4951f46a6c5cfc6a18475a/docs/design/screenshots/legacy.md#ss-019) and [archived live Host capture](https://github.com/mkapusnik-apps/duel6r/blob/dabdc89774962fac3e4951f46a6c5cfc6a18475a/docs/design/screenshots/README.md#current-net-05-host) cover distinct states. The current [NET-05-W capture](../design/screenshots/README.md#current-net-05-w) shows a Connected Guest waiting for the next round after Direct Join during undimmed active play, with no owned actor. It does not cover other waiting variants. The [AP-N Guest gap](../design/screenshots/README.md#current-ss-019) and [pre-winner score gap](../design/screenshots/README.md#current-net-05-s) remain. The separate [non-final delay capture](../design/screenshots/README.md#current-net-05-r) does not establish degraded recovery or Invisibility.
