# BlackGrok Mountain

A lightweight, semi-transparent, cross-platform heads-up AI companion overlay for
**World of Warcraft: Forever (1.60.1)**, paired with a small, read-only companion
Lua addon.

The overlay is a movable, slightly transparent window that sits above the game.
Pick one of your Grok Bots (or a local model) for the session, and let it follow
along: it can point you toward quest mobs, answer "Hey, where's Mankrik's wife?",
and look things up on Wowhead, the Armory, combat logs, and the Auction House.

Ships as a single **Linux AppImage** and a single **portable Windows `.exe`**,
built from the same C++20 source.

> **Status: Milestone 2 (v0.3.0).** Adds live Wowhead Classic lookups,
> configurable Auction House & Armory/WarcraftLogs lookups, slash commands
> (`/help`, `/wowhead`, `/ah`, `/quest`, `/combat`, `/status`), opt-in proactive
> **Watch** mode (off by default) with rate-limited alert cards and one-click **Ask Bot**, a
> `--install-addon` CLI helper, a Linux AppImage build script, and GitHub
> Actions CI building both Linux and Windows `.exe` artifacts on every push.

## The HUD

- **Header bar:** title, **Watch** toggle (opt-in proactive coach alerts,
  off by default), **bot
  picker** (from `config.ini`), opacity button (slider from 35% to 100%),
  collapse/expand, and close. Drag the window by any empty part of the header;
  resize it from any edge or corner.
- **Live context strip:** character name, level and class, location, and active
  quest count from the latest addon snapshot, plus combat-log status
  (**live**, **idle**, or **no combat log**). The chevron expands the quest log
  and recent combat events.
- **Chat pane & slash commands:** scrollable history of your questions,
  proactive Watch alert cards (with one-click **Ask Bot**), and bot/lookup
  replies (with one-click **Copy URL**). Built-in commands:
  - `/help` — list all commands
  - `/wowhead <query>` (or `/wh <query>`) — live Wowhead Classic lookup
  - `/ah <item>` — Auction House price via `ah_api_url` or local Auctionator scan
  - `/quest` — active quests with direct Wowhead Classic links
  - `/combat` — recent combat log events, kills, and deaths
  - `/status` — character, zone, bags, money, and optional Armory/Logs links

With no configuration, the picker offers **Demo / Offline**, which answers from
your local game context, so a fresh clone can try the HUD right away.

## Safety boundary

BlackGrok Mountain is a **read-only overlay**, designed to stay within the
rules. Being clean with respect to anti-cheat and being approved by Blizzard
are different claims, so they are kept separate here.

1. **Lua companion addon.** Uses only Blizzard's sanctioned UI API: zero
   protected calls, no networking, no targeting, and no file I/O beyond writing
   its own `SavedVariables`. All lookups happen in the overlay, never inside
   the game.
2. **Overlay window and file readers (anti-cheat clean).** A standard
   borderless, always-on-top desktop window, the same class of window as
   Discord or OBS. It reads only files WoW itself writes
   (`Logs/WoWCombatLog-*.txt` and `SavedVariables`) and, optionally, captures
   the game window the way a screen recorder does. Zero memory reading, zero
   DLL or process injection, zero input synthesis, and zero automated
   targeting: it may *suggest* a mob, zone, or `/target` macro, but the player
   always clicks or presses the key.
3. **AI advisor and Blizzard policy.** Anti-cheat cleanliness is not the same
   as Blizzard's approval. Blizzard does not pre-approve third-party tools,
   enforcement is opaque, and use is at the player's own risk. Proactive
   **Watch** mode is opt-in and off by default, so the default experience is
   purely user-initiated Q&A: you ask, the overlay answers, and you act.

**Display mode:** run WoW: Forever in **Windowed (Fullscreen)** / borderless
fullscreen, not exclusive fullscreen. In exclusive fullscreen the operating
system keeps the overlay behind the game window.

## Architecture at a glance

Two parts work together:

1. **Overlay** (`overlay/`): a portable C++20 desktop app (SDL2 + Dear ImGui,
   OpenGL 3) with a borderless, always-on-top, semi-transparent window and a bot
   picker. It tails the combat log, reads the addon's `SavedVariables`, and
   routes questions to the chosen bot.
2. **Companion addon** (`addon/BlackGrokMountain/`): a tiny Lua addon for
   WoW Forever (`## Interface: 16001`) that snapshots your character, zone,
   quests, bags, and gear into `SavedVariables/BlackGrokMountain.lua` on login,
   reload, zone change, and logout.

```
BlackGrok-Mountain/
├── addon/BlackGrokMountain/   Companion Lua addon (cross-platform, copy into AddOns)
├── overlay/                   C++20 overlay app (Linux + Windows)
│   ├── CMakeLists.txt
│   └── src/
│       ├── main.cpp           Command line, --version, --self-test
│       ├── hud.{hpp,cpp}      SDL2 + Dear ImGui HUD
│       ├── saved_vars.{hpp,cpp}  Addon SavedVariables reader
│       ├── combat_log.{hpp,cpp}  Combat-log tailer (append, truncation, rotation)
│       ├── bot_router.{hpp,cpp}  config.ini profiles, context block, worker thread
│       ├── http_client.{hpp,cpp} libcurl on Linux, WinHTTP on Windows
│       ├── wow_lookup.{hpp,cpp}  Wowhead Classic, AH, Armory & summaries
│       ├── watcher.{hpp,cpp}     Proactive Watch mode & alert rate-limiting
│       └── wow_paths.{hpp,cpp}   WoW Forever folder discovery
├── scripts/build-appimage.sh  Portable Linux AppImage packager
├── .github/workflows/build.yml Cross-platform Linux + Windows CI
├── config.example.ini         Sample configuration with several bot profiles
├── docs/ARCHITECTURE.md       v1 design and milestones
├── LICENSE
└── README.md
```

See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) for the full design.

## Dependencies

| Dependency | Linux | Windows |
| --- | --- | --- |
| SDL2 | `libsdl2-dev` (system package), otherwise built from source by CMake | built from source by CMake, or vcpkg `sdl2` |
| Dear ImGui 1.91.9b | downloaded by CMake at configure time | downloaded by CMake at configure time |
| OpenGL | `libgl-dev` (Mesa or vendor driver) | `opengl32` (ships with Windows) |
| HTTP | `libcurl4-openssl-dev` | WinHTTP (ships with Windows, no extra DLLs) |
| Threads | pthreads | Win32 threads |

CMake 3.20+ and a C++20 compiler (GCC 11+, Clang 14+, or MSVC 2022) are
required. The first configure needs internet access to download Dear ImGui
(and SDL2 if it is not installed).

## Build

### Linux

```sh
sudo apt install build-essential cmake libsdl2-dev libgl-dev libcurl4-openssl-dev

git clone https://github.com/noblebrown-69/BlackGrok-Mountain.git
cd BlackGrok-Mountain
cmake -S overlay -B /tmp/bgm-build -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/bgm-build -j
/tmp/bgm-build/blackgrok-mountain --version
/tmp/bgm-build/blackgrok-mountain --self-test
/tmp/bgm-build/blackgrok-mountain
```

### Windows

From a "x64 Native Tools Command Prompt for VS 2022":

```bat
git clone https://github.com/noblebrown-69/BlackGrok-Mountain.git
cd BlackGrok-Mountain
cmake -S overlay -B build
cmake --build build --config Release
build\Release\blackgrok-mountain.exe --version
build\Release\blackgrok-mountain.exe --self-test
build\Release\blackgrok-mountain.exe
```

SDL2 is downloaded and built statically if it is not found, so no SDL2 install
is needed. To use vcpkg instead:
`vcpkg install sdl2:x64-windows-static` and add
`-DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake`.
Pass `-DBGM_FETCH_SDL2=ON` to always build SDL2 from source.

## Configuration

```sh
cp config.example.ini config.ini     # then edit it
```

The overlay looks for a config file in this order: `--config <file>`,
`BGM_CONFIG`, `./config.ini`, `config.ini` next to the executable, then the
per-user folder (`~/.config/blackgrok-mountain/config.ini` on Linux,
`%APPDATA%\BlackGrokMountain\config.ini` on Windows).

Each bot is a `[bot.<id>]` section:

| Key | Meaning |
| --- | --- |
| `name` | Display name in the bot picker. |
| `kind` | `openai` (any OpenAI-compatible `/chat/completions` endpoint), `webhook` (JSON webhook, e.g. a Grok Bot routine), or `demo`. |
| `url` | Endpoint URL. |
| `model` | Model name for `openai` endpoints. |
| `api_key_env` | Name of an environment variable holding the key. Keys are never stored in the file or the repository. |
| `auth_header` | Optional header name for the key (default `Authorization: Bearer <key>`). |
| `timeout` | Request timeout in seconds (default 60). |

Global keys: `opacity`, `active_bot`, `wow_root`, `watch_mode`, `auto_wowhead`, `ah_api_url`, `armory_url`, `warcraftlogs_url`.

Every question carries a compact context block: character, level, class, zone,
coordinates, active quests, and recent combat events.

**Privacy:** because every question attaches live character/zone/quest/combat
context, pointing the overlay at a local OpenAI-compatible endpoint keeps all
game context on your machine, whereas a cloud or Grok Bot endpoint sends that
context off-box.

`watch_mode` is `false` by default (opt-in). Set `watch_mode = true` to enable
proactive Watch alerts at startup.

## Overlay options

| Option | Meaning |
| --- | --- |
| `--version` | Print the version and exit. |
| `--self-test` | Test config parsing, SavedVariables parsing, combat-log tailing, the context builder, and WoW folder discovery, then exit. |
| `--wow-root <dir>` | WoW install folder to search (overrides `BGM_WOW_ROOT`). |
| `--config <file>` | Config file to load (overrides `BGM_CONFIG`). |
| `--demo-state` | Show built-in sample character, quests, combat log, and a sample Q&A. |
| `--exit-after <sec>` | Close the HUD after this many seconds (for automated checks). |
| `--window-pos <x,y>` | Initial window position. |
| `--install-addon` | Copy `addon/BlackGrokMountain` into `_forever_/Interface/AddOns/`. |
| `--force` | Allow `--install-addon` to overwrite existing addon files. |
| `--wowhead <query>` | Run a Wowhead Classic lookup from the command line and exit. |
| `--help` | Show usage. |

## Prebuilt CI artifacts & Linux AppImage

Every push to `main` runs GitHub Actions CI (`.github/workflows/build.yml`)
and publishes two downloadable build artifacts on the **Actions** tab:

- `blackgrok-mountain-linux-x86_64` (Linux binary + `config.example.ini` + addon)
- `blackgrok-mountain-windows-x64` (standalone `blackgrok-mountain.exe` + `config.example.ini` + addon)

To package a single-file Linux AppImage locally:

```sh
./scripts/build-appimage.sh
```

## Install the addon

Run the built-in installer (auto-detects `_forever_`, refuses to overwrite
unless `--force` is passed):

```sh
blackgrok-mountain --install-addon
# or point at your WoW folder explicitly:
blackgrok-mountain --install-addon --wow-root /path/to/WoW
```

Or copy the `addon/BlackGrokMountain` folder manually into your WoW Forever AddOns folder:

- Windows: `<WoW>\_forever_\Interface\AddOns\BlackGrokMountain`
- Linux (Wine/Proton): the same `_forever_/Interface/AddOns/` folder inside
  your Wine prefix or Proton compatdata directory.

Enable it on the character screen, then type `/bgm` in game for status,
`/bgm snapshot` to record a fresh snapshot, or `/bgm help`.

For live combat context, turn on combat logging in game with `/combatlog`.

Set the game's display mode to **Windowed (Fullscreen)** (borderless) so the
overlay can stay on top of it.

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
