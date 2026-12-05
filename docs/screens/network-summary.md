# NET-06 — Final network session summary

## Status, purpose, and requirements

### Public pilot functional contract

`NET-06-PUBLIC` retains the existing completed, session-only summary under `NET-PUB-008`. The controller has the existing host Return to lobby and End session permissions. Controller End uses the confirmation and destinations in the [NET-04 public contract](network-lobby.md). Guests retain Leave. All dedicated participants use `NET-07` on ambiguous contact loss. Confirmed terminal notices use the outcomes in HSL-PUB-005 through HSL-PUB-010; maintenance does not offer saved results or session restoration.

Functional acceptance: `NET-PUB-AC-002`–`NET-PUB-AC-004`, `NET-PUB-AC-006`, and `HSL-PUB-AC-002` cover permissions, return to lobby, result lifetime, and interruption. UX owns public role and status presentation.

This screen presents a completed authoritative match result without implying local persistence. It implements `NET-AC-010`, `NET-AC-011`, `NET-AC-014`, `NET-AC-016`, `NET-AC-017`, and `NET-AC-018` in [network play](../network-play-first-release.md), and `SUMMARY-VIEW-001`–`SUMMARY-VIEW-007` in the [common final-screen contract](overlay-game-over.md#common-final-screen-contract). `NET-06-completed-host` and `NET-06-completed-guest` share the whole-screen presentation with local `OVER-03`; their functional permissions remain different.

Normal match completion enters from `NET-05`. An interrupted match enters `NET-04` directly and never enters this screen. Host Return to lobby sends all connected participants to `NET-04` with readiness cleared; guest Leave returns to `NET-01`; unexpected host contact failure enters guest `NET-07`. Only a valid End session notice accepted through the current established session enters guest `NET-09`.

## Required result content

UX owns the common whole-screen appearance in [design.md](../design.md) and [NET-06](../design/screens/NET-06.md). The same score-only presentation applies when the completed screen is retained beneath a confirmation, reconnect, or terminal overlay.

- Use the common final-screen presentation under `SUMMARY-VIEW-001`–`SUMMARY-VIEW-007`.
- Show result state `Completed`.
- Show one cumulative scoreboard under the single `---SCORE---` strip. Keep the completed-round count and `End of Game` in the [shared final round-status strip](../design.md#shared-final-presentation). Do not show a separate `SCORE` title, `Cumulative ranking` caption, winner or outcome detail, match settings, per-round results, or supplemental cumulative player or team detail.
- Keep exact `Session only` and `Not saved to local statistics or Elo` copy in the compact network supporting region outside the scrolling table.
- Show host-only `Return to lobby` and `End session`; guests see a waiting status and `Leave`.
- Keep status, the final footer, and role actions visible while the score table scrolls.
- Allow existing navigation only on axes where the score table actually overflows. Do not show navigation controls, position feedback, a scrollbar, or an empty navigation row when the table fits. Keep complete scores and supported 64 UTF-8-byte display names accessible without splitting characters.

### Score columns

The score table must show player display names and exactly `K`, `A`, `D`, `K/D`, and `PTS`, in that order, matching Local Play. These mean kills, assists, deaths, kills-to-deaths ratio, and points. Use Local Play's existing integer and two-decimal K/D display convention, including its truncation and zero-death case.

Cumulative scores retain their completed-round scope. Team score rows must show summed player K, A, D, and PTS, with K/D calculated from the team's total kills and deaths rather than summed player ratios. Preserve authoritative player/team ordering and membership.

The complete authoritative result remains available in [retained `NET-04-R` results](network-lobby.md#representative-layout), not as additional NET-06 content. The match outcome remains the configured final-round outcome, including `No winner` where applicable. The scoreboard does not identify a winner from its ranking. Active-play Tab, live ranking, non-final summaries, and the final-round delay retain their existing contracts.

## Navigation and significant variants

- The host can return all connected participants to `NET-04`; readiness is cleared and the completed result remains `Session only` in the lobby until a new match starts and clears it.
- Host End session opens `End session for everyone?` Confirm sends the host to `NET-01`, guests to host-ended `NET-09`, and discards session results; Cancel returns to the summary.
- Guest Leave opens `Leave session? Your players will be removed and you will return to Network.` Confirm enters guest `NET-01`; Cancel returns to the summary. A departed participant remains labeled `Departed` in retained result rows for participants still in session.
- An unintentional guest disconnect receives the original host-clock 30-second reservation through `NET-07` and returns to the current summary on strictly-before-deadline success.
- Final-summary removal never reevaluates or replaces the completed match outcome; the retained lobby result labels affected rows `Departed`.
- Accepted intentional host End enters `NET-09` and discards the result; every unexpected host failure remains guest `NET-07` until terminal rejection or deadline expiry.
- Starting a new match clears this result set; no result survives as local persistence.
- The summary must not offer Save, Elo update, account upload, or local-statistics merge.
- Player rows must rank by total points, wins, damage, and authoritative roster order in descending precedence.
- Team rows must rank by team point total and then Alpha, Bravo, Charlie, and Delta.
- Player rows inside a team must use the player ranking rules.
- A ranking leader must not receive a champion label or treatment.
- Total points must equal kills plus wins plus assists minus penalties.
- The result must not show Elo, Elo trend, Elo game count, local person records, saved profile state, endpoints, credentials, or persistent history.

## Truthful copy, disabled reasons, and input

- `Session only` must remain visible without relying on tooltip or color.
- `Completed` must remain visible as text.
- Column headings must identify every displayed result value.
- The table must not imply that the highest cumulative rank is the match outcome.
- Result content must not disclose an endpoint, credential, raw filesystem value, or peer-supplied diagnostic value.
- Guests see `Waiting for host to return to lobby or end session`; disabled host actions must not appear enabled.
- Focus order is Return to lobby → End session for host, or Leave for guest. Confirmation dialogs have Confirm then Cancel and retain visible focus.
- Keyboard arrows/Tab and controller directions traverse; Enter/Space/controller Confirm activates; Escape/controller Back opens the applicable Leave/End confirmation.

## Acceptance

`SUMMARY-VIEW-AC-001`–`SUMMARY-VIEW-AC-005` cover common appearance, result meaning, complete score access, permissions, and persistence. `NET-RES-AC-001` covers complete departed and multiwinner detail in the retained lobby. Network round completion must retain its final delay before this screen; shared local appearance must not expose Return to lobby early. End session retains its existing availability during `NET-05`. Waiting players must not gain result rows before participation.

On a fitting completed result, verify the exact score columns and no details or navigation furniture. On a constrained result, verify access to all cumulative rows and full names and values through existing navigation, with feedback only for the overflowing axes. Verify that returning to the lobby preserves its full result detail and readiness reset.

UX owns the coordinated representative coverage, including the [current SS-020 compact final capture](../design/screenshots/README.md#current-ss-020). Earlier visual artifacts do not establish acceptance of the common final-screen appearance.
