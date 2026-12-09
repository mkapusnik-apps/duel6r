# NET-08 wireframe — Host unreachable

Representative desktop context: 1920 by 1080 px with the scaled 850 by 700 retro canvas.

[![NET-08 — Initial direct connection failure](../../design/wireframes/NET-08/NET-08.svg)](../../design/wireframes/NET-08/NET-08.svg)

The [functional owner](../network-failure.md) and [NET-08 presentation owner](../../design/screens/NET-08.md) govern exact copy, eligible actions, Password/security variants and selected-origin browser recovery. This SVG converts the existing direct `Host unreachable.` example; it does not replace the current implementation screenshot scenario or imply Retry eligibility for another failure. The earlier planned/unimplemented status is historical. Monochrome shapes and external annotations do not change production styling.

- The screen names the confirmed reason.
- A guest initial-connection failure preserves the locally entered endpoint context.
- A host-service lifecycle failure omits endpoint and process context.
- Retry remains visible but shows a reason when disabled.
- Initial admission and transport failures use the fixed product precedence and non-disclosing copy. Invalid complete host admission messages use `Connection ended before admission completed.`; an offer alone is not success. Endpoint validation remains inline in `NET-03`.
- Eligible Retry repeats retained data after cleanup; Edit setup returns to retained `NET-02` or `NET-03`. Use the [product-owned exit](../network-failure.md#exit-and-contextual-return).
- Host port unavailable, generic start failure, exit before readiness, and startup timeout use the exact copy in the specification.
- Retry stays disabled with `Cleanup in progress.` until final cleanup completes.
- Post-readiness `Hosted session stopped unexpectedly.` always disables Retry and directs the host to Edit setup for a new session.
- Terminal reconnect rejection and expiry disable Retry when the original reservation cannot restore. Expiry copy never claims host end or player removal.
- Compatibility, capacity, timeout, terminal reconnect, expiry, host-local `Hosted session stopped unexpectedly.`, and guest-local `Local gameplay content is invalid. Restore the supported gameplay content and restart the application.` variants remain in the specification. Guest-local invalid content disables Retry until restart, retains `NET-03` setup for Edit setup, and starts no connection. Only accepted intentional host End uses guest `NET-09`.
- The specification supplies exact copy and destinations for every issue #30 outcome.
- The specification supplies exact copy and destinations for invalid authoritative settings, unavailable content, runtime failure, and cleanup failure from issue #32.
- Invalid settings return to editable `NET-04` with readiness cleared.
- Unavailable content blocks Start match and keeps host-only End session available.
- Runtime failure maps the host to the existing hosted-session failure presentation and keeps guests out of intentional host-end presentation.
- Cleanup failure is operational-only in issue #32 and has no approved graphical destination or action.
- Each reason remains persistent text, and each disabled Retry state includes a textual reason.
- The reason region may scroll, but the state heading and enabled recovery actions remain visible.
- Recovery actions wrap in reading order before their captions clip or overlap.

The [archived Direct `Host unreachable.` capture](https://github.com/mkapusnik-apps/duel6r/blob/dabdc89774962fac3e4951f46a6c5cfc6a18475a/docs/design/screenshots/README.md#current-net-08-direct) and [legacy SS-022 recipe](https://github.com/mkapusnik-apps/duel6r/blob/dabdc89774962fac3e4951f46a6c5cfc6a18475a/docs/design/screenshots/legacy.md#ss-022) are separate from the [current browser Password-rejection capture](../../design/screenshots/README.md#net-08-browser-password-rejection).
