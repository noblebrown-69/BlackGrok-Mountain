# BlackGrok Mountain

A lightweight, semi-transparent, cross-platform heads-up AI companion overlay for
**World of Warcraft: Forever (1.60.1)**, paired with a small, read-only companion
Lua addon.

The overlay is a movable, slightly transparent window that sits above the game.
Pick one of your Grok Bot assistants for the session, and let it follow
along: it can point you toward quest mobs, answer "Hey, where's Mankrik's wife?",
and look things up on Wowhead, the Armory, combat logs, and the Auction House.

BlackGrok Mountain is built for Grok Bot assistants, which you reach over
Discord and which can keep their own memory and personality.

A sister Hermes addon is planned.

Ships as a single **Linux AppImage** and a single **portable Windows `.exe`**,
built from the same C++20 source.

> **Status: v0.9.0.** Questions leave the game through a pixel strip the HUD reads from the WoW window, because WoW Forever stopped writing the chat log. The opacity slider fades only backgrounds, a separate Text slider sets text brightness, and the HUD has a round app icon.
>
> **v0.6.2.** Ask your Grok Bot assistants from the desktop HUD: **Ctrl+Shift+G** shows it with the cursor already in its input box, so press the hotkey, type, and press Enter. The question goes to the chosen bot through Discord, and the answer appears on the HUD. The in-game panel searches the bundled quest list, is resizable, and has a tidy footer. Each question attaches matching bundled quest and NPC locations along with Wowhead lookups. Both minimap buttons sit on the edge of the minimap ring, right-click switches bots, and the in-game panel is see-through like the chat window.
>
> **v0.4.0.** Adds an in-game Grok minimap button and quest panel to the companion addon, plus a `--watch-wow` auto-start mode with a global show/hide hotkey (**Ctrl+Shift+G**).
>
> **Milestone 2 (v0.3.0).** Adds live Wowhead Classic lookups,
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

With no configuration, the HUD uses the built-in **BlackGrok** persona on xAI
(`https://api.x.ai/v1/chat/completions`, model `grok-4.7`, key from the
`XAI_API_KEY` environment variable). **Donald** and **Ultron** are built in too,
and **Demo / Offline** stays in the picker and answers from local game context.
If the HUD cannot see `XAI_API_KEY`, the reply says so. Put the key in your
session environment, for example a line `XAI_API_KEY=...` in
`~/.config/environment.d/90-xai.conf`, then log out and back in. Never put the
key in `config.ini` or the repository. Override a persona with
`persona = ...` inside its `[bot.<id>]` section.


## In-game Grok button and quest panel (v0.4.0)

The companion addon adds a small **Grok button on the minimap**:

- **Left-click** opens or closes the in-game **BlackGrok panel**.
- **Drag** moves the button around the minimap (its position is saved).
- **Right-click** switches which bot answers (BlackGrok, Donald, Ultron). It never hides the button.
- The button sits on the outer edge of the minimap ring, like Questie's icon, and stays there when dragged.
- **Hover** shows a tooltip that explains the button and tells you the
  **desktop HUD hotkey: `Ctrl+Shift+G`**, which shows or hides the HUD, and how
  to start the HUD (`blackgrok-mountain --watch-wow` or login auto-start).

### Asking a Grok bot (v0.6.2)

Press **Ctrl+Shift+G**. The HUD appears with keyboard focus in its input box.
Type the question and press **Enter**. The HUD sends it to the chosen bot
through Discord with your zone, coordinates, quest log, level, and class, and
shows the answer. The HUD has to be running (see auto-start below).

### Pixel bridge (v0.9.0)

WoW Forever stopped flushing `Logs/WoWChatLog.txt`, so the chat-channel send path is gone, and so are the **Get answer** button and every `ReloadUI()`.

When you press Enter in the `/bgm` panel, the addon paints a strip of solid colour cells along the top edge of the screen. Each cell is one of eight colours and carries 3 bits. The HUD finds the WoW window and reads that small band about 15 times a second, then decodes the question, the bot, and the panel rectangle. Panel open/close and `/bgm dock` use the same strip. The HUD only reads pixels; it never sends input to the game.

The answer still appears in the docked click-through box over the panel, or in the HUD.

### Background opacity and text brightness (v0.9.0)

The windows use per-pixel alpha. The opacity slider (20-100%) changes only backgrounds: the window, bubbles, the input box, and the docked box. Text stays fully opaque, with a light dark shadow so it stays readable over bright ground. The **Text** slider next to the opacity control sets text brightness from 60% to 100% (default 100). Both are saved in `config.ini` as `opacity` and `text_brightness`.

### Docked live answers over the in-game panel (v0.8.0)

With docked mode on (the default), replies appear directly over the in-game
`/bgm` panel's results area in close to real time — **no `/reload` needed**:

- Each outbound question embeds the panel's resolution-independent normalized
  results rectangle (`@x,y,w,h`) inside the `[BGM:<bot>#<6hex>@x,y,w,h]` tag.
  Moving or resizing the panel updates the rect on the next send (no chat spam).
- The HUD locates the WoW client window (X11 / Wine on Linux, Win32 on Windows)
  and draws a borderless, always-on-top, **click-through** (`XFixes` empty input
  shape / `WS_EX_TRANSPARENT`), WoW-chat-styled answer box aligned over the
  panel's results area.
- The docked box automatically hides whenever WoW loses focus, is minimized, or
  the `/bgm` panel closes (`[BGM:panel=close]`).
- Fine-tune alignment with `/bgm dock nudge <x> <y>` (or `dock_offset_x` /
  `dock_offset_y` in `config.ini`), and toggle with `/bgm dock on|off` (or
  `dock_enabled = true|false`). The **Get answer** (`ReloadUI()`) button stays
  available as a backup.

### Asking from inside the game (v0.7.0)

You can ask your bot directly from the in-game `/bgm` panel without leaving WoW:

1. **Outbound (game -> HUD):** Pressing Enter in the panel (or `/bgm ask <question>`)
   joins a private per-character custom chat channel (`bgm<8hex>`, passworded and
   hidden from your chat tabs), posts `[BGM:<bot>#<6hex>] <question>`, and toggles
   `LoggingChat(false)` / `LoggingChat(true)` to flush `Logs/WoWChatLog.txt` to
   disk. The HUD filters for your own character's lines in that channel, dedupes
   by tag, and forwards the question to the selected bot.
2. **Inbound (HUD -> game):** When the bot replies, the HUD shows the answer
   immediately on the overlay and atomically writes the last 20 answers to
   `Interface/AddOns/BlackGrokMountain/Answers.lua` (the same pattern WeakAuras
   Companion uses; `--install-addon --force` preserves existing answers).
3. **Reload cost:** WoW only reads addon Lua files at login or `/reload`, so
   pulling each answer into the in-game panel costs **one `/reload`** (a few
   seconds of loading screen). Once a question is pending, a **Get answer**
   button appears in the panel footer; clicking it calls `ReloadUI()` and reopens
   the panel with new answers marked `[NEW]`. If you want answers instantly with
   no reload, press `Ctrl+Shift+G` and ask on the HUD directly.

The panel is resizable from the grip in its bottom-right corner, between
320x250 and 800x760. Its size and position are saved per account. The footer
stacks the status line, the hint, and a bottom row with the minimap checkbox,
the opacity slider, and the resize grip, and reflows when the panel is resized.

The panel background is see-through (30% by default). Change it with the
slider at the bottom right of the panel or `/bgm opacity <0-100>`; the value is
saved per account. Text has a subtle shadow so it stays readable.

The panel also searches a small bundled quest list. Type `Mankrik`
(or "where's Mankrik's wife?") to see the quest, the quest giver or objective
NPC, the zone and coordinates, and whether the quest is in your quest log.
The same hotkey hint appears at the bottom of the panel. The panel is movable,
and Escape closes it.

Slash commands:

| Command | Action |
| --- | --- |
| `/bgm` or `/blackgrok` | Open or close the quest panel. |
| `/bgm find <text>` | Open the panel and search, e.g. `/bgm find Mankrik`. Any other text after `/bgm` also searches. |
| `/bgm minimap` | Restore the minimap button at its saved position. Hiding is only possible with the checkbox in the panel. |
| `/bgm bot [name]` | Show or choose the bot: `blackgrok`, `donald`, `ultron`. |
| `/bgm opacity <0-100>` | Set the panel background opacity. |
| `/bgm ask <question>` | Send a question to the selected bot. |
| `/bgm status` | Show the latest snapshot status (what plain `/bgm` printed before v0.4.0). |
| `/bgm snapshot` | Record a fresh snapshot now. |
| `/bgm help` | List commands. |

Quest data lives in `addon/BlackGrokMountain/QuestData.lua`, separate from the
addon logic, with its format documented at the top of the file. The starter set
is small; every coordinate was checked against the map pins on the matching
Wowhead Classic NPC page, and each entry cites its source. Add entries by
copying an existing block. The HUD attaches matching entries to every question
sent to a bot. It reads the installed addon's `QuestData.lua`, falling back to
the copy shipped beside the executable or in the repository. The data is original work under this repository's
MIT license and does not include Questie or other GPL databases.

The addon only uses the game's UI API. It cannot start programs or open network
connections, and it does not use pixel or screen-reading tricks. It uses only sanctioned UI APIs: SavedVariables snapshots, a private chat channel logged to `Logs/WoWChatLog.txt`, and `Answers.lua` loaded on `/reload`.
The minimap button opens the in-game panel; the desktop HUD is shown with the
hotkey.

## HUD auto-start and the show/hide hotkey

```sh
blackgrok-mountain --watch-wow
```

`--watch-wow` starts the HUD **hidden** and keeps it resident. About once a
second it checks the process list for the WoW client (`Wow.exe`, including
under Proton/Wine on Linux). When WoW starts, the HUD stays hidden until you
ask for it. When WoW exits, the HUD hides and the watcher keeps waiting for the
next launch. In watch mode, Escape and the HUD's close button hide the window
instead of quitting the watcher.

**Default hotkey: `Ctrl+Shift+G`** toggles the HUD. Change it with
`hud_hotkey = Ctrl+Alt+B` in `config.ini` or `--hotkey <combo>`; a hotkey needs
at least one modifier. If you change it, the in-game tooltip still says
`Ctrl+Shift+G`, so keep the default unless you also edit `HUD_HOTKEY` in
`BlackGrokMountain.lua`.

| Platform | Global hotkey behavior |
| --- | --- |
| Windows | `RegisterHotKey`. Works system-wide. If another app already owns the combination, the HUD logs that and `--toggle` still works. |
| Linux, X11 session | `XGrabKey` on the root window through libX11 (loaded at runtime). Works system-wide. |
| Linux, Wayland session | Limited. Wayland does not let apps grab global keys. The X11 grab through XWayland only sees keys while an XWayland window has focus, so it is not reliable. Bind a desktop keyboard shortcut to `blackgrok-mountain --toggle` instead. |

`--toggle` asks the running HUD to show or hide, and exits with an error if no
HUD is running. Only one HUD instance owns the toggle channel; a second
`--watch-wow` exits.

### Start the watcher at login

**Linux (systemd user service):**

```sh
mkdir -p ~/.local/bin ~/.config/systemd/user
cp blackgrok-mountain ~/.local/bin/
cp scripts/autostart/blackgrok-mountain-watch.service ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now blackgrok-mountain-watch.service
```

Or copy `scripts/autostart/blackgrok-mountain-watch.desktop` into
`~/.config/autostart/` (the binary must be on `PATH`). For Wayland, also add a
custom keyboard shortcut in your desktop settings that runs
`blackgrok-mountain --toggle`.

**Windows (Startup folder):**

```powershell
powershell -ExecutionPolicy Bypass -File scripts\autostart\install-autostart-windows.ps1 -ExePath C:\path\to\blackgrok-mountain.exe
```

This creates a "BlackGrok Mountain watcher" shortcut in your Startup folder
(`shell:startup`) that runs `blackgrok-mountain.exe --watch-wow`. Remove it with
`-Remove`. Alternatively, create a Task Scheduler task "At log on" that starts
the same command.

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
tools/run-bounded.sh -- /tmp/bgm-build/blackgrok-mountain --version
tools/run-bounded.sh -- /tmp/bgm-build/blackgrok-mountain --self-test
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

## Testing

On Linux, run every ad-hoc GUI or AppImage QA launch on an **isolated display**
(never your active desktop) through the bounded launcher:

```bash
tools/run-bounded.sh --timeout 120 -- <binary> --config <test-config>
```

Use a separate test config based on `config.example.ini`, with a unique filename
such as `/tmp/blackgrok-mountain-qa.ini`. The launcher stops the whole process group when the
command exits, the timeout expires, or the launcher is interrupted, including
child processes of AppImage runtimes. Run it in the foreground and do not nest
calls. Use the normal launch command for your everyday HUD.

To check for leftovers before and after a test, pass only that unique test
config path to `--pattern`:

```bash
tools/run-bounded.sh --timeout 120 --pattern '/tmp/blackgrok-mountain-qa[.]ini' -- ./build/blackgrok-mountain --config /tmp/blackgrok-mountain-qa.ini
```

Do not use a broad `--pattern blackgrok-mountain` on a machine running the live HUD,
because it also matches the live HUD.

## Connect your own Grok Bot assistants over Discord (v0.6.0)

BlackGrok Mountain routes your in-game and HUD questions through **your Discord channel** to **your Grok Bot assistants**, preserving each assistant's memory and personality. Connect each assistant to a Discord bot that answers mentions in that channel. No guild, channel, or bot IDs are hardcoded; everything lives in your local `config.ini`.

If you don't set up Discord at all, the HUD stays completely usable and falls back to the built-in Demo/Offline and OpenAI-compatible API modes.

### Setup in 4 steps

1. **Create or pick a Discord channel** (for example `#blackgrok`), enable Developer Mode in Discord, and copy the **Channel ID**.
2. **Create a posting/reading identity:**
   - Create a Discord bot in the [Discord Developer Portal](https://discord.com/developers/applications) (or reuse a utility bot), invite it to your server with **View Channel**, **Send Messages**, and **Read Message History** permissions in that channel, and keep its token in an environment variable (e.g. `BGM_DISCORD_BOT_TOKEN`) or a private local file.
   - *(Optional)* If you want questions posted under a custom webhook name/avatar, create a channel webhook and reference its URL via `webhook_url_env` or `webhook_url_file`. A bot token is still needed to poll replies back from the channel.
3. **Allowlist the HUD identity on your target bots:** Most Discord bots ignore messages from other bots or webhooks by default. Allowlist your HUD bot/webhook ID on each bot you want to talk to, and make sure the target bot has **Message Content Intent** enabled.
4. **Fill in `config.ini`** (see [`config.example.ini`](config.example.ini)):
   - Add a `[discord]` section with `channel_id` and `bot_token_env` (or `bot_token_file`).
   - Add one `[bot.<id>]` section per bot with `kind = discord`, `name`, `discord_user_id` (or `mention`), and an optional `timeout`.
   - Set `active_bot = <id>` (or `default_bot = <id>`) to choose your default bot.
   - Run `blackgrok-mountain --install-addon --force` to sync your configured bot names into the in-game addon's right-click cycle list (and `/bgm bot <name>`).

### Ready-to-paste Grok Bot setup prompts

Want your own Grok Bot to connect itself or generate your `config.ini`? Copy the ready-to-paste prompts in **[`docs/setup-prompts.md`](docs/setup-prompts.md)** — or click the **`?`** button in the HUD header to copy them directly to your clipboard.

### How reply matching works

- Every question is posted as `<@BOT_USER_ID> [BGM#<tag>] <question>` followed by a `[Bundled quest and NPC references]` block (matching names, zones, coordinates, and sources), the live game context (character, zone, coordinates, and active quests), and optional Wowhead Classic hits.
- The HUD polls the channel over REST (`libcurl` on Linux, `WinHTTP` on Windows — no extra dependencies), shows `Waiting for <bot>...`, and **strictly ignores replies from anyone except the chosen bot's `discord_user_id`**.
- Bots can reply using Discord's native Reply feature or by including `[BGM#<tag>]` in their message.
- You can also test any configured bot headlessly from the command line:
  ```bash
  blackgrok-mountain --bot <id> --ask "Where is Mankrik's wife?"
  ```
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
| `kind` | `discord` (a Grok Bot assistant reached over Discord), `openai` (any OpenAI-compatible `/chat/completions` endpoint), `webhook` (JSON webhook, e.g. a Grok Bot routine), or `demo`. |
| `url` | Endpoint URL. |
| `model` | Model name for `openai` endpoints. |
| `api_key_env` | Name of an environment variable holding the key. Keys are never stored in the file or the repository. |
| `auth_header` | Optional header name for the key (default `Authorization: Bearer <key>`). |
| `timeout` | Request timeout in seconds (default 60). |

Global keys: `opacity`, `text_brightness`, `active_bot`, `wow_root`, `watch_mode`, `auto_wowhead`, `builtin_bots`, `ah_api_url`, `armory_url`, `warcraftlogs_url`, `hud_hotkey` (default `Ctrl+Shift+G`).

Every question carries a compact context block: character, level, class, zone,
coordinates, active quests, and recent combat events.

**Privacy:** every question attaches live character/zone/quest/combat context.
Asking a Grok Bot assistant over Discord sends that context to your Discord
channel and to that assistant, so use a private channel. The optional xAI API
also sends it off-box.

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
| `--watch-wow` | Start hidden and stay resident, following the WoW process. Show or hide with `Ctrl+Shift+G` or `--toggle`. |
| `--toggle` | Ask the running HUD to show or hide, then exit. |
| `--hotkey <combo>` | Show/hide hotkey for this run (default `Ctrl+Shift+G`). |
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

Enable it on the character screen. The Grok button appears on the minimap;
click it or type `/bgm` to open the quest panel. `/bgm status` shows the latest
snapshot, `/bgm snapshot` records a fresh snapshot, and `/bgm help` lists commands.
The installer copies every file in `addon/BlackGrokMountain/`, including `QuestData.lua`.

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
