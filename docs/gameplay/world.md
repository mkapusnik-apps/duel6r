# Player state and world behavior

- **PLY-001** Each player must start a round with full life, full air, and a random enabled weapon.
- **PLY-002** Each player must start with a random ammo quantity inside the configured inclusive range.
- **PLY-003** Each player must start with two seconds of invulnerability.
- **PLY-004** Each player must show name and ammo indicators for four seconds after spawn.
- **PLY-005** The shared view must show a location indicator for the first three seconds of a round.
- **PLY-006** A player must drop the held weapon after death.
- **PLY-007** A player that remains inside a wall for more than five seconds must move to the level's first start position.
- **PLY-008** A living player must regenerate life after six seconds without damage.
- **PLY-009** The regeneration rate must increase with that player's kills in the current round.
- **PLY-010** A player with no current-round kills must not regenerate life.

### Water, elevators, and sudden death

- **ENV-001** Levels may contain solid blocks, waterfalls, three water types, elevators, and decorative content.
- **ENV-002** A player must move at reduced speed while the player's head is underwater without a snorkel.
- **ENV-003** Water must reduce air while the player's head is underwater without a snorkel.
- **ENV-004** Blue, red, and green water must reduce air at progressively higher rates.
- **ENV-005** When air reaches zero, continued water exposure must reduce life.
- **ENV-006** Air must recover at twice its standard recharge rate while the player's head is outside water.
- **ENV-007** Entering water at foot level must create a splash and play that water type's splash sound.
- **ENV-008** A player must be able to stand on and move with an elevator.
- **ENV-009** Unless ENV-QL-005 applies, the first water-rise step must occur three seconds after sudden death starts. Later steps must occur every three seconds.
- **ENV-010** In Deathmatch and Predator, Quick Liquid must start sudden death immediately.
- **ENV-011** Without Quick Liquid, Deathmatch and Predator must start sudden death when two of more than two original players remain.
- **ENV-012** In Team deathmatch, Quick Liquid must start sudden death immediately.
- **ENV-013** Without Quick Liquid, Team deathmatch must start sudden death when any configured team has fewer than two living players.

### Quick Liquid round start

A **Quick Liquid preferred starting position** is a level starting position above the water surface
after the first two water-rise steps. A **Team starting area** is the separate level area assigned
to one team for starting-position selection.

- **ENV-QL-001** At the start of each round with Quick Liquid on, the game must identify all Quick Liquid preferred starting positions.
- **ENV-QL-002** For the position count in this section, the game must count each level starting position one time.
- **ENV-QL-003** If there is a preferred starting position for each player, the game must place each player at a preferred starting position. In Team deathmatch, Quick Liquid must not change the Team starting-area assignment for the round. The game must prefer the player's Team starting area when positions have equal Quick Liquid priority.
- **ENV-QL-004** If there are fewer preferred starting positions than players, the game must use all preferred positions before it uses other starting positions. In Team deathmatch, Quick Liquid must not change the Team starting-area assignment for the round. The game must prefer the player's Team starting area when positions have equal Quick Liquid priority.
- **ENV-QL-005** Under the condition in ENV-QL-004, the first water-rise step must occur eight seconds after sudden death starts. This wait adds five seconds.
- **ENV-QL-006** After ENV-QL-005, water-rise steps must use the three-second interval in ENV-009.
- **ENV-QL-007** ENV-QL-001 through ENV-QL-006 must apply in Deathmatch, Predator, and Team deathmatch.
- **ENV-QL-008** When Quick Liquid is off, these requirements must not change starting-position selection or water-rise timing.

### Decorative tree burning

The **Burnable Trees** setting controls explosion-triggered burning of coniferous and broad-leaved
decorative trees. A **tree-burning explosion** is one that can burn an applicable tree when the
setting is enabled.

- **ENV-014** Burnable Trees must apply only to coniferous trees at block index 7 and broad-leaved trees at block index 8.
- **ENV-015** When Burnable Trees is on, a tree-burning explosion that reaches an intact applicable tree must start the existing burn behavior.
- **ENV-016** After ENV-015 occurs, the tree must show its burn animation and then remain in its burned visual state for the round.
- **ENV-017** An applicable tree must burn no more than once in a round.
- **ENV-018** When Burnable Trees is off, explosions must not change applicable trees from their intact visual state.
- **ENV-019** The Burnable Trees value must not make terrain, walls, or other decorative map elements burn or become destroyed.
- **ENV-020** The Burnable Trees value must not change explosion effects on players, shots, terrain, walls, or other world objects.
- **ENV-021** The `shit thrower` explosion must not burn an applicable tree, regardless of the Burnable Trees value.
