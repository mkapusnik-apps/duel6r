# Input and player actions

- **INP-001** Each roster position must have one selected control preset.
- **INP-002** The game must provide six keyboard presets.
- **INP-003** The game must add a control preset for each detected supported game controller.
- **INP-004** A game-controller preset must support the left stick or directional pad for horizontal movement.
- **INP-005** A game-controller preset must support the directional pad or left stick for crouch.
- **INP-006** A game-controller preset must map jump, shoot, pick, and status to controller inputs.
- **INP-007** The menu must let the user select the same control preset for more than one player.
- **INP-008** If multiple control presets match in one detection poll, the menu must assign the last matching preset in the available-preset order.
- **INP-009** Batch detection must rescan controllers and then detect a control preset for each roster position.
- **INP-010** The application must rescan controllers when a controller connects or disconnects.
- **INP-011** Controller connection changes during a round must not automatically reassign a player.
- **INP-012** The seven player actions are move left, move right, jump, crouch, shoot, pick a weapon, and show status. The player must repeat jump to double-jump.
- **INP-013** A player must be stationary on a hard surface or elevator to pick a weapon.
- **INP-014** When a player uses pick while holding a weapon, the player must first drop that weapon.
- **INP-015** The status action must show all player indicators for five seconds.
- **INP-016** Dead players must not respond to player actions unless ghost mode makes them a ghost.
- **INP-017** A ghost must be able to move but must not be able to shoot.
