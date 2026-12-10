# Game layers ("builds")

VI:MP runs on the game layers of the VIctory family. They all run the same game, the Xbox Series build 1.0.2.1
(`game_scarlett_master.exe`, PE stamp 1794606036), and ViceHook finds the game under each one, so `vimp.asi` is
the same everywhere. Only `vimp.exe` needs to know which layer it starts (`cli/src/runtime.rs`).

| Build | Program | Variables | Where VI:MP puts the client | Tested |
|---|---|---|---|---|
| larp (larpcity/larp, "CNF") and its forks: larp-amd, GIMZZY's... | `bin\larp.exe` | `LARP_*` | `<folder>\mods` (larp loads it) | yes |
| VODKA (skuza's larp fork) | `vodka.exe` (alone in its folder) | `LARP_*` | `mods` beside `vodka.exe`; saves, settings.ini and caches where its launcher puts them (`%APPDATA%\app.skuza.vodka\data` and `cache` by default, read from its `launcher-config.json`), else `%LOCALAPPDATA%\larp`; graphics from its own settings.ini | yes |
| an older larp without its own mods loader | `bin\larp.exe` | `LARP_*` | `<folder>\mods` + ViceHook's loader `bin\xinput1_4.dll` | no |
| VIctory and its forks (VIctory Raptor, VIcious Scarlett...) | `victory.exe` (the folder, `bin\` or `target\release\`) | `VICTORY_*` | `mods` by the program + ViceHook's loader beside it | no |
| Darner | `bin\darner.exe` | `DARNER_*` | `%DARNER_HOME%\mods`, else `%LOCALAPPDATA%\darner\mods` | no |
| anything else | `runtime_command` | - | `runtime_mods` | no |

All three programs start the game the same way: `<program> run <game> --console series-x --execute`.

## Picking one

- Settings > Game folder: the layer's folder (Browse: pick its program). Settings > Build: found by itself, or
  pick one when a folder holds more than one.
- From a terminal: `vimp config larp <folder>` (the key keeps its old name) and `vimp config runtime
  auto|larp|victory|darner|custom`, or `--larp` and `--runtime` on `install`, `status`, `remove` and `play`.
- Custom: `vimp config runtime custom`, `vimp config runtime_command "C:\X\x.exe run {game} --execute"` (`{game}`
  is the game exe) and `vimp config runtime_mods C:\X\mods` (where that layer, or ViceHook's loader, loads
  `ViceHook.dll` from). VI:MP only adds its own `VIMP_*` variables there.

## What differs

- **Graphics**: the launcher's resolution, upscaler, quality, frame generation and controls are larp's names, which
  Darner shares (`DARNER_*`). VIctory forks have their own switches: pass them with `vimp play --set VICTORY_...=...`.
- **Saves**: freeroam without a save game copies the layer's data folder (without the saves) to a folder of VI:MP's
  own: `<larp>\vimp\<name>\data` for larp, `%LOCALAPPDATA%\ViMP\<layer>\<name>\data` for VIctory and Darner (VIctory
  refuses data inside its source folder). A custom layer plays from your save.
- **Intro movies**: for larp and its forks `vimp play` passes the game's own `-skipToIIS` (`run <game> ... -- -skipToIIS`)
  so it skips the startup logos; Settings > Intro movies, `vimp config skip_intro off` or `--no-skip-intro` keep them.
- **The game exe**: `--game`, `vimp config game`, else the one the layer knows (larp's `game-dir.txt`, Raptor's
  `game-path.txt`).
- **ViceHook's loader** (`xinput1_4.dll`): for a layer that loads no mods by itself. The layer's program imports
  `xinput1_4.dll` and Windows takes the copy beside it first; the loader hands XInput on to the system's and loads
  `ViceHook.dll` from the `mods` folder above the program, else beside it. VI:MP brings it in `loader\` beside
  `vimp.exe` (ViceHook's `ViceHookLoader` target) and never overwrites another mod's `xinput1_4.dll`.
- **Keys**: larp uses F5-F10, Darner F1, ViceHook F4; VI:MP uses F2 (menu), F11 (debug) and Enter (chat).
- **Network**: every layer here cuts the game's own connections (loopback only); `vimp.asi` uses the host's Winsock,
  which goes out under all of them.

A game build other than 1.0.2.1 is not supported: ViceHook binds natives by id for that build, and `vimp.asi` reads
a few of its addresses.
