# NET-06 — Shared final summary

Functional authority: [NET-06](../../screens/network-summary.md), `NET-06-completed-host` / `NET-06-completed-guest`, hosting variant `NET-06-PUBLIC`, SUMMARY-VIEW-001–007 / SUMMARY-VIEW-AC-001–005, NET-PUB-008 and HSL-PUB-005–010. Structural authority: [NET-06](../wireframes/NET-06/NET-06.svg). Appearance authority: [Shared final presentation](../../design.md#shared-final-presentation), UX-FINAL-001–034 and UX-NET-06-001–007. These requirements replace the earlier menu shell; the legacy file stays in place and is not migrated.

The completed-result context uses the same compact OVER-02-derived scoreboard as Local Play, not the large final-window shell. Show one [cumulative score table](../../screens/network-summary.md#score-columns) beneath `---SCORE---`, and the fixed round-status strip beneath the scores. When the table fits, show no scrollbar, arrows, position labels, or reserved navigation row. Keep existing navigation only where the score table overflows. Outside the panel, keep the Guest waiting line and role actions; omit static result copy under UX-FINAL-012. This also applies to the retained NET-06 panel under an overlay.

- Dedicated session context must use `Dedicated session` wherever an existing summary region shows connection context.
- The role must remain the service-confirmed Host or Guest.
- Displayed score values, supported overflow navigation, and session-only persistence semantics must remain unchanged.
- Actions must retain the role-specific presentation in the functional contract.
- Confirmed termination must use the NET-08 or NET-09 presentation rather than claim that results were saved or the session can resume.

Do not add an endpoint, service-type region, winner marker, or separate result section. A permitted one-player completion uses the same scoreboard. A participant that only waited must not gain a score row. Complete outcome, settings, per-round, and supporting detail remains in the retained lobby. Interrupted results still bypass this screen.

The [SS-020 representative](../screenshots/README.md#current-ss-020) shows a fitting completed Host table. For constrained coverage, use a completed Guest result at 850 × 700 with 15 players across four teams and a supported 64 UTF-8-byte name that causes horizontal overflow. All team and player rows and complete names and score values must be reachable at the extremes of the applicable axes. Keep headings, the round-status strip, the waiting line, and `Leave` clear throughout. Existing dedicated native acceptance and deferrals remain unchanged.

Completed-result actions become available only on normal NET-06 entry after the final delay.
