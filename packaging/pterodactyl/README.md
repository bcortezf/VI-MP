# VI:MP on Pterodactyl

`egg-vi-mp.json` runs `vimp-server` under Pterodactyl (Panel 1.x; Panel 2.0 imports 1.x eggs), built from
this repository's source on the node.

## Set up a node (once per Wings node)

The egg's image is Pterodactyl's Rust yolk plus `g++` (the server's Lua, CfxLua, is compiled as C++).
Build it on every node that will run VI:MP:

```
git clone https://github.com/bcortezf/VI-MP.git
docker build -t ghcr.io/bcortezf/vimp-pterodactyl:latest VI-MP/packaging/pterodactyl
```

That name is not published yet: Wings cannot pull it and uses the copy built on the node.

## Add the egg and a server

1. Admin → Nests → Import Egg: `egg-vi-mp.json`, in any nest.
2. Create a server with the egg. One allocation is enough: the game uses its UDP port and the server
   list's `info.json` the TCP port of the same number. Give it 2 GB of RAM and 1 GB of disk: the first
   build needs them; the running server uses a few MB.
3. Set **Branch** (`main`, `develop`, `feat/...`). The first start builds the server (under a minute on a
   few cores) and the console shows `VI:MP server "<name>" ... on 0.0.0.0:<port>` once it runs.

Players join with `vimp play <node address>:<port>`.

## Updates

- **Auto update = 1** (default): every start fetches the branch's newest commit and rebuilds when the code
  changed; cargo rebuilds only what changed. Restarting the server from the panel is the update. A
  failed build, or a repository it cannot reach, starts the build that was there.
- **Auto update = 0**: the code stays as it is until **Reinstall** (Settings → Reinstall Server), which
  fetches the branch again and rebuilds at the next start. Reinstall keeps `server.cfg`, `resources` and
  every other file of the server.
- Options with a variable (name, max players, range, tick rate, password, spawn) need only a restart.

`start.sh` runs from the server's clone, so a change to it arrives with the code.

## Files in the server's folder

| Path | What |
|---|---|
| `src/` | the clone (do not edit it: updates replace it with the branch) |
| `vimp-server` | the running build; `.vimp-built` names its commit |
| `.target/`, `.cargo/` | cargo's build cache and downloaded crates |
| `server.cfg` | optional: a FiveM-style config, used when present, with `resources/` beside it |
