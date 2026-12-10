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
- **Settings menu**, in the middle (`menu_key`, F2: Esc is the game's own menu): the debug panel, name tags and their
  distance, the player list, notices, the text chat, the interface size, and the voice chat (on or off, push to talk
  or open microphone, volume, microphone gain). Up and down choose a row, left and right or Enter change it, Esc or F2
  close it; a pad's D-pad, A and B work too. While it is open the game gets no keyboard. A change shows at once and is
  written to `vimp.ini` (code: `client/settings.h`).
- **Interaction prompts** of the scripts, anchored to a place, an entity or a player: a white rounded key with its
  letter in black and the action in white capitals, as the game draws its own; a small dot while in sight but not
  near. The API is in `docs/RESOURCES.md`.

`vimp.ini` is watched while playing: when another program changes one of the menu's keys (the launcher's Settings,
whose *In game* section has the same rows, or an editor), the game applies it within a second and says so in a notice.
A `VIMP_*` variable still wins at start, but a later change to the file is applied.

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
| `chat` | 1 | 0: no chat lines are shown and T does nothing |
| `chat_key` | Enter | the key that opens the chat: Enter (the main one or the keypad's), a letter, a digit or F1 to F24 |
| `disable_phone` | 1 | 1: `phone_action` is disabled every frame and the game never sees `phone_key`, so the phone does not open (F2: Game phone off). 2: also puts the phone away if it comes out anyway; untested. 0: off |
| `phone_key` | T | Keys kept from the game, comma separated (letters, digits, F1-F24, UP DOWN LEFT RIGHT; `none`). Under larp T is the pad's d-pad up (controls.ini `dpad_up = UP, T`). The chat still gets them |
| `phone_action` | INPUT_PHONE | The control action disabled: VI's controls are the joaat of V's names (INPUT_PHONE = 0x4CF871D0, seen by `controls`). A name, `0x<hash>`, a number, or -1 for none |
| `menu_key` | F2 | the key that opens the settings menu: a letter, a digit or F1 to F24 |
| `debug` | 0 | the debug panel (`debug_key`, F11, shows and hides it) |
| `dev` | 0 | 1: the test bench (`mirror`, `probe`, `record`, `autotest`, `observe`, `vista`, `top_cam`, `jump_mode=test`); without it those keys are ignored |

## Trying it without the game

`build\client\Release\ui_preview.exe <background.jpg> <out.png>` draws every part with sample players over an image;
scene 4 (`ui_preview <in> <out> 1920 1080 4`) draws the settings menu, scene 8 the scripts' interaction prompts.
`vimp-bot --names Lucia,Mateo,Sofia --showcase` puts three bots on a server to look at in game: one loses health and
goes down for 4 s out of every 30, one has a pistol and aims half the time, and one is healthy.

## Still to do

- Chat: no history to scroll back, no commands yet (`/me`, FiveM's `chat` resource and its `chatMessage` event).
- Tags show through walls: there is no visibility test.
