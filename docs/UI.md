# The VI:MP in-game interface

Code: `client/ui.h` (included by `vimp.cpp`; turns players into simple views) and `client/ui_kit.h` (the drawing:
colours, typeface and shapes of the identity, see `docs/IDENTITY.md`). ViceHook only draws rectangles, text in Segoe
UI, and images, so `ui_kit.h` draws each string in Barlow Condensed into a texture.

## What it shows

- **Name tags** over each remote player: a dark plate with a slanted edge, the name, a health bar (green, amber,
  red), and below it the state and the distance. States: `down` (name and edge in red), `shooting`, `aiming` and
  `armed` (orange edge), `driving` and `passenger`. Tags shrink with distance, fade past 60 % of `tag_range`, and
  are not drawn beyond it.
- **Connection badge**, bottom left: the VI:MP logo, a dot that is green (connected), pulsing amber (connecting) or
  red (no answer or refused), the server, your name, and the ping in colour.
- **Player list**, top right: yourself first and up to 12 rows sorted by distance, each with a state dot, the name
  (clipped when long), the state, a health bar and the distance. F3 shows and hides it.
- **Notices**, top left: "X is near", "X left", "Connected to", "Lost the connection to the server", "The server
  refused the connection". They also go to `vimp.log` as `ui: ...`.
- **Chat**, bottom left above the badge: the last 7 lines for 14 s each, the server's own lines (joins, leaves) in
  italics. T opens the entry line, Enter sends, Esc closes; while it is open the game gets no keyboard. Lines are
  typed with the game window's keyboard layout, accents with dead keys included (´ then a gives á). What players type
  is drawn in ViceHook's own Segoe UI, not as textures: every texture stays until the game closes, and a chat would
  run out of them. Each line also goes to `vimp.log` as `chat: ...`.

A full health bar is the highest health seen (ours or anyone's), because a character's maximum cannot be read
without a native that is not tested yet.

## Options (`vimp.ini` or `VIMP_*`)

| Key | Default | What it does |
|---|---|---|
| `tag_range` | 150 | metres up to which tags show |
| `players_list` | 1 | 0: no list |
| `players_key` | F3 | key for the list (F4 to F10 belong to larp and ViceHook; F11 is the debug panel) |
| `notices` | 1 | 0: no notices |
| `ui_scale` | 1 | everything bigger or smaller (0.5 to 3) |
| `tags` | 1 | 0: no tags |
| `chat` | 1 | 0: no chat (the server is not told we show it) |
| `chat_key` | T | the key that opens the chat: a letter, a digit or F1 to F24 |

## Trying it without the game

`build\client\Release\ui_preview.exe <background.jpg> <out.png>` draws every part with sample players over an image.
`vimp-bot --names Lucia,Mateo,Sofia --showcase` puts three bots on a server to look at in game: one loses health and
goes down for 4 s out of every 30, one has a pistol and aims half the time, and one is healthy.

## Still to do

- Chat: no history to scroll back, no commands yet (`/me`, FiveM's `chat` resource and its `chatMessage` event).
- Tags show through walls: there is no visibility test.
