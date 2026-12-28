# Duel 6 Reloaded

## Description
Duel 6 Reloaded is a **cross-platform open-source last-man-standing 2D multiplayer game**. The game currently supports up to **15 players** that can compete in **28 arenas**. The arenas consist of solid blocks, moving platforms, and water sections. Players move through the environment by walking, jumping, and crouching, and use weapons to eliminate their opponents. The implementation contains **17 weapons** with different shot and reload speeds, shot power, and splash damage; the shipped configuration disables four of them by default. In addition, players can pick up various bonuses that alter their capabilities. The number of rounds can be specified, and the game collects player **statistics** during gameplay, such as wins, kills, and accuracy. Suicide and drowning receive negative points to discourage kamikaze attacks. The game features **customizable player profiles** and a **level editor**.

Start with the [documentation overview](docs/OVERVIEW.md) for product behavior, supported platforms, and operating procedures. The canonical visual design system, screen inventory, and screenshot manifest are [`design-system.md`](docs/design/design-system.md), [`docs/screens/README.md`](docs/screens/README.md), and [`docs/design/screenshots/README.md`](docs/design/screenshots/README.md).

## Network package operations (experimental)

Networking remains experimental/prototype work; package availability does not establish accepted playable end-to-end support. See the [package operations guide](docs/operations/network-packages.md) for package verification, runtime prerequisites, player-hosted deployment, local-data backup, offline same-release reinstallation, rollback, and outstanding execution-evidence boundaries. The experimental Apple Silicon network extension follows the [macOS contract](docs/platforms/macos.md), alongside existing Linux/Windows networking and the separate Raspberry Pi validation scope. Not every historical local-game platform is a network target. The [deployment specification](docs/distribution/network-packages.md) defines acceptance; issue #41 remains the final release-validation gate.

For the Linux amd64 dedicated game server image and a ready-to-configure Docker
Compose example, see [dedicated container operations](docs/operations/dedicated-container.md).
This runtime image is separate from the build toolchains and directory backend.

## History

The very first version of the game has been developed in **2002** by [Ondrej Danek](http://www.ondrej-danek.net/en/blog) as a sequel to **Duel 5** which was popular 2D deathmatch game published in a Czech computer magazine **Level**. Since then the game code has been continually improved and later open-sourced.

## Technical overview

The game is written using the following technologies:
- C++ with C++11, C++14, C++17 features
- [SDL 2](https://www.libsdl.org/)
- OpenGL (with a stable OpenGL 1 render backend and experimental OpenGL ES 2 and OpenGL 4 backends)
- [CMake](https://cmake.org/)

There is a **builtin quake-style console** that can be used to modify game aspects at runtime.

## Docker build

You can build a runnable release bundle with Docker as the only host dependency.

### Local build with Docker Compose

```sh
docker compose -f docker-compose.build.yml run --rm build
```

The command writes a runnable Linux release layout to `build/`, including the `duel6r` executable and the required runtime assets (`data/`, `levels/`, `profiles/`, `shaders/`, `sound/`, `textures/`).

### Manual Linux build with Docker

If you prefer not to use Docker Compose, run the Linux build container directly:

```sh
docker run --rm -v "$PWD:/workspace" ghcr.io/mkapusnik/duel6r-build:develop
```

### Shared Linux and Windows bundle from Docker

The release and nightly workflows build both platforms into one shared `build/` directory. The Linux and Windows builds can be run in either order; each appends its platform binary to the same runtime bundle. Set `CLEAN_OUTPUT_DIR=ON` only on the first build when you want to start from an empty bundle.

```sh
docker run --rm \
  -e CLEAN_OUTPUT_DIR=ON \
  -v "$PWD:/workspace" \
  ghcr.io/mkapusnik/duel6r-build:develop

docker run --rm \
  -e BUILD_TESTING=OFF \
  -e RUN_TESTS=OFF \
  -e CLEAN_OUTPUT_DIR=OFF \
  -v "$PWD:/workspace" \
  ghcr.io/mkapusnik/duel6r-build-w64:develop
```

The final shared release bundle is `build/` with the Linux binary (`duel6r`), the Windows binary (`duel6r.exe`), Windows DLL dependencies, and one shared copy of runtime assets.

### Build image publication

The build images are published to GitHub Container Registry by the `Develop - Build Container Image` workflow whenever Docker build files change on the `develop` branch:

- `ghcr.io/mkapusnik/duel6r/build` (Linux native build)
- `ghcr.io/mkapusnik/duel6r/build-w64` (Windows x64 cross-build)

## Supported platforms

The experimental **Apple Silicon macOS 14+** port provides GL1 Local Play and
the existing Host, direct Join, Browse, password and recovery flows in a
self-contained, unsigned `.app`, with per-user Application Support saves.
See the [macOS contract](docs/platforms/macos.md) and [build, installation, unsigned-app
approval and replacement instructions](macos/README.md). Native Mac launch,
gameplay and visual verification remain deferred until after merge and the next
nightly; build evidence alone is not verified platform support.

Raspberry Pi 5 64-bit Linux support is under validation. See the
[platform contract, Docker build and acceptance requirements](docs/platforms/raspberry-pi5.md).
Linux AArch64 defaults to `gl1`; x86-64 keeps `gl4`. Secure networking uses
hardware AES on both architectures and does not fall back to software AES.
ARM bundles are separate from the existing x86 nightly release. Raspberry Pi 4
and 32-bit ARM are not included in this extension.

Historical versions of the game were tested on the following platforms (this
does not certify the experimental targets above):
- **MS Windows** with Visual Studio 2017 and MinGW 64 compilers
- **Linux** with GCC 7.1 compiler
- **Mac OS X** with LLVM/Clang compiler

Recommended IDE:
- **CLion** - Duel 6 Reloaded is supported by [JetBrains](https://www.jetbrains.com/?from=Duel6Reloaded)

## Customization

The game offers several customization options

### Player profiles

Each player has its own set of **skin colors** and **sounds** for various game situations. These can be configured through **JSON files** located in player directory.

### Level editor

Levels are saved in JSON format and there is an [HTML5 level editor](https://github.com/odanek/duel6r-editor) available in my GitHub repository that can be used to create new levels and modify the existing ones.

### Scripting

The game has built-in [Lua](https://www.lua.org/home.html) scripting. More information about the API is in [`resources/lua-scripting.txt`](resources/lua-scripting.txt).

## Future plans and milestones

- Computer opponents/bots - AI
- Network play
- Rewriting the remaining parts of original C code with global functions and variables using modern object-oriented code
- Providing extension API for weapons, players and other game attributes
- Collision detection and physics

## Contact

- Ondrej Danek - [ondrej.danek@gmail.com](mailto:ondrej.danek@gmail.com)

## License

Duel 6 Reloaded is [BSD licensed](https://github.com/odanek/duel6r/blob/master/LICENSE).
