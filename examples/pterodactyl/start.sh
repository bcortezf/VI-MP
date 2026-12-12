#!/bin/bash
# VI:MP server under Pterodactyl. The egg's install writes this file beside the server (outside the clone,
# so it stays whatever commit the clone is at); build-egg.py puts it into egg-vi-mp.json.
#
# What the server runs (UPDATE_FROM):
#   branch  the newest commit of GIT_BRANCH (default)
#   stable  the newest stable release tag (vX.Y.Z), what `vimp update` gives players on the stable channel
#   beta    the newest release tag, betas included (vX.Y.Z-beta.N), what the beta channel gives
# With AUTO_UPDATE=1 every start moves the clone there, builds vimp-server when the code changed (cargo
# only rebuilds what changed) and starts it. A failed build, or a repository it cannot reach, starts the
# build already there.
#
#   bash start.sh            update (AUTO_UPDATE=1), build, run
#   bash start.sh --fetch    only move the clone to the target (the egg's install; no build, no run)
#   bash start.sh --target   only print "<ref> <commit>" of the target (vimp-autoupdate on the node)
#
# Everything is inside main(), so bash has read the whole script before anything can replace this file.

# The newest release tag in `git ls-remote --tags` output: "$1" = stable (no pre-releases) or beta (all).
# Prints "<tag> <commit>".
pick_tag() {
    awk -v mode="$1" '
        {
            sha = $1; ref = $2; sub("^refs/tags/", "", ref); peeled = 0
            if (ref ~ /\^\{\}$/) { sub(/\^\{\}$/, "", ref); peeled = 1 }
            if (ref !~ /^v[0-9]+\.[0-9]+\.[0-9]+(-[A-Za-z]+\.[0-9]+)?$/) next
            if (peeled || !(ref in commit)) commit[ref] = sha
        }
        END {
            for (r in commit) {
                v = r; sub(/^v/, "", v); n = split(v, p, /[.-]/); pre = (n > 3)
                if (mode == "stable" && pre) continue
                printf "%06d%06d%06d%d%06d %s %s\n", p[1], p[2], p[3], pre ? 0 : 1, pre ? p[5] : 0, r, commit[r]
            }
        }' | sort | tail -n 1 | cut -d' ' -f2-
}

# "<ref> <commit>" of what the server should run, asked of the remote; empty when it cannot be reached.
target() {
    local mode=${UPDATE_FROM:-branch} branch=${GIT_BRANCH:-main}
    case "$mode" in
        stable | beta) git ls-remote --tags "$GIT_REPO" 2> /dev/null | pick_tag "$mode" ;;
        *) git ls-remote "$GIT_REPO" "refs/heads/$branch" 2> /dev/null | awk -v b="$branch" '{print b, $1; exit}' ;;
    esac
}

main() {
    local root=${VIMP_ROOT:-/home/container}
    local repo_dir=$root/src bin=$root/vimp-server
    git_() { git -c safe.directory='*' -C "$repo_dir" "$@"; }

    if [ "${1:-}" = "--target" ]; then
        target
        return
    fi
    cd "$root" || exit 1

    if [ ! -d "$repo_dir/.git" ]; then
        echo "[vimp] cloning ${GIT_REPO}"
        git clone -q --depth 1 -b "${GIT_BRANCH:-main}" "$GIT_REPO" "$repo_dir" || exit 1
    fi
    if [ "${AUTO_UPDATE:-1}" = "1" ] || [ "${1:-}" = "--fetch" ]; then
        local ref
        ref=$(target | cut -d' ' -f1)
        echo "[vimp] looking for updates (${UPDATE_FROM:-branch}): ${ref:-none found}"
        git_ remote set-url origin "$GIT_REPO"
        if [ -z "$ref" ]; then
            echo "[vimp] cannot reach ${GIT_REPO}, or it has no such branch or release: keeping the code already here"
        elif [ "${UPDATE_FROM:-branch}" = "stable" ] || [ "${UPDATE_FROM:-branch}" = "beta" ]; then
            git_ fetch -q --depth 1 origin "refs/tags/$ref:refs/tags/$ref" && git_ reset -q --hard "$ref^{commit}"
        else
            git_ fetch -q --depth 1 origin "$ref" && git_ reset -q --hard FETCH_HEAD
        fi
    fi
    if [ "${1:-}" = "--fetch" ]; then
        echo "[vimp] code: $(git_ log -1 --format='%h %s')"
        return
    fi

    local want have
    want=$(git_ rev-parse HEAD)
    have=$(cat .vimp-built 2> /dev/null)
    if [ ! -x "$bin" ] || [ "$want" != "$have" ]; then
        echo "[vimp] building vimp-server at ${want:0:7} (the first build takes a few minutes)"
        if (cd "$repo_dir" && CARGO_TARGET_DIR=$root/.target cargo build --release --locked -p vimp-server); then
            cp "$root/.target/release/vimp-server" "$bin.new" && mv -f "$bin.new" "$bin" && echo "$want" > .vimp-built
        elif [ -x "$bin" ]; then
            echo "[vimp] the build failed: starting the previous build ($(cut -c1-7 .vimp-built 2> /dev/null))"
        else
            echo "[vimp] the build failed and there is no earlier build to start"
            exit 1
        fi
    fi
    echo "[vimp] code: $(git -c safe.directory='*' -C "$repo_dir" log -1 --format='%h %s' "$(cat .vimp-built)" 2> /dev/null)"

    local args=(--bind "0.0.0.0:${SERVER_PORT}" --name "${SERVER_NAME:-VI:MP}" --max "${MAX_PLAYERS:-32}"
        --range "${RANGE:-300}" --hz "${TICK_HZ:-20}")
    [ -n "${SERVER_PASSWORD:-}" ] && args+=(--password "$SERVER_PASSWORD")
    [ -n "${SPAWN:-}" ] && args+=(--spawn "$SPAWN")
    # A FiveM-style server.cfg beside the server (and its resources folder) is used when there is one.
    [ -f server.cfg ] && args+=(--cfg server.cfg)
    # shellcheck disable=SC2086
    exec "$bin" "${args[@]}" ${EXTRA_ARGS:-}
}
main "$@"
