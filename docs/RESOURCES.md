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
| Events playerJoining, playerDropped, onResourceStart | done |
| ACE permissions | done (`server/src/ace.rs`) |
| Client scripts in vimp.asi | done (`client/scripts.cpp`) |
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
