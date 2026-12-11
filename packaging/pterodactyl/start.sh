#!/bin/bash
# VI:MP server under Pterodactyl (the egg's startup command runs this file from the server's clone).
# With AUTO_UPDATE=1 it brings the clone to the newest commit of GIT_BRANCH, builds vimp-server when the
# code changed (cargo only rebuilds what changed), then starts it. A failed build or an unreachable
# repository starts the build already there.
#
# Everything is inside main(), so bash has read the whole script before `git reset` can replace this file.
main() {
    cd /home/container || exit 1
    local repo_dir=src bin=./vimp-server branch=${GIT_BRANCH:-main}
    git_() { git -c safe.directory='*' -C "$repo_dir" "$@"; }

    if [ ! -d "$repo_dir/.git" ]; then
        echo "[vimp] cloning ${GIT_REPO} (${branch})"
        git clone --depth 1 -b "$branch" "$GIT_REPO" "$repo_dir" || exit 1
    fi
    if [ "${AUTO_UPDATE:-1}" = "1" ]; then
        echo "[vimp] looking for updates on ${branch}"
        git_ remote set-url origin "$GIT_REPO"
        if git_ fetch -q --depth 1 origin "$branch"; then
            git_ reset -q --hard FETCH_HEAD
        else
            echo "[vimp] cannot reach ${GIT_REPO} (${branch}): keeping the code already here"
        fi
    fi

    local want have
    want=$(git_ rev-parse HEAD)
    have=$(cat .vimp-built 2>/dev/null)
    if [ ! -x "$bin" ] || [ "$want" != "$have" ]; then
        echo "[vimp] building vimp-server at ${want:0:7} (the first build takes a few minutes)"
        if (cd "$repo_dir" && CARGO_TARGET_DIR=/home/container/.target cargo build --release --locked -p vimp-server); then
            cp .target/release/vimp-server "$bin.new" && mv -f "$bin.new" "$bin" && echo "$want" > .vimp-built
        elif [ -x "$bin" ]; then
            echo "[vimp] the build failed: starting the previous build ($(cut -c1-7 .vimp-built 2>/dev/null))"
        else
            echo "[vimp] the build failed and there is no earlier build to start"
            exit 1
        fi
    fi
    echo "[vimp] code: $(git_ log -1 --format='%h %s')"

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
