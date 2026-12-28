# Match and round lifecycle

A **match** contains consecutive rounds. A **round** contains one level and ends when the selected mode finds a winner or no winner.

- **LIF-001** A new match must start in the shared arena view showing the whole level.
- **LIF-002** The game must keep the active roster, selected mode, match settings, and accumulated statistics between rounds.
- **LIF-003** At the start of a match, the game must randomly reorder the supplied level list.
- **LIF-004** In shuffle level selection, each round must use the next level in the reordered list.
- **LIF-005** In shuffle level selection, the game must restart at the first level after it uses the last level.
- **LIF-006** In random level selection, each round must select a level independently and may repeat a level.
- **LIF-007** Each round must independently select a normal or mirrored level orientation with equal probability.
- **LIF-008** A level-defined background must take precedence when its named background exists.
- **LIF-009** If the level has no usable named background, the round must select a random available background.
- **LIF-010** The round must play a round-start sound after it prepares players and mode state.
- **LIF-011** When a mode ends a round, the game must play the game-over sound and start a six-second end delay.
- **LIF-012** During the first second of the end delay, the world and players must continue to update.
- **LIF-013** During the last five seconds of the end delay, the round state must stop its normal update.
- **LIF-014** After a non-final round delay ends, the game must start the next round automatically.
- **LIF-015** After three seconds of the end delay, any key press must start the next non-final round.
- **LIF-016** Before that point, F1 must start the next non-final round.
- **LIF-017** Shift+F1 must start the next non-final round before a winner exists.
- **LIF-018** Escape must leave a completed limited match.
- **LIF-019** Shift+Escape must leave a match at any time.
- **LIF-020** When a round ends, the game must increment the persisted played-round count once.
- **LIF-021** The game must save person data after each round ends.
- **LIF-022** The game must end each player's round state when the user leaves a match.

### Match continuation

- **LIF-023** For a limited match, the game must offer `Resume previous game? (Y/N)` only when the saved count is between zero and the limit.
- **LIF-024** If the user accepts LIF-023, the game must keep saved statistics and the saved played-round count.
- **LIF-025** If the user rejects LIF-023, the game must clear non-Elo statistics and set the played-round count to zero.
- **LIF-026** If no limited match can resume, the game must clear non-Elo statistics and set the played-round count to zero.
- **LIF-027** For an unlimited match, the game must ask `Clear statistics? (Y/N)`.
- **LIF-028** If the user accepts LIF-027, the game must clear non-Elo statistics and set the played-round count to zero.
- **LIF-029** If the user rejects LIF-027, the game must keep saved statistics and the saved played-round count.
