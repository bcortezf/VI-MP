# Resources and scripts (FiveM-compatible)

VI:MP runs resources shaped like FiveM's: a folder with an `fxmanifest.lua` and Lua 5.4 scripts for the server, the
client, or both, started from `server.cfg`. The goal is to copy a FiveM resource into `resources\` and have it work
unchanged (the test case is pma-voice). `docs/FIVEM-COMPAT.md` has the full picture.

```
vimp-server --cfg server.cfg [--resources folder]
```

`server.cfg`: `ensure`/`start`/`stop`, `set`/`setr`/`sets` (convars; `setr` also reaches the clients), `exec`.
`[category]` folders inside `resources\` are walked as in FiveM. What you type in the server window runs as a
command (`RegisterCommand`, source 0). `testdata\example` is a small working example.

## Changing resources while the server runs

Edit a script and restart its resource from the server window; the server keeps running and players stay in.

| Command | What it does |
|---|---|
| `restart <resource>` | Stops it, reads its folder and `fxmanifest.lua` from disk again, and starts it. Only for a started resource |
| `ensure <resource>` | Starts it if it is stopped, restarts it if it runs |
| `start <resource>` | Starts it, and first its dependencies that are not running |
| `stop <resource>` | Stops it, and first the started resources that depend on it |
| `refresh` | Scans `resources\` again and lists new resources (start reads the folder anyway, so this is only needed to see what is there) |

Stopping a resource runs `onResourceStop` and `onServerResourceStop` in every resource (the stopping one too), then
closes its Lua state: its event handlers, threads, timers and exports go with it, and so do its commands
(`RegisterCommand`) and the access entries they added. State bags and convars stay, as in FiveM: they belong to the
server. Every player that runs scripts gets STOP (the client runs `onClientResourceStop` and `onResourceStop`,
closes the resource's Lua state, removes its commands and key mappings) and, on a restart, the new files and START.
Players who join later get the new version. A restart also restarts the resources that depend on the restarted
one, after it.

**Autoreload.** With `set vimp_autoreload 1` in `server.cfg` (off by default), the server looks at the files of
every started resource a few times a second and restarts a resource once its files changed and then stayed unchanged
for 300 ms (one save often writes several files). Folders starting with a dot and `node_modules` are left out. A
script can turn it on or off with `SetConvar('vimp_autoreload', '1')`.

**Permissions.** From the server window the commands are always allowed. From a script, `ExecuteCommand('restart
x')` runs as `resource.<name>` and needs the right, as in FiveM:

```
add_ace resource.myadmin command.restart allow
add_ace group.admin command allow    # every command, these included
```

The command runs once the script that asked has returned, so a resource may restart itself.

## Interaction prompts

GTA VI's `UI_PROMPT_*` natives register a prompt and answer as if it worked, but draw nothing (tested in game,
2026-12-10). VI:MP draws prompts in its own overlay instead, with the game's look: a white rounded key with its
letter in black, and the action to its right in white capitals with a soft shadow (`kit::prompt` in
`client/ui_kit.h`, drawn by `client/ui.h`).

```lua
local id = AddInteractionPrompt({
    coords = vector3(x, y, z),   -- or entity = handle, or player = serverId
    offset = vector3(0, 0, 1),   -- with entity or player: added to its position
    key = 'F',                   -- a RegisterKeyMapping keyboard name: 'E', 'G', 'F5', 'RETURN'...
    text = 'Examine',
    distance = 2.0,              -- nearer: the key and the text, and the key works
    range = 10.0,                -- nearer: a small dot, fading in
    onPress = function(id) end,  -- optional
})
SetInteractionPromptText(id, 'Examine again')
if IsInteractionPromptJustPressed(id) then ... end  -- true for one tick after a press
RemoveInteractionPrompt(id)
AddEventHandler('vimp:promptPressed', function(id) end)  -- every press, from any resource's prompt

DrawText3D(x, y, z, 'Garage 3')          -- this frame only: call it every frame, as in FiveM
DrawPrompt3D(vector3(x, y, z), 'G', 'Grab')
```

- When several prompts are within their `distance`, only the one nearest the middle of the screen takes its key;
  the others are drawn dimmer.
- The key is read, not taken from the game: pressing F for a prompt also does what F does in the game. It does
  nothing while the chat or the settings menu has the keyboard, or when the game window is not in front. A key
  already held when the prompt comes near does not press it.
- Prompts behind the camera or off the screen are not drawn. `DrawText3D` and `DrawPrompt3D` fade from 20 to 30 m.
- A resource's prompts go when it stops or restarts. A resource can only change or remove its own prompts.
- Example: `testdata/example/resources/prompts` (an "Examine" prompt 2 m ahead of where you spawn, "Wave" over every
  other player). `scripts_test --prompts` checks the API without a server or the game.

## Status

| Part | Status |
|---|---|
| `fxmanifest.lua`, globs, dependencies, `convar_category` | done (`server/src/resources.rs`) |
| Server scripts: one Lua state per resource | done (`server/src/script.rs`, `prelude.lua`) |
| Events: AddEventHandler, RegisterNetEvent, TriggerEvent, TriggerClientEvent(Internal), `source`, GetInvokingResource | done |
| Threads: CreateThread, Wait, SetTimeout, promise, Citizen.Await | done |
| Exports between resources, function references | done |
| Convars, commands, msgpack, json, vector2/3/4, GetHashKey | done |
| State bags: Player(id).state, GlobalState, Entity(id).state, AddStateBagChangeHandler | done; replicated to clients |
| Players: GetPlayers, GetPlayerName, GetPlayerPed, GetEntityCoords, DropPlayer, `vimp:<name>` identifiers | done |
| Events playerJoining, playerDropped, onResourceStart, onResourceStop | done |
| `restart`, `ensure`, `start`, `stop`, `refresh` while the server runs; `vimp_autoreload` | done (`server/src/manager.rs`) |
| ACE permissions | done (`server/src/ace.rs`) |
| Client scripts in vimp.asi | done (`client/scripts.cpp`) |
| Interaction prompts: AddInteractionPrompt, RemoveInteractionPrompt, SetInteractionPromptText, IsInteractionPromptJustPressed, DrawText3D, DrawPrompt3D | done, drawn by VI:MP's overlay; not yet seen in game |
| JS scripts | no (skipped with a warning) |
| Voice (Mumble* functions) | state only, no audio yet |
| NUI (resource HTML pages) | not yet |

## On the wire

Client files, events, state bags and replicated convars travel as *blobs* (`docs/PROTOCOL.md`). The server only
sends them to a vimp.asi that said HELLO_SCRIPTS.

## Testing without the game

`vimp-bot --scripts` says HELLO_SCRIPTS and prints what it receives; `--event name:hex` sends an event with its
arguments in msgpack. An example with pma-voice (a player joins radio 5):

```
vimp-server --cfg pma.cfg --resources C:\fivem-resources
vimp-bot --count 1 --prefix radio --event pma-voice:setPlayerRadio:9105
```
