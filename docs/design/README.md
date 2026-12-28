# UX documentation

The [screen inventory](../screens/README.md) owns screen IDs, states and
functional behavior. The [design system](design-system.md) owns shared visual,
layout and input-presentation rules. Screen-specific presentation is indexed
below; the inventory links structural wireframes for the other screens.

## Shared presentation

- [Local and network arena parity](design-system.md#local-and-network-arena-parity)
  defines shared world and HUD presentation for equivalent state.
- [Shared final presentation](design-system.md#shared-final-presentation)
  defines the compact arena-backed scoreboard for Local Play and network results.
- [Unified network presentation](design-system.md#unified-network-presentation)
  defines the shared control vocabulary, focus and layout for network screens.

## Screen presentation

| Screen | Presentation contract | Structural wireframes |
|---|---|---|
| MENU-02 | [Message presentation and retired macOS variant](screens/MENU-02.md) | [MENU-02](wireframes/menu-message.md) |
| PLAY-01 | [Local arena](screens/PLAY-01.md) | [PLAY-01](wireframes/PLAY-01/PLAY-01.svg) |
| OVER-03 | [Local final result](screens/OVER-03.md) | [OVER-03](wireframes/overlay-game-over.md) |
| NET-01 | [Network entry](screens/NET-01.md) | [NET-01](wireframes/NET-01/NET-01.svg) |
| NET-02 | [Host setup](screens/NET-02.md) | [Host variants](wireframes/network-host-setup.md) |
| NET-03 | [Direct and browser-bound join](screens/NET-03.md) | [Join variants](wireframes/network-join.md) |
| NET-04 | [Lobby and retained results](screens/NET-04.md) | [Lobby variants](wireframes/network-lobby.md) |
| NET-05 | [Arena, waiting, and round results](screens/NET-05.md) | [Match variants](wireframes/network-match.md) |
| NET-06 | [Network final result](screens/NET-06.md) | [NET-06](wireframes/network-summary.md) |
| NET-07 | [Reconnect](screens/NET-07.md) | [NET-07](wireframes/NET-07/NET-07.svg) |
| NET-08 | [Connection or session failure](screens/NET-08.md) | [Failure variants](wireframes/network-failure.md) |
| NET-09 | [Confirmed session end](screens/NET-09.md) | [NET-09](wireframes/NET-09/NET-09.svg) |
| NET-10 | [Session browser](screens/NET-10.md) | [Results](wireframes/NET-10/NET-10.svg), [empty](wireframes/NET-10/NET-10-E.svg), [unavailable](wireframes/NET-10/NET-10-U.svg) |

SVGs own structural geometry. The Markdown guides link the same SVGs and
describe their state and layout. The [screenshot catalog](screenshots/README.md)
owns current representatives and capture provenance. Native graphical and live
interoperability verification follow the [platform](../platforms/macos.md#deferred-macos-runtime-verification)
and [network](../networking/session-play.md#deferred-windows-graphical-verification) contracts.

## Optional Stitch references

Stitch artifacts may inform visual exploration. The repository's screen
contracts, design system, and wireframes own approved behavior and presentation.
