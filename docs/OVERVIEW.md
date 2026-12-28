# Duel 6 Reloaded documentation

Duel 6 Reloaded is a cross-platform, round-based 2D arena game. Its Local Play
mode supports two to 15 players. The separate experimental IPv4 network mode
supports player-hosted and dedicated sessions within the first-release scope.
Package availability alone does not establish end-to-end network support.

Use this overview to find the authoritative requirements. Each topic owns its
listed behavior; screen contracts bind the behavior to routes, states and actions.
Design documentation owns presentation. The screenshot catalog describes the
current visual representatives and their provenance.

## Local Play and shared gameplay

| Topic | Scope | Requirement families |
| --- | --- | --- |
| [Match setup](match/setup.md) | Local roster, teams, settings, and menu actions | SET |
| [Match and round lifecycle](match/lifecycle.md) | Level selection, continuation, and round transitions | LIF |
| [Input and player actions](gameplay/controls.md) | Input devices, assignments, and actions | INP |
| [Player state and world behavior](gameplay/world.md) | Spawning, water, hazards, elevators, and trees | PLY, ENV |
| [Combat, weapons, and pickups](gameplay/combat.md) | Weapon lifecycle, projectiles, and pickups | CMB |
| [Bonuses](gameplay/bonuses.md) | Immediate and timed pickup effects | BON |
| [Scoring and assists](match/scoring.md) | Scores, assists, penalties, and Elo | SCO |
| [Game modes](match/game-modes.md) | Deathmatch, Predator, and Team rules | MOD |
| [Status, ranking, and shared arena view](match/results.md) | Live status and shared round and game results | UI |
| [Persistence and profiles](configuration/profiles.md) | Person data, profiles, and saves | PER |
| [Console, configuration, and scripting](configuration/console.md) | Console and configuration precedence, map and weapon commands, and Lua | CFG |
| [Match start and resource failures](match/start-validation.md) | Invalid resources, empty setups, and recovery | ERR |
| [Shipped content inventory](configuration/resources.md) | Maintainable inventory of levels, weapons, and effects | — |

## Network play

| Topic | Owns |
| --- | --- |
| [Session play](networking/session-play.md) | Hosted product scope, roles, readiness, admission eligibility, solo play, journeys, reconnect and retained results |
| [Admission](networking/admission.md) | Compatibility, handshake completion, identity commit and rejection |
| [Host directory](networking/host-directory.md) | Listings, selection, directory origins and Password policy |
| [Host lifecycle](networking/host-lifecycle.md) | Hosted service ownership, startup, readiness and shutdown |
| [Authoritative match](networking/authoritative-match.md) | Headless match simulation, outcomes and deterministic progression |
| [Player input](networking/player-input.md) | Owned controls and authoritative input processing |
| [State replication](networking/state-replication.md) | Snapshot and update contracts, identity and resynchronization |
| [Responsiveness and recovery](networking/responsiveness-and-recovery.md) | Performance budgets, prediction, degradation and presentation handoff |
| [Trust and abuse limits](networking/trust-and-abuse-limits.md) | Exposure boundaries, bounded validation and resource limits |

## Platforms, implementation, and operation

- Platform scope: [macOS](platforms/macos.md), [Raspberry Pi 5](platforms/raspberry-pi5.md).
- Implementation: [session runtime](architecture/session-runtime.md),
  [directory and admission](architecture/directory-and-admission.md), [rendering](architecture/rendering.md).
- Distribution: [network package and compatibility requirements](distribution/network-packages.md),
  [build and release workflow reference](../.github/workflows.md).
- Runbooks: [network packages](operations/network-packages.md),
  [dedicated container](operations/dedicated-container.md),
  [dedicated directory](operations/dedicated-directory.md), [Cloud Run directory](operations/directory-cloud-run.md).

## Screens and design

- [Screen inventory](screens/README.md): identities, functional states, and screen contracts.
- [Design index](design/README.md): design system, screen presentation, and structural wireframes.
- [Current screenshot catalog](design/screenshots/README.md): representative captures and their limits.
