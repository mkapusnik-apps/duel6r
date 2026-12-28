# Persistence and profiles

- **PER-001** The game must store person records, roster names, and the played-round count in `data/persons.json`. On macOS, the game must resolve this path under the per-user Application Support directory specified by [MAC-SAVE-001](../platforms/macos.md#saved-data).
- **PER-002** If `data/persons.json` does not exist, the menu must start without loaded persons and must continue.
- **PER-003** The menu must save person data when the menu closes.
- **PER-004** The menu must save person data when a round ends.
- **PER-005** On startup, the menu must restore saved persons, roster membership, statistics, Elo data, and the played-round count.
- **PER-006** A profile directory name must match a person's name exactly to apply that profile.
- **PER-007** A matched profile must supply skin colors, player event sounds, and an optional `script.lua`.
- **PER-008** A profile sound entry with a null value must use the default sound for that event when a default exists.
- **PER-009** A person without a matching profile must use randomized skin colors and default player sounds.
- **PER-010** The random skin must include randomized hair, face, clothing, and optional headband properties.
- **PER-011** Team deathmatch must apply MOD-TM-003 and MOD-TM-004 after profile or random skin selection.
