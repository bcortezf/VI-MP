# The VI:MP identity

The multiplayer is called **VI:MP**. This document defines how it looks. The in-game overlay already uses it; the
window is written in HTML, ready for `vimp.exe` to host.

| What | Where |
|---|---|
| Brand sheet, banner and icon | `design/brand.html`, `design/banner.html`, `design/icon.html` (images in `design/screenshots`) |
| Colours and type for HTML | `design/vimp.css` |
| The same colours, and the overlay drawing code | `client/ui_kit.h` |
| The window, with data and keyboard | `launcher/index.html`, `launcher.css`, `app.js` |
| Fonts and their licences | `assets/fonts`, `assets/fonts/LICENSES.md` |

To redo an image: `sh design/shot.sh banner.html 1280 720`.

## Brand

- **Name:** VI:MP, always in capitals and with the colon. In file names and commands it stays `vimp`.
- **Logo:** Barlow Condensed Black Italic. The colon is two slanted squares, flamingo on top and aqua below. On a
  coloured background it goes in a single ink. The "VI" with sunset bands is for covers only.
- **The stripe:** three slanted bands (flamingo, sunset, aqua, in a 5 : 2 : 1 ratio). It crowns the panels.
- **Shapes:** sharp rectangles with one end slanted 12 degrees, like the italic of the logo. No rounded corners, no
  frosted glass, no gradients (except darkening a photo so text reads on it).

## Palette

| Name | Hex | Use |
|---|---|---|
| Night 0 to 3 | `#0B0914` `#131022` `#1C1730` `#2A2344` | backgrounds, from deepest to highest |
| Flamingo | `#FF4F8B` | the accent: selection, main button, focus |
| Sunset | `#FF9A4D` | second accent; in game, "armed" |
| Aqua | `#27D3C3` | third accent; arrival notices |
| Sun | `#FFD166` | yourself, favorites |
| Sand | `#FFF3E4` | text |
| Mist | `#A99FC2` `#6F668C` | secondary text |
| OK, Warning, Danger | `#3EE0A1` `#FFC247` `#FF5A3C` | health, ping and connection |

Flamingo never means an error: the danger red leans orange so the two are not confused.

## Typography

- **Barlow Condensed** (SemiBold, Bold, ExtraBold, Black Italic): logo, headings, spaced capital labels, figures,
  and the whole overlay.
- **Barlow**: body text and forms in the window.
- **Mr Dafoe**: only the "multiplayer" signature next to the logo.

All three are under the SIL Open Font License 1.1.

## The overlay

ViceHook only draws rectangles, text in Segoe UI, and images. To use our own typeface and the slanted shapes,
`ui_kit.h` draws each string and each shape once with GDI+ into a small PNG (`%TEMP%\vimp-ui\<pid>`) and hands it to
ViceHook as a texture. The fonts are embedded in `vimp.asi` (`ui_fonts.rc`), so installing it does not change.

- A new string is drawn the first time it appears (up to 24 per frame); for that frame it shows in Segoe UI.
- ViceHook never frees textures. There is a cap of 6000 per session; past it, new strings show in Segoe UI. A long
  chat would reach it: before building chat, ViceHook needs a `drawText` that takes a font, or a way to free
  textures.
- `build\client\Release\ui_preview.exe <background.jpg> <out.png> [width height] [scene]` draws the same interface
  over an image, without the game (scene 0: everything; 1: connecting; 2: no answer; 3: refused).
- The chat and its input line are drawn (`kit::chatLine`, `kit::chat`) but nothing feeds them yet: the protocol has
  no chat message.

## The window

`launcher/` is the whole window: a list with search, filters, favorites, server detail, direct connect, and keyboard
control (arrows, Enter, Ctrl K). It does nothing on its own: it talks to the program that shows it.

- The program calls `window.vimp.state({ profile, game, client, vicehook, servers })`, and
  `window.vimp.server({ id, ... })` when one changes. A server has: `id, name, addr, sub, mode, language, players,
  slots, ping (null: no answer), fav, recent, locked, photo, description, resources[], who[]`.
- The window sends `{cmd:'play', id}`, `{cmd:'direct', addr}`, `{cmd:'fav', id, on}`, `{cmd:'copy', text}`,
  `{cmd:'win', what}` and `{cmd:'ready'}` through `chrome.webview.postMessage`.
- Opened in a browser, it uses sample data.

Still to do: show it from `vimp.exe` (a frameless WebView2, 1280 x 800 at least) and wire those messages to
`vimp servers`, `vimp play` and `vimp config`. The "My server" and "Settings" tabs and the profile picker are in the
bar but have no screen of their own yet.
