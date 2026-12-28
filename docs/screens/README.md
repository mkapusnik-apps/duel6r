# Screen inventory

This index owns the stable screen IDs and their functional variants. The game has
no URL routes; each screen is reached through the [local gameplay](../OVERVIEW.md#local-play-and-shared-gameplay)
or [network session](../networking/session-play.md#user-journeys-and-destinations)
workflow. The linked contracts own entry, state, actions, and destinations.

## Common arena and final-result presentation

[`PLAY-01`](play-fullscreen.md#common-arena-presentation-contract) owns shared arena
behavior, including applicable retained network views. [`OVER-03`](overlay-game-over.md#common-final-screen-contract)
owns the common final-result behavior; [`NET-06`](network-summary.md) owns the
network result's distinct actions and data. Local and network IDs remain distinct.

## Screens

| Screen | Purpose | Functional contract | Wireframe or design |
|---|---|---|---|
| `MENU-01` | Main menu and session setup; expanded consolidated person list; aligned and equal-height action buttons; conditional Team settings and roster-order controls; implemented Network entry | [Specification](menu-main.md) | [Non-Team and Teams wireframes](../design/wireframes/menu-main.md) |
| `MENU-02` | Menu blocking message over implemented Network footer | [Specification](menu-message.md) | [Wireframe](../design/wireframes/menu-message.md) |
| `PLAY-01` | Live shared arena gameplay for 2–15 players | [Specification](play-fullscreen.md) | [Wireframe](../design/wireframes/play-fullscreen.md) |
| `MODE-01` | Predator live gameplay | [Specification](mode-predator.md) | [Wireframe](../design/wireframes/mode-predator.md) |
| `MODE-02` | Team live gameplay and ranking | [Specification](mode-team.md) | [Wireframe](../design/wireframes/mode-team.md) |
| `PLAY-05` | Sudden-death rising water | [Specification](play-sudden-death.md) | [Wireframe](../design/wireframes/play-sudden-death.md) |
| `OVER-01` | Score-tab overlay | [Specification](overlay-score-tab.md) | [Wireframe](../design/wireframes/overlay-score-tab.md) |
| `OVER-02` | Round-over summary | [Specification](overlay-round-over.md) | [Wireframe](../design/wireframes/overlay-round-over.md) |
| `OVER-03` | Local final result using the common whole-screen presentation | [Specification](overlay-game-over.md) | [UX owner](../design/screens/OVER-03.md) |
| `CONS-01` | Console over menu with implemented Network footer | [Specification](console-menu.md) | [Wireframe](../design/wireframes/console-menu.md) |
| `CONS-02` | Console over gameplay | [Specification](console-gameplay.md) | [Wireframe](../design/wireframes/console-gameplay.md) |
| `NET-01` | Network-entry modal over main menu; Host, Join, and Back | [Specification](network-entry.md) | [Wireframe](../design/wireframes/network-entry.md) |
| `NET-02` | Implemented host setup | [Specification](network-host-setup.md) | [Wireframe](../design/wireframes/network-host-setup.md) |
| `NET-03` | Implemented join setup and connecting | [Specification](network-join.md) | [Wireframe](../design/wireframes/network-join.md) |
| `NET-04` | Implemented lobby, readiness, and retained completed or interrupted result | [Specification](network-lobby.md) | [Wireframe](../design/wireframes/network-lobby.md) |
| `NET-05` | Implemented network match shared arena and round-result phase, including degraded-network and visible-correction variants | [Specification](network-match.md) | [Wireframe](../design/wireframes/network-match.md) |
| `NET-06` | Completed network result using the common whole-screen presentation | [Specification](network-summary.md) | [UX owner](../design/screens/NET-06.md) |
| `NET-07` | Implemented guest reconnect | [Specification](network-reconnect.md) | [Wireframe](../design/wireframes/network-reconnect.md) |
| `NET-08` | Implemented connection, session, or authoritative-match failure | [Specification](network-failure.md) | [Wireframe](../design/wireframes/network-failure.md) |
| `NET-09` | Implemented host-ended session outcome | [Specification](network-host-ended.md) | [Wireframe](../design/wireframes/network-host-ended.md) |
| `NET-10` | Player-hosted and dedicated session browser | [Specification](network-browser.md) | [UX contract](../design/screens/NET-10.md) |

## Dedicated session variants

| Screen | Stable variant IDs |
|---|---|
| [Entry](network-entry.md) | `NET-01-PUBLIC-ENTRY` |
| [Join](network-join.md) | `NET-03-PUBLIC-EDIT`, `NET-03-PUBLIC-CONNECTING`, `NET-03-dedicated-selected` |
| [Browse](network-browser.md) | `NET-10-dedicated-idle`, `NET-10-dedicated-reserved` |
| [Lobby](network-lobby.md) | `NET-04-PUBLIC-CONTROLLER`, `NET-04-PUBLIC-GUEST` |
| [Match](network-match.md) | `NET-05-PUBLIC`, `NET-05-waiting-for-next-round` |
| [Final summary](network-summary.md) | `NET-06-PUBLIC` |
| [Reconnect](network-reconnect.md) | `NET-07-PUBLIC-RECONNECT` |
| [Failure](network-failure.md) | `NET-08-PUBLIC-SECURITY`, `NET-08-PUBLIC-MAINTENANCE`, `NET-08-PUBLIC-CONTROLLER-EXPIRED` |
| [Session end](network-host-ended.md) | `NET-09-PUBLIC-CONTROLLER-END` |

`PLAY-02` through `PLAY-04` and the former `MENU-01-MAC-LOCAL` and `MENU-02-MAC-LOCAL`
states are retired. Use `PLAY-01` for the shared arena at every supported player count.
Use the [design index](../design/README.md) for visual ownership and the
[screenshot catalog](../design/screenshots/README.md) for current representatives.
