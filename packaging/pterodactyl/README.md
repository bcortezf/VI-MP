# VI:MP on Pterodactyl

`egg-vi-mp.json` runs `vimp-server` under Pterodactyl (Panel 1.x; Panel 2.0 imports 1.x eggs), built from
this repository's source on the node, following a branch or the stable or beta releases, and
`vimp-autoupdate` restarts it when there is something new.

| File | What |
|---|---|
| `egg-vi-mp.json` | the egg (made by `build-egg.py` from `start.sh`: do not edit it by hand) |
| `start.sh` | what the server runs: update, build, start (the egg's install writes it beside the server) |
| `Dockerfile` | the image: Pterodactyl's Rust yolk plus `g++` (the server's Lua, CfxLua, is C++) |
| `vimp-autoupdate.sh`, `.service`, `.timer` | the node's updater; `install-autoupdate.sh` installs them |

## Set up a node (once per Wings node, as root)

```
git clone https://github.com/bcortezf/VI-MP.git
docker build -t ghcr.io/bcortezf/vimp-pterodactyl:latest VI-MP/packaging/pterodactyl
bash VI-MP/packaging/pterodactyl/install-autoupdate.sh
```

The image name is not published yet: Wings cannot pull it and uses the copy built on the node.

## Add the egg and servers

1. Admin → Nests → Import Egg: `egg-vi-mp.json`, in any nest.
2. Create a server with the egg. One allocation is enough: the game uses its UDP port and the server
   list's `info.json` the TCP port of the same number. Give it 1 GB of RAM and 2 GB of disk: a build
   peaks around 650 MB; the running server uses a few MB.
3. Choose what it runs with **Update from**:

| Update from | Runs | For |
|---|---|---|
| `branch` (default) | the newest commit of **Branch** | testing a branch (`develop`, `feat/...`) |
| `stable` | the newest stable release `vX.Y.Z` (from `main`) | the public server: players on the stable channel (`vimp update`) have that client |
| `beta` | the newest release, betas included `vX.Y.Z-beta.N` (from `develop`) | the staging server, for players on the beta channel |

The first start builds the server (under a minute on a few cores); the console shows
`VI:MP server "<name>" ... on 0.0.0.0:<port>` once it runs. Players join with
`vimp play <node address>:<port>` (7788 when no port is given).

## Updates

- **At every start** (Auto update = 1, default) the server moves to what Update from names and rebuilds
  when the code changed; cargo rebuilds only what changed. A failed build, or a repository it cannot
  reach, starts the build that was there.
- **vimp-autoupdate** looks every 5 minutes: for each running VI:MP server on the node with Auto update
  = 1 whose target has a commit it does not run, it restarts the server, after warning the players in
  the chat when there are any (2 minutes, then 30 seconds; `/etc/default/vimp-autoupdate` changes the
  wait and the messages). A target that did not start (a failed build) is not tried again until a newer
  one. Logs: `journalctl -u vimp-autoupdate`; see what it would do: `VIMP_DRY_RUN=1 vimp-autoupdate`.
- **Auto update = 0** keeps the code as it is until **Reinstall** (Settings → Reinstall Server), which
  moves to the target and rebuilds at the next start, keeping `server.cfg`, `resources` and every other
  file of the server.
- Options with a variable (name, max players, range, tick rate, password, spawn) need only a restart.

So a change reaches players this way: server-only code goes out with the next commit (branch) or release
(stable, beta); a client or protocol change needs a release, which `vimp` installs for players on that
channel when they open it, and the server on that channel follows it within minutes. A client whose
protocol differs is refused with "update vimp.asi".

After changing `start.sh` or the egg: run `build-egg.py`, update the egg in the panel (Import over it),
Reinstall the servers (they get the new `start.sh`), and run `install-autoupdate.sh` again on the node.

## Files in the server's folder

| Path | What |
|---|---|
| `start.sh` | written by the install |
| `src/` | the clone (do not edit it: updates replace it) |
| `vimp-server` | the running build; `.vimp-built` names its commit |
| `.target/`, `.cargo/` | cargo's build cache and downloaded crates |
| `server.cfg` | optional: a FiveM-style config, used when present, with `resources/` beside it |
