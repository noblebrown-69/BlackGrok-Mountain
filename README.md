# BlackGrok Mountain

A lightweight, semi-transparent, cross-platform heads-up AI companion overlay for
**World of Warcraft: Forever (1.60.1)**, paired with a small, ToS-safe companion
Lua addon.

The overlay is a movable, slightly transparent window that sits above the game.
Pick one of your Grok Bots (or a local model) for the session, and let it follow
along: it can point you toward quest mobs, answer "Hey, where's Mankrik's wife?",
and look things up on Wowhead, the Armory, combat logs, and the Auction House.

Ships as a single **Linux AppImage** and a single **portable Windows `.exe`**,
built from the same C++20 source.

> **Status: early scaffold (v0.1.0).** The overlay currently builds and runs as a
> command-line starter with `--version` and `--self-test`. The window, capture,
> and bot routing are designed in [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md)
> and not yet implemented.

## Safety boundary

BlackGrok Mountain is designed to stay inside Blizzard's rules for addons and
third-party tools:

- **Read-only.** It only reads files the game already writes (combat logs and
  `SavedVariables`) and, optionally, captures the game window the same way a
  screen recorder or streaming overlay does.
- **Zero memory reading.** It never attaches to or inspects the game process.
- **Zero DLL or input injection.** It never loads code into the game and never
  sends keystrokes, clicks, or commands to it.
- **Zero automated targeting.** It may *suggest* a mob, zone, or `/target`
  macro, but the player always clicks or presses the key.
- **No networking from inside the game.** The Lua addon cannot and does not talk
  to the network; all lookups happen in the overlay.

## Architecture at a glance

Two parts work together:

1. **Overlay** (`overlay/`): a portable C++20 desktop app (SDL3 + Dear ImGui,
   planned) with a borderless, always-on-top, semi-transparent window, a hotkey
   to ask a question, and a bot picker. It tails the combat log, reads the
   addon's `SavedVariables`, and routes questions to the chosen bot.
2. **Companion addon** (`addon/BlackGrokMountain/`): a tiny Lua addon for
   WoW Forever (`## Interface: 16001`) that snapshots your character, zone,
   quests, bags, and gear into `SavedVariables/BlackGrokMountain.lua` on login,
   reload, zone change, and logout.

```
BlackGrok-Mountain/
├── addon/BlackGrokMountain/   Companion Lua addon (cross-platform, copy into AddOns)
├── overlay/                   C++20 overlay app (Linux + Windows)
│   ├── CMakeLists.txt
│   └── src/main.cpp
├── docs/ARCHITECTURE.md       v1 design and milestones
├── LICENSE
└── README.md
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the full design.

## Quick start

### Prerequisites

- CMake 3.20 or newer
- A C++20 compiler: GCC 11+, Clang 14+, or MSVC 2022

### Linux

```sh
git clone https://github.com/noblebrown-69/BlackGrok-Mountain.git
cd BlackGrok-Mountain
cmake -S overlay -B /tmp/bgm-build -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/bgm-build
/tmp/bgm-build/blackgrok-mountain --version
/tmp/bgm-build/blackgrok-mountain --self-test
```

### Windows

```bat
git clone https://github.com/noblebrown-69/BlackGrok-Mountain.git
cd BlackGrok-Mountain
cmake -S overlay -B build
cmake --build build --config Release
build\Release\blackgrok-mountain.exe --version
build\Release\blackgrok-mountain.exe --self-test
```

### Overlay options

| Option | Meaning |
| --- | --- |
| `--version` | Print the version and exit. |
| `--self-test` | Check config parsing and combat-log discovery, then exit. |
| `--wow-root <dir>` | WoW install folder to search (overrides `BGM_WOW_ROOT`). |
| `--config <file>` | Config file to load (overrides `BGM_CONFIG`). |
| `--help` | Show usage. |

### Install the addon

Copy the `addon/BlackGrokMountain` folder into your WoW Forever AddOns folder:

- Windows: `<WoW>\_forever_\Interface\AddOns\BlackGrokMountain`
- Linux (Wine/Proton): the same `_forever_/Interface/AddOns/` folder inside
  your Wine prefix or Proton compatdata directory.

Enable it on the character screen, then type `/bgm` in game for status,
`/bgm snapshot` to record a fresh snapshot, or `/bgm help`.

## Collaboration workflow

- `main` stays buildable on both Linux and Windows.
- Work on short-lived branches named `<topic>` (for example `overlay-window`
  or `addon-bags`) and open a pull request into `main`.
- Before opening a pull request, build and run `--self-test` on your platform,
  and note in the PR which OS you tested on.
- Keep the safety boundary above intact in every change.
- Never commit local paths, account details, or keys.

A natural split: one collaborator owns the Linux platform layer and AppImage
packaging, the other owns the Windows platform layer and `.exe` packaging, and
both share the HUD, log tailer, `SavedVariables` reader, addon, and bot router.

## License

[MIT](LICENSE)
