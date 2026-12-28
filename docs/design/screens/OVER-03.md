# OVER-03 — Local shared final summary

Functional authority: [OVER-03](../../screens/overlay-game-over.md), SUMMARY-VIEW-001–007, LIF-018–029, SCO-022–023, UI-GAME. States are `OVER-03-final-wait` and `OVER-03-completed`. Structural authority: [OVER-03](../wireframes/OVER-03/OVER-03.svg). Appearance authority: [Shared final presentation](../design-system.md#shared-final-presentation), UX-FINAL-001–034. This binding does not duplicate the common shell requirements or migrate the legacy design system.

All finite local final results use the OVER-02 content-sized score panel over the retained arena/curtain, with one `---SCORE---` heading and a distinct round-status strip inside the panel. Do not wrap that table in a large final window. Omit the separate SCORE title, Local Play, Match outcome, Last completed round, Cumulative ranking and Player / team captions, including their empty allocations. A fitting table stays client-centered. The [single appearance owner](../design-system.md#shared-final-presentation) defines geometry and the shared network treatment. The final-wait and completed states use the same strip; active Tab, unlimited matches and the arena remain unchanged.

Local content retains the available cumulative K, A, D, K/D and PTS values and Team nesting. It does not acquire invented network identities, ownership, session-only disclaimers, per-round records or settings that the local functional contract does not provide. Local statistics and eligible completed limited Deathmatch Elo remain product-owned and unchanged. The presentation must not assert a successful save merely because it has a completed result. No new Exit button, network confirmation, auto-dismissal or next-round action is introduced.

## Approved local result navigation

The completed-round count, completion timing, local result fields, established outcomes, ranking and persistence stay unchanged. Caption removal is not outcome removal or winner inference. Local Play has no network status/action allocation, exit button, replacement outcome panel or guidance copy. Overflow feedback appears only when needed.

The approved [local completed-result navigation contract](../../screens/overlay-game-over.md#local-completed-result-navigation), SUMMARY-LOCAL-NAV-001–005, supplies the input binding for UX-FINAL-020–026. The functional decision is closed; specification and coverage are ready for implementation.

Use the approved bounded wheel/Page Up/Down navigation and Shift horizontal variants only in the completed result context, with wheel input scoped to the result body. Preserve console precedence, final-wait input isolation, existing exit/player/controller behavior and unchanged network navigation under that contract. No new controller binding, exit control or confirmation is introduced. Ordinary two-player and 15-player/four-team content uses the same layout; content extremes do not add a new screen or mobile presentation class.

Its short ordinary completion proves compact geometry; a one-round Team completion may cover overflow. Do not inherit the old twelve-round/nonleader-winner capture recipe for removed outcome chrome. Local exit/persistence and scroll/input ownership retain source-tied behavioral evidence; a still cannot prove them.
