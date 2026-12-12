#!/bin/bash
# vimp-autoupdate: restarts this Wings node's VI:MP servers when what they follow (the egg's Update from:
# a branch, the newest stable release or the newest beta) has a commit they do not run yet. The restart
# is the update: the egg's start.sh fetches and builds at every start.
#
# For every server of the VI:MP egg on this node with Auto update = 1, running, whose built commit
# (.vimp-built) differs from the target: with players on it, it says so in the chat and waits
# VIMP_WARN_SECS; then it restarts the server through Wings. A target whose restart did not end in that
# commit (a failed build) is not tried again until there is a newer one.
#
# Runs as root from vimp-autoupdate.timer (install-autoupdate.sh). It never runs the servers' own files:
# the target comes from its own copy of start.sh. Settings in /etc/default/vimp-autoupdate.
set -u

EGG_NAME=${VIMP_EGG_NAME:-VI:MP}
PANEL_DB=${VIMP_PANEL_DB:-panel}
WARN_SECS=${VIMP_WARN_SECS:-120}
SAY_SOON=${VIMP_SAY_SOON:-[VI:MP] The server updates to %s in %d seconds.}
SAY_NOW=${VIMP_SAY_NOW:-[VI:MP] The server is updating now: join again in a minute.}
WINGS_CONFIG=${VIMP_WINGS_CONFIG:-/etc/pterodactyl/config.yml}
START_SH=${VIMP_START_SH:-/usr/local/lib/vimp-autoupdate/start.sh}
STATE=${VIMP_STATE_DIR:-/var/lib/vimp-autoupdate}
DRY_RUN=${VIMP_DRY_RUN:-0}

mkdir -p "$STATE"

# Wings: its token, API address and data folder, from its own config.
yaml_top() { awk -v k="$1" '$0 ~ "^"k":" {sub("^"k":[ ]*", ""); gsub(/"/, ""); print; exit}' "$WINGS_CONFIG"; }
yaml_in() { awk -v s="$1" -v k="$2" '$0 ~ "^"s":" {in_s = 1; next} /^[^ ]/ {in_s = 0} in_s && $1 == k":" {print $2; exit}' "$WINGS_CONFIG"; }
TOKEN=$(yaml_top token)
NODE_UUID=$(yaml_top uuid)
PORT=$(yaml_in api port)
DATA=$(yaml_in system data)
if awk '/^api:/{a=1} a && /^  ssl:/{s=1} a && s && /enabled:/{print $2; exit}' "$WINGS_CONFIG" | grep -q true; then
    BASE="https://127.0.0.1:${PORT:-8080}"
else
    BASE="http://127.0.0.1:${PORT:-8080}"
fi
# -k: Wings' certificate names the node's public name, and this is the loopback.
wings() { curl -s -k -m 10 -H "Authorization: Bearer $TOKEN" -H "Accept: application/json" -H "Content-Type: application/json" "$@"; }
say() { wings -X POST "$BASE/api/servers/$1/commands" -d "$(python3 -c 'import json,sys; print(json.dumps({"commands": ["say " + sys.argv[1]]}))' "$2")" > /dev/null; }

# One row per server and egg variable: uuid, ip, port, variable, value (the server's, else the egg's default).
rows=$(mysql -N -B "$PANEL_DB" -e "
    SELECT s.uuid, a.ip, a.port, ev.env_variable, COALESCE(sv.variable_value, ev.default_value, '')
    FROM servers s
    JOIN eggs e ON e.id = s.egg_id
    JOIN nodes n ON n.id = s.node_id
    JOIN allocations a ON a.id = s.allocation_id
    JOIN egg_variables ev ON ev.egg_id = e.id
    LEFT JOIN server_variables sv ON sv.server_id = s.id AND sv.variable_id = ev.id
    WHERE e.name = '${EGG_NAME//\'/}' AND n.uuid = '${NODE_UUID//\'/}' AND s.status IS NULL
    ORDER BY s.id")
declare -A var=() addr=()
order=()
while IFS=$'\t' read -r uuid ip port name value; do
    [ -n "$uuid" ] || continue
    [ -n "${addr[$uuid]:-}" ] || { addr[$uuid]="$ip $port"; order+=("$uuid"); }
    var["$uuid/$name"]=$value
done <<< "$rows"

for uuid in "${order[@]}"; do
    read -r ip port <<< "${addr[$uuid]}"
    unset v
    declare -A v=()
    for name in GIT_REPO GIT_BRANCH UPDATE_FROM AUTO_UPDATE; do v[$name]=${var["$uuid/$name"]:-}; done
    tag="server ${uuid:0:8} (:$port)"

    [ "${v[AUTO_UPDATE]:-1}" = "1" ] || continue
    target=$(env -i PATH="$PATH" HOME=/root GIT_REPO="${v[GIT_REPO]:-}" GIT_BRANCH="${v[GIT_BRANCH]:-main}" \
        UPDATE_FROM="${v[UPDATE_FROM]:-branch}" bash "$START_SH" --target)
    ref=${target%% *}
    want=${target##* }
    if ! [[ "$want" =~ ^[0-9a-f]{40}$ ]]; then
        echo "$tag: cannot read ${v[UPDATE_FROM]:-branch} from ${v[GIT_REPO]:-?}; skipped"
        continue
    fi
    have=$(head -c 64 "$DATA/$uuid/.vimp-built" 2> /dev/null | tr -cd '0-9a-f')
    [ "$want" = "$have" ] && continue
    if [ "$(cat "$STATE/$uuid" 2> /dev/null)" = "$want" ]; then
        if [ -n "$(find "$STATE/$uuid" -mmin -10 2> /dev/null)" ]; then
            echo "$tag: restarted for $ref (${want:0:7}) less than 10 minutes ago; still building?"
            continue
        fi
        echo "$tag: $ref (${want:0:7}) did not start last time (failed build?); waiting for a newer one"
        continue
    fi
    state=$(wings "$BASE/api/servers/$uuid" | python3 -c 'import json,sys; print(json.load(sys.stdin).get("state", ""))' 2> /dev/null)
    if [ "$state" != "running" ]; then
        echo "$tag: $ref (${want:0:7}) is new, but the server is ${state:-unknown}: it updates at its next start"
        continue
    fi

    [ "$ip" = "0.0.0.0" ] && ip=127.0.0.1
    players=$(curl -s -m 5 "http://$ip:$port/players.json" | python3 -c 'import json,sys; print(len(json.load(sys.stdin)))' 2> /dev/null)
    echo "$tag: ${have:0:7} -> $ref (${want:0:7}), ${players:-?} player(s)"
    [ "$DRY_RUN" = "1" ] && continue
    if [ "${players:-0}" != "0" ] && [ "$WARN_SECS" -gt 0 ]; then
        # shellcheck disable=SC2059
        say "$uuid" "$(printf "$SAY_SOON" "$ref" "$WARN_SECS")"
        if [ "$WARN_SECS" -gt 30 ]; then
            sleep $((WARN_SECS - 30))
            # shellcheck disable=SC2059
            say "$uuid" "$(printf "$SAY_SOON" "$ref" 30)"
            sleep 30
        else
            sleep "$WARN_SECS"
        fi
        say "$uuid" "$SAY_NOW"
        sleep 2
    fi
    echo "$want" > "$STATE/$uuid"
    wings -X POST "$BASE/api/servers/$uuid/power" -d '{"action":"restart"}' > /dev/null
    echo "$tag: restarted to update to $ref"
done
