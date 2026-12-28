# Shipped content inventory

This section records current content. Content maintainers may change it without changing the behavioral requirements above.

### Levels

The shipped level inventory contains 28 JSON levels: `resources/levels/duel_01.json` through `resources/levels/duel_28.json`.

`resources/levels/*.json` is the maintainable source for the current shipped level inventory.

### Weapons

The implemented weapon inventory contains 17 weapons in console-index order:

| Index | User-visible name | Shipped default |
| ---: | --- | --- |
| 0 | `pistol` | Enabled |
| 1 | `bazooka` | Enabled |
| 2 | `lightning` | Enabled |
| 3 | `shotgun` | Enabled |
| 4 | `plasma` | Enabled |
| 5 | `laser` | Enabled |
| 6 | `machine gun` | Enabled |
| 7 | `triton` | Enabled |
| 8 | `uzi` | Enabled |
| 9 | `bow` | Enabled |
| 10 | `slime` | Enabled |
| 11 | `double laser` | Enabled |
| 12 | `kiss of death` | Enabled |
| 13 | `spray` | Disabled by `data/config.script` |
| 14 | `sling` | Disabled by `data/config.script` |
| 15 | `stopper gun` | Disabled by `data/config.script` |
| 16 | `shit thrower` | Disabled by `data/config.script` |

`Weapon::initialize` in `source/Weapon.cpp` is the maintainable source for implementation order.

Each weapon definition in `source/weapon/impl` is the maintainable source for its user-visible name and behavior.

`resources/data/config.script` is the maintainable source for shipped enablement overrides.

### Bonuses and water

`BonusType::ALL` in `source/Bonus.cpp` is the maintainable source for the 13 bonus types.

`Water::initialize` in `source/Water.cpp` is the maintainable source for blue, red, and green water.
