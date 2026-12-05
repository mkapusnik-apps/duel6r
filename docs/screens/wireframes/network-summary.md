# NET-06 wireframe — Compact completed scoreboard

Representative viewport: native 1280 by 900 px. The compact scoreboard retains the final arena behind the existing curtain.

[![NET-06 — Compact final scoreboard, network role variants](../../design/wireframes/NET-06/NET-06.svg)](../../design/wireframes/NET-06/NET-06.svg)

The [functional contract](../overlay-game-over.md#common-final-screen-contract), [NET-06 binding](../../design/screens/NET-06.md) and [appearance owner](../../design.md#shared-final-presentation) define the compact panel. Its body contains only the cumulative score table, with a single `---SCORE---` heading and no additional details or controls. External annotations are not UI.

- The exact `Session only` label is visible with the authoritative final results.
- This screen presents only a `Completed` result.
- The match outcome equals the configured final-round outcome.
- Outcome identities, settings, per-round results, and supplemental cumulative details remain in the [retained lobby result](../network-lobby.md#representative-layout), not in this panel.
- The cumulative ranking leader does not receive a champion label or treatment.
- Final-summary departure never reevaluates the completed outcome; the retained lobby result uses `Departed`.
- Guest Leave, full-deadline reconnect, and intentional host End session variants and confirmations remain in the specification.
- Keyboard/controller focus is explicit and does not depend on color.
- An interrupted result enters `NET-04` directly and never appears here.
- The table shows display names and Team group names with `K`, `A`, `D`, `K/D`, and `PTS`.
- The fitting table has no scrollbar, scroll arrows, position feedback, or empty navigation row. When the table overflows, keep the heading and column headings visible above the bounded body, with feedback only for the overflowing axes. The fixed in-panel footer shows final `Rounds` on the left and `End of Game` on the right. Required status/persistence/waiting copy and role actions remain outside the panel.
- Wide result tables provide an internal horizontal scroll control and keep their column headings visible.

Representative: [NET-06 / SS-020 compact final](../../design/screenshots/README.md#current-ss-020).
