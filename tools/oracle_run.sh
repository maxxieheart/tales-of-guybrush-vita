#!/bin/sh
# Runs an oracle script on the real PC game and prints the quoted results with a given tag.
#   tools/oracle_run.sh tests/oracle/<script>.txt <TAG> [seconds]
# The game runs in the foreground (run_oracle.cmd returns when it quits); a watchdog stops it
# after <seconds> (default 420), since the real game sometimes hangs at EngineQuit or while
# loading. Any game left running by an earlier run is stopped first.
cd "$(dirname "$0")/.." || exit 1
script=$1; tag=$2; limit=${3:-420}
kill_game() {
    for p in $(tasklist 2>/dev/null | grep -i MonkeyIsland101 | awk '{print $2}'); do
        taskkill //PID "$p" //F >/dev/null 2>&1
    done
}
kill_game
win=$(printf '%s' "$script" | sed 's|/|\\|g')
( sleep "$limit"; for p in $(tasklist 2>/dev/null | grep -i MonkeyIsland101 | awk '{print $2}'); do
      taskkill //PID "$p" //F >/dev/null 2>&1; done ) &
watchdog=$!
cmd //c "tools\\run_oracle.cmd $win 400" >/dev/null 2>&1
kill "$watchdog" 2>/dev/null
kill_game
log=$(ls -t tmp/oracle/tomi_oracle_*.log 2>/dev/null | head -1)
echo "oracle_run: $log" >&2
grep -a -o "\"$tag [^\"%]*\"" "$log" | tr -d '"'
