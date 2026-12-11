# The VI:MP trainer and resource pages (NUI)

`vimp-trainer` is a resource like any other (`testdata/example/resources/vimp-trainer`): Lua for the client and the
server, and an HTML menu shown with FiveM's NUI functions. It is also the first user of VI:MP's NUI.

## Using it

Add it to `server.cfg`:

```
ensure vimp-trainer
add_ace group.admin vimp.trainer.world allow     # who may change the time and weather for everyone
```

In the game, **F1** opens and closes the menu (`Config.Key` in `config.lua`; the command is `trainer`). While it is
open it has the keyboard and the mouse: **↑ ↓** move, **Enter** selects, **← →** change a value or toggle,
**Backspace** goes back, **Esc** or **F1** closes. The mouse works too.

| Page | What it does |
|---|---|
| Player | Heal (health and the ped's vitals), god mode, noclip (W/S along the view, Space/Ctrl up and down, Shift faster), clear the wanted level |
| Vehicles | Make a vehicle from the list (by category) or by its 64-bit model key; the player gets in at the wheel, and the trainer's previous vehicle goes. Repair, put back on its wheels, vehicle god mode, delete, and the current vehicle's model key |
| Teleport | To the map's waypoint (waits for the ground to load), the server's places, the player's own places (saved on their PC, **Delete** forgets one), coordinates (`x, y` lands on the ground) |
| Weapons | The game's weapon sets (cheat loadouts), refill the current weapon, infinite ammo |
| World | Time (hour and minute, presets), freeze time, weather, or the game's own weather: for the **whole server** |

A vehicle made by the trainer is the player's vehicle as soon as they sit in it, so the others see it like any car
of theirs (VI:MP's vehicle sync). The trainer never touches traffic or pedestrian density: VI:MP's world has only
players.

## Permissions

- **World** actions go to the server, which checks `vimp.trainer.world` (ACE) and tells the player when it refuses.
  The server keeps the world in `GlobalState.vimpTrainerWorld` (`{ hour, minute, frozen, weather }`), so a player who
  joins later gets it. While the time is not frozen the server's clock moves one game minute every
  `vimp_trainer_minute_ms` (2000 ms) and is said again every 10 s; each game corrects its clock when it is 2 minutes
  off. Until someone sets the world, each game keeps its own.
- **Player** actions are free. With `setr vimp_trainer_ace 1` they need `vimp.trainer.player`. They run in the
  player's own game, so as in FiveM a modified client can still do them: this keeps honest players in line, it is
  not anti-cheat.

## Adding vehicles and places

`config.lua` holds the lists. GTA VI names models by 64-bit keys, not GTA V names: sit in a car and look at
*Vehicles > This vehicle's model*, or use ViceHook's console (`GET_ENTITY_MODEL`). Then `restart vimp-trainer` in
the server window sends the new list to everyone.

The four cars listed are the models VI:MP already uses (`/car`, seen in the game's own vehicle pool); their names are
placeholders until the models are identified.

A place with `indoors = true` (Jason's house) is reached on foot: a player in a vehicle gets out of it first, so the
vehicle does not end up inside the house.

## Tested in the game (2026-12-10)

Works: the menu over the game (keyboard and mouse focus), making a car (everyone sees it; the player is put at the
wheel), teleporting with the car to a place, the server's time (noon, sunset) for everyone, toasts. Not seen working:
**heavy rain** (`SET_WEATHER_TYPE` is called as ViceHook's ViceMenu does; the sky clouded over but no rain fell in
30 s), so the weather list is unconfirmed. Not tried: `indoors` places on foot, noclip, weapon sets, coordinates.

## What it needs from VI:MP

These were added for it, and any resource can use them:

| Function | Notes |
|---|---|
| `SendNUIMessage`, `RegisterNUICallback`, `SetNuiFocus`, `IsNuiFocused`, `GetParentResourceName` in the page | See NUI below |
| `CreateVehicle(model, x, y, z, heading)` | GTA VI makes vehicles over a few frames: the script's thread waits (call it from a thread or a callback). Returns 0 if the game would not make it |
| `DeleteEntity`, `DeleteVehicle` | The native takes a pointer; this hides it, as FiveM does |
| `GetGroundZFor_3dCoord(x, y, z)` | Returns `found, z`, as in FiveM |
| `GetVehiclePedIsIn(ped, last)` | On top of `GET_VEHICLE_PED_IS_USING` |
| `GetEntityModel(e)` | The whole 64-bit key (the plain native keeps 32 bits) |

Natives GTA VI does not have, so the trainer does without: `SetPedArmour` (no armour), `GiveWeaponToPed` and ammo by
weapon (weapon sets instead), `NetworkOverrideClockTime` (the server's clock instead).

## NUI: how resource pages work

FiveM draws every resource's `ui_page` with a Chromium inside the game. VI:MP uses the WebView2 that Windows already
has, in a window of its own over the game (decision of 2026-12-10, see FIVEM-COMPAT.md section 7):

1. The server sends a resource's client files, and its `ui_page` path as one more file (`__vimp_ui_page`). An older
   client keeps that as a file nobody reads.
2. When such a resource starts, vimp.asi (`client/nui.cpp`) starts `vimp.exe nui` once: the `vimp.exe` that started
   the game says where it is (`VIMP_NUI_HOST`; `nui_host` in `vimp.ini` also works). It listens on a free local
   port and hands it over with the game's window.
3. `vimp nui` (`cli/src/nui.rs`) opens a borderless, transparent window owned by the game's window, on top of its
   client area, which it follows ten times a second. Every page is an iframe of one root page, served from memory
   at `http://nui.localhost/<resource>/<file>`.
4. Into every HTML file goes a small script first: `GetParentResourceName()`, and `fetch` or `XMLHttpRequest` to
   `https://<resource>/<name>` (also jQuery's `$.post`) become a call to that resource's `RegisterNUICallback`. The
   answer comes back as the response body (JSON).
5. `SendNUIMessage(data)` reaches the page as a `message` event, as in FiveM (`window.addEventListener('message')`).
   Messages sent before the page loads wait for it.
6. While no page has the focus the window lets the mouse through and never takes the keyboard. `SetNuiFocus(true,
   true)` brings it to the front (vimp.asi allows it to take the foreground) and gives the page both; the game does
   not get keys meanwhile, and key mappings (`RegisterKeyMapping`) wait. `SetNuiFocus(false, false)` gives the game
   the foreground back.

The frames on the socket are `u32 length`, then `u8 kind` and its fields (each `u32 length` and bytes):

| Kind | Way | Fields |
|---|---|---|
| 1 file | to the window | resource, path, bytes |
| 2 page | to the window | resource, ui_page path |
| 3 drop | to the window | resource |
| 4 message | to the window | resource, JSON |
| 5 focus | to the window | resource, keyboard `1`/`0`, cursor `1`/`0` |
| 6 reply | to the window | call id, text |
| 10 call | to the game | resource, callback name, body, call id |
| 11 hello | to the game | (none) |

Limits, for now:

- It does not work with the game in exclusive fullscreen (a window cannot be drawn over it). Larp's windowed and
  borderless modes are fine.
- No DUI (pages drawn on textures in the world), no `nui://` URLs, no loading screens.
- `SetNuiFocusKeepInput` is accepted and ignored: with the focus, the game gets no input.
- A page that holds the focus also covers the game's own cursor; the mouse is the page's until it lets go.

`tools/trainer-test.ps1` tests it all in the game: it takes the `JUEGO-EN-USO.txt` lock, installs the built
`vimp.asi`, starts a server with the trainer, drives the menu by keys and saves screenshots.
