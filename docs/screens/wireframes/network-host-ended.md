# NET-09 wireframe — Host-ended session overlay

Representative viewport: 1280 by 900 px with the last authoritative arena context. The same blocking panel overlays the last lobby, summary, or reconnect context without imposing a fixed 850 by 700 canvas.

[![NET-09 — Confirmed intentional host-ended session](../../design/wireframes/NET-09/NET-09.svg)](../../design/wireframes/NET-09/NET-09.svg)

The [functional owner](../network-host-ended.md), [NET-09 presentation owner](../../design/screens/NET-09.md) and [unified intentional-end presentation](../../design.md#net-09--intentional-host-end-presentation) govern cause, retained context, copy and recovery. External annotations are not UI. The SVG preserves the existing terminal panel; the earlier planned/unimplemented status is historical.

- The representative state uses only the fixed valid host-end copy shown above.
- Intentional terminal outcome, no migration/resume, and no persistence are explicit text.
- Silence, refusal, unreachable, reset, timeout, host crash, host-machine/listener loss, temporary failure, no response, terminal rejection, and deadline expiry cannot produce this overlay.
- Normal application shutdown, forced termination, and hosted-service failure cannot produce this overlay.
- Lobby, summary, and reconnect-context variants remain in the specification.
- The [exit action](../network-host-ended.md#truthful-copy-focus-and-input) is the only action and is keyboard/controller focused by default.
- The centered panel is no wider than 640 px, keeps a 16 px client-edge clearance, wraps its fixed copy, and keeps its heading and only action visible.
- The retained arena keeps accepted player appearance and effect state from the last complete accepted state without receiver-profile lookup, rerandomization, or advancing effects, under NET-VIS-022–024.

Current representative: [SS-023 — dedicated Guest after an intentional End](../../design/screenshots/README.md#current-ss-023).
