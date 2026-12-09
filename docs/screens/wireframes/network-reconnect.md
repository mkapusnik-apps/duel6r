# NET-07 wireframe — Guest reconnect at 24 seconds

Representative viewport: 1280 by 900 px with retained arena context.

[![NET-07 — Guest reconnect with 24 seconds remaining](../../design/wireframes/NET-07/NET-07.svg)](../../design/wireframes/NET-07/NET-07.svg)

The [functional owner](../network-reconnect.md), [NET-07 presentation owner](../../design/screens/NET-07.md) and [unified reconnect presentation](../../design.md#net-07--reconnect-presentation) retain authority. The background is `Last confirmed state`, not live client simulation; the authoritative match continues elsewhere. The SVG's external annotations explain Host/controller substitution, positive countdown and retained context without creating a new state or capture requirement. Earlier planned/unimplemented wording is historical.

- The positive ceiling countdown, continued simulation, reserved-player behavior, and action consequence are textual; active reconnect never shows `0`.
- `Leave session` opens `Leave session? Your reserved players will be removed now and reconnect will stop.` Confirm and Cancel follow the [screen contract](../network-reconnect.md#truthful-copy-focus-and-input).
- Resolution, refusal, unreachable, reset, timeout, host crash, host-machine/listener loss, temporary failure, and no response remain retryable in this state against the original deadline.
- Outcome order is accepted intentional host End notice, accepted restore, terminal rejection, retryable ambiguity, then deadline expiry.
- Expiry enters `NET-08` with `Reconnect time expired. The session could not be restored.` and never claims host end or player removal. Lifecycle-specific host-side batching and terminal variants remain in the specification.
- The state offers no Pause or host-migration action.
- The centered panel is no wider than 640 px, keeps a 16 px client-edge clearance, wraps prose, and keeps the countdown and Leave session action visible.
- The retained arena keeps accepted player appearance and effect state from the last complete accepted state without receiver-profile lookup, rerandomization, or advancing effects; current restoration follows NET-VIS-022–024.
- The reservation retains the same admitted player slots, identities, and ownership.
- Successful reconnect restores those same slots and ownership without add, remove, replacement, reorder, or transfer.
- Leave or authoritative expiry removes all slots owned by the participant, and their identities are not reused during the session.

Current representative: [SS-021 — dedicated controller reconnecting](../../design/screenshots/README.md#current-ss-021). The [earlier Guest reconnect recipe](https://github.com/mkapusnik-apps/duel6r/blob/dabdc89774962fac3e4951f46a6c5cfc6a18475a/docs/design/screenshots/legacy.md#ss-021) is separate.
