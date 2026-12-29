#!/bin/sh
set -eu

project=$(CDPATH= cd -P -- "$(/usr/bin/dirname "$0")/.." && pwd)
# Parse the whole launch before waiting. A running character may edit this
# script during a turn. Resuming a partially read script can skip the relaunch.
{
case "$(uname -s)" in
    Linux)
        build="$project/build-linux"
        configure_linux_window() {
            cmake -S "$project" -B "$build" -DCMAKE_BUILD_TYPE=Release -DAGENT_WORLD_BUILD_WINDOW=ON "$@"
        }
        if [ "${1:-}" = --verify ]; then
            configure_linux_window -DBUILD_TESTING=ON
            cmake --build "$build" --parallel 4
            exec ctest --test-dir "$build" --output-on-failure --no-tests=error
        fi
        configure_linux_window
        cmake --build "$build" --target agent-world agent-world-window --parallel 4
        exec "$build/agent-world-window" "$@"
        ;;
    MINGW*|MSYS*)
        exec pwsh -NoProfile -File "$project/script/build_and_run.ps1" "$@"
        ;;
esac
build="$project/build-window"
app="$build/Agent World.app"
binary="$app/Contents/MacOS/Agent World"
mode=${1:-run}

case "$mode" in
    run|--verify|--debug|--logs) ;;
    *) printf 'Usage: %s [--verify|--debug|--logs]\n' "$0" >&2; exit 2 ;;
esac

cmake -S "$project" -B "$build" -DCMAKE_BUILD_TYPE=Release -DAGENT_WORLD_BUILD_WINDOW=ON
cmake --build "$build" --target agent-world-window --parallel
state="$HOME/Library/Application Support/Agent World"

# This diagnostic launches a new viewer with its own output. Leave every
# current viewer and any detached work alone, including during an upgrade.
if [ "$mode" = "--verify" ]; then
    exec python3 "$project/script/verify_desktop.py" "$app"
fi

# Match only this checkout's default viewer. Never signal the separate runner,
# a provider process, or a test window launched with --state-dir.
viewer_pids() {
    /bin/ps -axww -o pid=,command= | /usr/bin/awk -v binary="$binary" '
        {
            pid = $1
            sub(/^[[:space:]]*[0-9]+[[:space:]]+/, "")
            if ($0 == binary) print pid
        }'
}

for pid in $(viewer_pids); do
    # The pre-runner build owns characters.lock itself. Wait through the
    # handoffs between its current provider, queued children and final report.
    if /usr/sbin/lsof -a -p "$pid" -t "$state/characters.lock" >/dev/null 2>&1; then
        printf 'Waiting for the previous viewer to finish any character turns…\n'
        quiet=0
        while kill -0 "$pid" 2>/dev/null; do
            if /usr/bin/pgrep -P "$pid" >/dev/null 2>&1; then
                quiet=0
            elif [ "$quiet" -ge 3 ]; then
                break
            else
                quiet=$((quiet+1))
            fi
            sleep 1
        done
    fi
    if viewer_pids | /usr/bin/grep -Fxq "$pid"; then
        kill "$pid" 2>/dev/null || true
    fi
done

if [ "$mode" = "--debug" ]; then
    exec /usr/bin/lldb -- "$binary"
fi
/usr/bin/open -n "$app"

if [ "$mode" = "--logs" ]; then
    exec /usr/bin/log stream --style compact --predicate 'process == "Agent World"'
fi
exit 0
}
