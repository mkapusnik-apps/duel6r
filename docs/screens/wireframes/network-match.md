# NET-05 wireframe — Six-player LAN Deathmatch

Representative viewport: 1280 by 900 px. The gameplay renderer fills the client with one undivided arena.

[![NET-05 — Local-reference network shared arena](../../design/wireframes/NET-05/NET-05.svg)](../../design/wireframes/NET-05/NET-05.svg)

The [functional owner](../network-match.md), [NET-05 presentation owner](../../design/screens/NET-05.md) and [arena parity rules](../../design.md#local-and-network-arena-parity) govern current world/HUD relationships and role/hosting status. Structural variants remain [NET-05-W waiting](../../design/wireframes/NET-05/NET-05-W.svg), [NET-05-C confirmation](../../design/wireframes/NET-05/NET-05-C.svg), [NET-05-S active score](../../design/wireframes/NET-05/NET-05-S.svg) and [NET-05-R non-final result](../../design/wireframes/NET-05/NET-05-R.svg). The earlier planned/unimplemented status is historical; schematic rows do not change the existing six-player representative or evidence obligations.

- Existing arena, ranking, progress, event, and player-status presentation remains available.
- Compact textual network status does not obscure play or create player-specific views.
- Guest `Leave session` and host `End session` use consequence panels with Confirm and Cancel over this unchanged arena.
- Every unexpected host failure remains in guest `NET-07` through the fixed deadline; only a valid intentional End session notice accepted through the established session uses `NET-09`.
- Active-round batches evaluate one winner condition and may create `Session only • Interrupted • No winner`; non-final summaries preserve completed rounds before continue/interruption. Degraded-host-only continuation and other variants remain in the specification.
- Non-final limited-round results use the Local Play OVER-02 score core and in-panel round-status strip under [NET-05-R](../../design/screens/NET-05.md#non-final-round-summary-parity), with ranking navigation and role-specific controls unchanged.
- The non-final countdown appears only as `Next in <seconds>s` in the right half of the strip. Outside the panel, keep the outcome and the phase cue: `World active • 1s` before `Round frozen`.
- The countdown advances automatically.
- Only the host sees enabled `Advance round` and `End session` actions.
- Guests do not receive an advance action.
- The [final-round delay](../../design/screens/NET-05.md#final-round-delay) keeps the existing score dialog and phase line. Only the role's existing session button remains at the right. The frozen countdown leads to final results, not another round.
- The degraded-network state is a variant of this wireframe and is not a new screen.
- The representative variant shows the exact persistent text `Network connection degraded.` while complete canonical updates continue.
- During live play, the bottom status region uses a 16 px client-edge inset and standard 16 px gameplay text. Non-final summaries use the NET-05-R network-only footer.
- The bottom status region keeps 4 px of clear inner space around its text.
- The left-aligned status follows the [shared rule](../../design.md#existing-network-constraints).
- The degraded indication does not truncate or use an ellipsis.
- The status region grows upward to no more than three text rows when width requires wrapping.
- The status region does not make ranking, round progress, events, player status, or session actions unreadable.
- The degraded indication does not dim, freeze, divide, or replace the arena.
- A visible local-player correction keeps one sprite and moves it toward one latest accepted canonical position within 150 ms.
- A correction does not use a ghost, trail, flash, duplicate sprite, camera shift, or outcome effect.
- Full resynchronization may retain only the last complete accepted frame as non-current context.
- Retained resynchronization context shows `Last confirmed state` and `Synchronizing current state…` without partial progress.
- Recovery removes the degraded indication only after the approved supported-condition interval.
- The network status region is non-interactive and does not receive focus or capture gameplay input.
- The exact degraded text supplies a non-color status cue.
- All six local and remote players use accepted selected-person colors, hair, and headband through built-in player artwork and deterministic animation/entity mappings under NET-VIS-018–024.
- A locally usable named level background takes precedence over fallback selection.
- When the named background is not locally usable, every client derives the same built-in fallback from equal replicated session, match, round, and level logical identities and equal stable ordered eligible background lists.
- Full snapshot, equivalent incremental state, reconnect, and resynchronization keep that same fallback while those inputs remain equal.
- The fallback uses no gameplay RNG, canonical background field, profile fallback, or peer content.
- The fallback does not change gameplay, results, Local Play, visible copy, controls, or layout.
- Replicated Team color, Predator opacity, invisibility, and other visual gameplay states modify the default network visuals when applicable.
- Receiver profiles do not replace accepted appearance; peer files, assets, and scripts are not used.
- The client derives presentation from complete read-only replicated canonical state and does not advance a second gameplay simulation.
- Selected-person appearance follows NET-VIS-018–024 without a separate profile selector or layout change.
- The representative static artifact uses a level without a locally usable named background and shows the expected fallback for recorded identity inputs and the recorded eligible list.
- Supplementary temporal evidence shows equal-client convergence, continuity through incremental state, reconnect and resynchronization, named-background precedence, and existing correction/degraded/recovery behavior.
- Functional evidence varies identities until every eligible background has a demonstrated selection opportunity.

The [legacy SS-019 degraded-state recipe](https://github.com/mkapusnik-apps/duel6r/blob/dabdc89774962fac3e4951f46a6c5cfc6a18475a/docs/design/screenshots/legacy.md#ss-019) and [archived live Host capture](https://github.com/mkapusnik-apps/duel6r/blob/dabdc89774962fac3e4951f46a6c5cfc6a18475a/docs/design/screenshots/README.md#current-net-05-host) are distinct. The current [NET-05-W capture](../../design/screenshots/README.md#current-net-05-w) shows a Connected Guest waiting for the next round after Direct Join during undimmed active play, with no owned actor. It does not cover other waiting variants. See also the separate [non-final delay capture](../../design/screenshots/README.md#current-net-05-r) and the remaining [AP-N Guest gap](../../design/screenshots/README.md#current-ss-019), [confirmation gap](../../design/screenshots/README.md#current-ss-026), and [pre-winner score gap](../../design/screenshots/README.md#current-net-05-s).

Review correction: the representative arena includes an invisible body and held weapon; Predator without Invisibility keeps an opaque weapon. [NET-05-C](../../design/wireframes/NET-05/NET-05-C.svg) adds the explicit guest Leave confirmation (`SS-026`, 1280×720), preserving Confirm-then-Cancel focus. Active gameplay Return/Space never activate hidden actions; opening/held/repeated input cannot confirm. Tab is a discrete pre-winner toggle, not a release or modal action. The owning [match specification](../network-match.md) defines behavior; corrected evidence is pending.
