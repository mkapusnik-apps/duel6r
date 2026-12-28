# Match setup

A **person** is a persistent named record. A **player** is a person in the active roster.

A **random permutation** can return the existing order.

- **SET-001** The menu must let the user add a person with a non-empty, unique name.
- **SET-002** The menu must ignore an empty name or a name that already exists.
- **SET-003** The menu must let the user remove an available person after the user confirms `Really delete? (Y/N)`.
- **SET-004** The menu must let the user move a person between the available-person list and the player roster.
- **SET-005** The roster must contain a maximum of 15 players.
- **SET-006** The game must refuse to start with fewer than two players.
- **SET-007** After SET-006 occurs, the menu must show `Can't play alone ...` and wait for an input event.
- **SET-008** The game mode selector must show `Deathmatch`, `Predator`, and `Teams`.
- **SET-009** The game mode selector must show `Teams` one time.
- **SET-010** The menu must let the user set Assistance, Quick Liquid, Burnable Trees, and the round limit before a match.
- **SET-011** The round-limit field must accept digits only.
- **SET-012** An empty round-limit field must set the round limit to zero.
- **SET-013** A round limit of zero must mean that the match has no last round.
- **SET-014** A positive round limit must make that numbered round the last round.
- **SET-015** The menu must apply the round-limit field when the user presses Enter in that field.
- **SET-016** The menu must apply the round-limit field again when the user starts a match.
- **SET-017** Shuffle must apply a random permutation to the player roster and move each control assignment with its player.
- **SET-018** Equalize must first order players by descending Elo.
- **SET-019** Equalize must preserve each player's control assignment.
- **SET-020** In Team deathmatch, roster position modulo team count must assign the player's team.
- **SET-021** The roster must show Team deathmatch assignments with the applicable team colors.
- **SET-022** The Clear button and F3 must ask `Really delete? (Y/N)` before clearing statistics for every person.
- **SET-023** Accepting SET-022 must clear every person's non-Elo statistics, preserve Elo data, rebuild the score table, and save person data.
- **SET-024** The main menu must provide a checkbox labeled `Burnable Trees` in the pre-game settings.
- **SET-025** The Burnable Trees checkbox must be checked when the application starts.
- **SET-026** The menu must keep the selected Burnable Trees value during the current application session.
- **SET-027** The application must not save the Burnable Trees value for a later application session.
- **SET-028** When the user starts a match, the game must apply the selected Burnable Trees value to that match.
- **SET-029** The game must keep the applied Burnable Trees value for all rounds in the active match.
- **SET-030** The menu must keep the applied Rounds value during the current application session.
- **SET-031** When gameplay returns to the menu, the Rounds field must show the applied Rounds value.
- **SET-032** The application must not save the Rounds value for a later application session.
- **SET-033** When the Rounds field receives focus and shows exactly `0`, the menu must clear the field.
- **SET-034** When the Rounds field receives focus and shows a positive value, the menu must keep that value.
- **SET-035** When an empty Rounds field loses focus, the menu must set the round limit to zero and show `0`.
- **SET-036** When `Teams` is selected, the menu must show `Num. of Team` and `Friendly Fire` as additional settings.
- **SET-037** When `Teams` is not selected, the menu must not show `Num. of Team` or `Friendly Fire`.
- **SET-038** The `Num. of Team` setting must let the user select two, three, or four teams.
- **SET-039** The `Friendly Fire` setting must let the user select off or on.
- **SET-040** At each application start, `Num. of Team` must default to two teams.
- **SET-041** At each application start, `Friendly Fire` must default to off.
- **SET-042** When the user selects another game mode, the menu must keep the current Team setting values.
- **SET-043** When the user selects `Teams` again, the menu must show the retained Team setting values.
- **SET-044** When gameplay returns to the menu, the menu must keep the selected game mode.
- **SET-045** When gameplay returns to the menu, the menu must keep both Team setting values.
- **SET-046** When a Team setting combination starts a match, the game must use the corresponding existing Team deathmatch rules.
- **SET-047** When the user changes `Num. of Team`, the roster must update the team-color assignments.

### Consolidated person list

The **person list** is the single main-menu list that combines person management and Elo ranking information.

The **person-action row** contains `Remove`, `<<`, and `>>`.

The **roster-order row** contains `Equalize` and `Shuffle` when those actions are visible.

The **batch controller-detection action** detects a control preset for each player in the roster.

- **SET-048** The main menu must replace the separate `ELO Scoreboard` and `Persons` lists with one person list.
- **SET-049** The person list must show each saved person one time, including persons in the player roster.
- **SET-050** For a person with one or more Elo games, the person list must show rank, name, Elo, and Elo trend.
- **SET-051** The person list must put persons with one or more Elo games before persons with zero Elo games.
- **SET-052** The person list must order persons with one or more Elo games by descending Elo.
- **SET-053** The person list must keep persons with zero Elo games in person-record order.
- **SET-054** The person list must not give an Elo rank to a person with zero Elo games.
- **SET-055** The user must be able to select one person in the person list with a pointer click.
- **SET-056** The mouse wheel must scroll the person list when the pointer is inside the list.
- **SET-057** If the selected person is not in the player roster, `>>` must add that person to the roster.
- **SET-058** If the selected person is in the player roster, `>>` must make no change.
- **SET-059** A double-click on a person list row must apply SET-057 and SET-058.
- **SET-060** The `<<` action and a double-click in the player roster must return the applicable player from the roster.
- **SET-061** After SET-060, the person must remain in the person list.
- **SET-062** `Remove` must request the existing delete confirmation only for a selected person that is not in the player roster.
- **SET-063** For a selected person in the player roster, `Remove` must make no change and must not show a confirmation.
- **SET-064** The person-name field and `Add` action must keep the behavior in SET-001 and SET-002.
- **SET-065** The person list must refresh after the user adds or deletes a person.
- **SET-066** The person list must refresh after a roster change, statistics clear, completed match, or saved-data load.
- **SET-067** When the person list refreshes, it must keep the selected person if that person still exists.
- **SET-068** When the selected person no longer exists, the person list must have no selection.
- **SET-069** The consolidation must not change the player roster, control assignment, shuffle, match setting, score table, or footer action behavior.
- **SET-070** The consolidation must not change the existing menu keyboard shortcuts or text-field Enter actions.
- **SET-071** The consolidation must not change controller detection, controller assignment, or controller input behavior.
- **SET-072** The person list must keep saved persons, roster membership, statistics, Elo data, and Elo game counts unchanged across application restarts.

### Team roster order actions

- **SET-073** After SET-018, Equalize must divide the ordered roster into consecutive groups. Each complete group must contain as many players as the selected team count.
- **SET-074** Equalize must apply a random permutation within each group from SET-073.
- **SET-075** When `Teams` is selected, the Players panel must show buttons labeled `Equalize` and `Shuffle`.
- **SET-076** When `Deathmatch` or `Predator` is selected, the Players panel must not show `Equalize` or `Shuffle`.
- **SET-077** A hidden `Equalize` or `Shuffle` button must not have an active interaction target.

### Person action alignment

- **SET-078** The Persons panel must put the person-name field and `Add` in one row.
- **SET-079** In the row from SET-078, `Add` must be to the right of the person-name field.
- **SET-080** The Persons panel must put the person-action row below the person list.
- **SET-081** The person-action row and the roster-order row must have the same vertical centerline.
- **SET-082** The position of the person-action row must not change when `Equalize` and `Shuffle` become visible or hidden.
- **SET-083** This layout change must not change person-list behavior, person actions, roster-order actions, or person-name field behavior.

### Person-list space and menu-button refinement

- **SET-084** The Persons panel must move the person-name row down by one standard list row.
- **SET-085** The person list must use the released space from SET-084 to show one additional standard list row.
- **SET-086** The person-name row must remain above the person-action row.
- **SET-087** `Remove`, `<<`, `>>`, `Equalize`, `Shuffle`, and the batch controller-detection action must use one common button height.
- **SET-088** Each button in SET-087 must have visible space between its caption and its border on all sides.
- **SET-089** The batch controller-detection action must use the caption `Detect All`.
- **SET-090** The row-level controller-detection actions must keep the caption `D`.
- **SET-091** This refinement must not change person-list content, person actions, roster-order actions, or controller-detection behavior.
