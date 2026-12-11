"""Writes egg-vi-mp.json from start.sh: run it after changing start.sh or the egg's variables.

    python packaging/pterodactyl/build-egg.py

The install script writes start.sh beside the server (outside the clone), so a server following an older
release still has the current start.sh. Update a panel's egg with Admin -> Nests -> the egg -> Update
(or Import), then Reinstall the servers to give them the new start.sh.
"""

import json
import pathlib

HERE = pathlib.Path(__file__).resolve().parent
START = (HERE / "start.sh").read_text(encoding="utf-8").replace("\r\n", "\n")
MARK = "VIMP_START_SH_EOF"
assert MARK not in START

INSTALL = f"""#!/bin/bash
# VI:MP egg install: write start.sh, then clone the repository and move it to what UPDATE_FROM names.
# The server builds itself at its first start. "Reinstall" in the panel does this again and forces a
# fresh build, keeping server.cfg, resources and every other file of the server.
set -e
apt-get update -qq
apt-get install -y -qq --no-install-recommends git ca-certificates > /dev/null
cd /mnt/server
cat > start.sh << '{MARK}'
{START}{MARK}
chmod +x start.sh
rm -f .vimp-built
VIMP_ROOT=/mnt/server bash start.sh --fetch
echo "Install done: the first start builds vimp-server (a minute or so)."
"""


def var(name, desc, env, default, rules):
    return {
        "name": name,
        "description": desc,
        "env_variable": env,
        "default_value": default,
        "user_viewable": True,
        "user_editable": True,
        "rules": rules,
        "field_type": "text",
    }


EGG = {
    "_comment": "VI:MP (GTA VI multiplayer) server egg, made by packaging/pterodactyl/build-egg.py. "
    "Needs the image from packaging/pterodactyl/Dockerfile on each node.",
    "meta": {"version": "PTDL_v2", "update_url": None},
    "exported_at": "2026-12-11T21:30:00+00:00",
    "name": "VI:MP",
    "author": "noreply@vi-mp.invalid",
    "description": "VI:MP server (GTA VI multiplayer; UDP, and its info.json on TCP, same port). Built from "
    "source at the first start. With Auto update on, every start moves to the newest commit of the branch, "
    "or the newest stable or beta release (Update from), and rebuilds when the code changed; "
    "packaging/pterodactyl/vimp-autoupdate.sh on the node restarts it when there is something new. The "
    "first build needs about 2 GB of RAM; the server itself uses a few MB. Build the image on the node "
    "first: docker build -t ghcr.io/bcortezf/vimp-pterodactyl:latest packaging/pterodactyl",
    "features": None,
    "docker_images": {"VI:MP (Rust + g++)": "ghcr.io/bcortezf/vimp-pterodactyl:latest"},
    "file_denylist": [],
    "startup": "bash start.sh",
    "config": {
        "files": "{}",
        "startup": json.dumps({"done": 'VI:MP server "'}),
        "logs": "{}",
        "stop": "^C",
    },
    "scripts": {
        "installation": {
            "script": INSTALL,
            "container": "ghcr.io/ptero-eggs/installers:debian",
            "entrypoint": "bash",
        }
    },
    "variables": [
        var("Git repository", "The VI:MP repository the server is built from.", "GIT_REPO",
            "https://github.com/bcortezf/VI-MP.git", "required|string|max:256"),
        var("Branch", "The branch followed when Update from is branch (main, develop, feat/...).",
            "GIT_BRANCH", "main", "required|string|max:128"),
        var("Update from", "branch: the newest commit of Branch. stable: the newest stable release (what "
            "players on the stable channel have). beta: the newest release, betas included (the beta channel).",
            "UPDATE_FROM", "branch", "required|in:branch,stable,beta"),
        var("Auto update", "1: every start moves to the newest code (Update from) and rebuilds when it "
            "changed, and vimp-autoupdate on the node restarts the server when there is something new. "
            "0: keep the code as it is (Reinstall still updates).", "AUTO_UPDATE", "1", "required|in:0,1"),
        var("Server name", "The name the server list shows.", "SERVER_NAME", "VI:MP", "required|string|max:64"),
        var("Max players", "Players at once.", "MAX_PLAYERS", "32", "required|integer|between:1,1024"),
        var("Range", "Metres within which players see each other (50 to 1000). Smaller sends less.", "RANGE",
            "300", "required|integer|between:50,1000"),
        var("Tick rate", "Snapshots a second (10 to 30). Clients send 20 a second.", "TICK_HZ", "20",
            "required|integer|between:10,30"),
        var("Password", "Players must give it to join. Empty: open.", "SERVER_PASSWORD", "",
            "nullable|string|max:64"),
        var("Spawn", "Where freeroam players start: x,y,z[,heading]. Empty: the server's default.", "SPAWN", "",
            "nullable|regex:/^-?[0-9.]+,-?[0-9.]+,-?[0-9.]+(,-?[0-9.]+)?$/"),
        var("Extra arguments", "More vimp-server options, as typed after the command.", "EXTRA_ARGS", "",
            "nullable|string|max:256"),
    ],
}

(HERE / "egg-vi-mp.json").write_text(json.dumps(EGG, indent=4, ensure_ascii=False) + "\n", encoding="utf-8",
                                     newline="\n")
print("wrote", HERE / "egg-vi-mp.json")
