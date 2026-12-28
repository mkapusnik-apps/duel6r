# Match start and resource failures

A **playable level** is a level that the application successfully loads.

- **ERR-001** The menu must use SET-002 for empty or duplicate person names.
- **ERR-002** The menu must use SET-006 and SET-007 for an insufficient roster.
- **ERR-003** For each value that CFG-011 rejects, the console must show `Invalid map index <value>` and must not start the match.
- **ERR-004** Random pickup placement must skip an attempt when the level has no valid position.
- **ERR-005** Profile scripting must use CFG-014 through CFG-016 when scripting is unavailable, absent, or invalid at load time.
- **ERR-006** The current product has no user-facing recovery for malformed required JSON or missing required profile files.
- **ERR-007** The current product has no setup validation for duplicate control ownership, team population, or disconnected assigned controls.
- **ERR-008** Before a continuation prompt, the menu must validate match-start prerequisites for normal Play and a valid `map` command.
- **ERR-009** For normal Play, the requested level set must contain all playable levels that are available to the menu.
- **ERR-010** For a valid `map` command, the requested level set must contain the playable levels at the accepted map indexes.
- **ERR-011** The level prerequisite is satisfied when the requested level set contains one or more playable levels.
- **ERR-012** The weapon prerequisite is satisfied when one or more weapons are enabled.
- **ERR-013** If a match-start prerequisite is not satisfied, the menu must not start the match or show a continuation prompt.
- **ERR-014** The menu must show one blocking report that identifies each match-start prerequisite that is not satisfied.
- **ERR-015** A rejected match-start request must preserve the roster, selected mode, and match settings.
- **ERR-016** A rejected match-start request must preserve all person statistics and the played-round count.
- **ERR-017** The user must be able to dismiss the report and continue to use the menu.
- **ERR-018** The report must tell the user to correct the content or configuration and restart the application.
- **ERR-019** The application must not load corrected content files or configuration files during the current application session.
- **ERR-020** When both prerequisites are satisfied, the validation must not change the existing match-start prompts or match behavior.

ERR-008 through ERR-020 specify the approved safe match-start behavior for implementation.

Other product decisions that are not defined by the implementation are tracked in [GitHub issue #7](https://github.com/mkapusnik-apps/duel6r/issues/7). The requirements in this section remain the source of truth.
