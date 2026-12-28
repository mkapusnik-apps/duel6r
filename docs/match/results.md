# Status, ranking, and shared arena view

The **shared arena view** is one gameplay view that shows the whole level to all players.

- **UI-001** The game must use the shared arena view for every match.
- **UI-002** The shared arena view must show all players in one gameplay view.
- **UI-003** The game must not divide gameplay into separate player views.
- **UI-004** F2 must not change the gameplay view.
- **UI-005** The menu and match settings must not offer a screen-layout selection.
- **UI-006** The console, configuration, and startup commands must not activate separate player views.
- **UI-007** The game must not save or restore a screen-layout selection.
- **UI-008** The shared arena view must show live ranking when ranking display is on.
- **UI-009** F4 must toggle live ranking display.
- **UI-010** Live ranking behavior must be the same for each supported player count.
- **UI-011** Before a winner exists, Tab must toggle the score summary.
- **UI-012** After a winner exists, the game must show the round summary.
- **UI-013** After the last limited round ends, the game must show the game summary.
- **UI-014** A limited match must show round progress.
- **UI-015** Status and event messages must identify relevant winners, kills, teammates, assistants, deaths, bonuses, and weapon pickups.
- **UI-RND-001** After a non-final round ends in a limited match, the round summary must show round progress.
- **UI-RND-002** The round summary must use `Rounds: <played>|<total>` for round progress.
- **UI-RND-003** In UI-RND-002, `<played>` must include the round that has just ended.
- **UI-RND-004** In UI-RND-002, `<total>` must equal the configured positive round limit.
- **UI-RND-005** The round summary must not show round progress for an unlimited match.
- **UI-RND-006** While the limited-match round summary is visible, the shared arena view must hide its active-round progress at the top edge.
- **UI-RND-007** The round-progress label must not obscure or replace the score heading or score values.
- **UI-RND-008** When the next round starts, the shared arena view must show its top-edge round progress again.
- **UI-RND-009** The final game summary and the active-round Tab score summary must not show the non-final summary counter from UI-RND-001.
- **UI-RND-010** Local Play and network non-final summaries must use the common counter placement in [OVER-02](../screens/overlay-round-over.md#layout-and-hierarchy).
- **UI-RND-011** Non-final Local Play and network round summaries must show player names and the columns `K`, `A`, `D`, `K/D`, and `PTS`, in that order, with the same meanings as Local Play. Team summaries must show those values for each team and its nested players. Team K, A, D, and PTS must total the participating player values; team K/D must use the team's total kills and deaths, not a sum of player ratios. K/D must retain the existing Local Play display convention, including its zero-death case.
- **UI-RND-012** These columns must retain their existing cumulative scope, not become statistics for the just-ended round alone. Local Play must retain its person statistics and resume behavior. Network summaries must use authoritative session-only completed-round statistics and retain authoritative ranking order, identity, departure, reconnect, and waiting-participation rules. A waiting player must not acquire fabricated participation statistics.
- **UI-RND-013** Round-summary parity must not change outcomes, scoring, persistence, Elo, round timing, or advance/leave permissions and inputs. Network outcome and phase/countdown information must remain available alongside the common score table. Active-round Tab summaries, the final-round delay, and final game summaries are outside this change.

The [NET-05-R presentation contract](../design/screens/NET-05.md#non-final-round-summary-parity) binds network appearance to Local Play [OVER-02](../screens/overlay-round-over.md). OVER-02 owns the common non-final counter placement.

### Final game summary

- **UI-GAME-001** After the last round of a limited Team match, the final game summary must distinguish each team and its player rows from other teams.
- **UI-GAME-002** A final limited Deathmatch or Team game summary must show the exact text `End of Game`.
- **UI-GAME-003** The `End of Game` notification must be clearly legible and visually separate from the final score table.
- **UI-GAME-004** The `End of Game` notification must not obscure or replace final score content.
- **UI-GAME-005** A final limited Deathmatch or Team game summary must show the completed-round count without the configured round limit in its final counter.
- **UI-GAME-006** The final round counter must remain complete and readable, including a multi-digit completed-round count at the supported maximum roster size.
- **UI-GAME-007** The final game summary must keep required score content accessible without obscuring the final round counter or completion notice.

The functional final-screen contract is [OVER-03](../screens/overlay-game-over.md). `SUMMARY-VIEW-001`–`SUMMARY-VIEW-007` define common final-screen presentation with source-specific data and actions. UX owns the whole-screen appearance. These presentation requirements do not change Local Play outcomes, controls, Elo, persistence, or entry and exit timing.

### Split-screen removal scope

- **UI-016** The product must not describe split-screen as an available feature in user-visible text or maintained product documentation.
- **UI-017** The release package must not include an asset that is used only for split-screen presentation.
- **UI-018** Split-screen removal must not reduce the supported roster of two through 15 players.
- **UI-019** Split-screen removal must not remove or change a selectable multiplayer mode.
- **UI-020** Split-screen removal must not change player controls, combat rules, scoring rules, or match progression.

Separate-player camera behavior and split-screen renderer behavior are obsolete product behavior. The specification does not require a replacement camera mode.
