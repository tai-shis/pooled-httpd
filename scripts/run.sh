#!/usr/bin/env bash
#
# Runs every variant in an experiment preset, repeats each one, then writes
# CSV summaries from the request logs.
#
# Usage: scripts/run.sh <preset> [repeats]
#   preset   a file in scripts/presets/ without .sh (e1), or a path to one
#   repeats  runs per variant, 1 to 5 (default 3)
#
# Environment (optional):
#   PORT      server port (default 8080)
#   SEED      seed for the server and loadgen, the same in every run (default 1)
#   DURATION  loadgen run length in seconds, warm-up included (default 20).
#             A preset can set its own DURATION, which wins over this one,
#             and a variant can pass --duration in its loadgen flags, which
#             wins over both.
#   SERVER_CORE, LOADGEN_CORE
#             cores for taskset on a multi-core machine (default 0 and 1).
#             To run two experiments at the same time, give each its own
#             PORT and its own two cores.
#
# Output: results/<preset>-<timestamp>/
#   <variant>/run<N>/  loadgen.log, loadgen.out, loadgen.err, snapshots.txt,
#                      server.err, run.env
#   runs.csv           one row per run
#   summary.csv        one row per variant, averaged over its runs
#   <preset>.png       graphs from summary.csv (e1 to e5 only), also copied to
#                      docs/figures/

set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)

PORT=${PORT:-8080}
SEED=${SEED:-1}
DURATION=${DURATION:-20}
SERVER_CORE=${SERVER_CORE:-0}
LOADGEN_CORE=${LOADGEN_CORE:-1}
MAX_REPEATS=5
STOP_TIMEOUT_TENTHS=150 # 15 s for the server to exit after SIGINT
LISTEN_TIMEOUT_TENTHS=50

usage() {
    echo "usage: $0 <preset> [repeats 1-$MAX_REPEATS]" >&2
    exit 2
}

[[ $# -ge 1 && $# -le 2 ]] || usage

preset_arg=$1
repeats=${2:-3}

if [[ -f $preset_arg ]]; then
    preset_file=$preset_arg
else
    preset_file="$ROOT/scripts/presets/$preset_arg.sh"
fi
[[ -f $preset_file ]] || { echo "run: no preset at $preset_file" >&2; exit 2; }
[[ $repeats =~ ^[1-9]$ ]] && ((repeats <= MAX_REPEATS)) || usage

# Filled in by the preset through variant().
SERVER_COMMON=""
LOADGEN_COMMON=""
variant_names=()
variant_server_flags=()
variant_loadgen_flags=()
variant_server_wrappers=()

# variant <name> <server flags> [loadgen flags] [server wrapper]
# server wrapper: a command put in front of the server, for example
# "systemd-run --user --scope -q -p TasksMax=200" to cap its thread count.
# It must exec the server in place so the server keeps the same pid.
variant() {
    [[ $1 =~ ^[A-Za-z0-9_.-]+$ ]] || { echo "run: bad variant name '$1'" >&2; exit 2; }
    variant_names+=("$1")
    variant_server_flags+=("$2")
    variant_loadgen_flags+=("${3:-}")
    variant_server_wrappers+=("${4:-}")
}

# shellcheck source=/dev/null
source "$preset_file"
((${#variant_names[@]} > 0)) || { echo "run: preset defines no variants" >&2; exit 2; }

preset_name=$(basename "$preset_file" .sh)
results_dir="$ROOT/results/$preset_name-$(date +%Y%m%d-%H%M%S)"

# The lock stops two runners from building at the same time.
flock /tmp/pooled-httpd-build.lock make -s -C "$ROOT" all >/dev/null

# Pin server and loadgen to separate cores when there is more than one.
if (($(nproc) > 1)); then
    server_pin=(taskset -c "$SERVER_CORE")
    loadgen_pin=(taskset -c "$LOADGEN_CORE")
    pinned=1
else
    server_pin=()
    loadgen_pin=()
    pinned=0
fi

# Large connection counts need one fd per socket.
ulimit -n "$(ulimit -Hn)"

port_in_use() {
    ss -Hltn "sport = :$PORT" | grep -q .
}

wait_for_listen() {
    local tries
    for ((tries = 0; tries < LISTEN_TIMEOUT_TENTHS; tries++)); do
        port_in_use && return 0
        sleep 0.1
    done
    return 1
}

# Keeps the highest thread count seen for a pid, until the pid exits.
sample_peak_threads() {
    local pid=$1 out=$2 peak=0 now
    while now=$(awk '/^Threads:/ {print $2}' "/proc/$pid/status" 2>/dev/null) && [[ -n $now ]]; do
        ((now > peak)) && peak=$now
        echo "$peak" >"$out"
        sleep 0.2
    done
}

# Prints the run length for a variant: its own --duration from the loadgen
# flags if it has one, otherwise DURATION.
variant_duration() {
    local flags previous="" flag
    read -ra flags <<<"$LOADGEN_COMMON ${variant_loadgen_flags[$1]}"
    local duration=$DURATION
    for flag in "${flags[@]}"; do
        if [[ $previous == --duration ]]; then
            duration=$flag
        elif [[ $flag == --duration=* ]]; then
            duration=${flag#--duration=}
        fi
        previous=$flag
    done
    echo "$duration"
}

run_once() {
    local index=$1 repeat=$2
    local name=${variant_names[index]}
    local run_dir="$results_dir/$name/run$repeat"
    mkdir -p "$run_dir"

    local server_flags loadgen_flags server_wrapper
    read -ra server_flags <<<"$SERVER_COMMON ${variant_server_flags[index]}"
    read -ra loadgen_flags <<<"$LOADGEN_COMMON ${variant_loadgen_flags[index]}"
    read -ra server_wrapper <<<"${variant_server_wrappers[index]}"
    local duration
    duration=$(variant_duration "$index")

    if port_in_use; then
        echo "run: port $PORT is already in use" >&2
        exit 1
    fi

    "${server_wrapper[@]}" "${server_pin[@]}" "$ROOT/server" "${server_flags[@]}" \
        --port "$PORT" --seed "$SEED" --logpath "$run_dir/server.log" \
        >"$run_dir/snapshots.txt" 2>"$run_dir/server.err" &
    local server_pid=$!

    if ! wait_for_listen; then
        echo "run: server did not start listening, see $run_dir/server.err" >&2
        kill -KILL "$server_pid" 2>/dev/null || true
        exit 1
    fi

    echo 0 >"$run_dir/peak_threads"
    sample_peak_threads "$server_pid" "$run_dir/peak_threads" &
    local sampler_pid=$!

    local loadgen_exit=0
    # --duration goes first so a --duration in the variant's flags wins
    "${loadgen_pin[@]}" "$ROOT/loadgen" --duration "$duration" "${loadgen_flags[@]}" \
        --port "$PORT" --seed "$SEED" --logpath "$run_dir/loadgen.log" --quiet \
        >"$run_dir/loadgen.out" 2>"$run_dir/loadgen.err" || loadgen_exit=$?

    local peak_rss_kb
    peak_rss_kb=$(awk '/^VmHWM:/ {print $2}' "/proc/$server_pid/status" 2>/dev/null || echo "")

    kill -INT "$server_pid" 2>/dev/null || true
    local stopped_by=sigint tries
    for ((tries = 0; tries < STOP_TIMEOUT_TENTHS; tries++)); do
        kill -0 "$server_pid" 2>/dev/null || break
        sleep 0.1
    done
    if kill -0 "$server_pid" 2>/dev/null; then
        kill -KILL "$server_pid" 2>/dev/null || true
        stopped_by=sigkill
    fi
    local server_exit=0
    wait "$server_pid" || server_exit=$?
    wait "$sampler_pid" 2>/dev/null || true

    {
        echo "variant=$name"
        echo "repeat=$repeat"
        echo "server_flags=${server_flags[*]}"
        echo "loadgen_flags=${loadgen_flags[*]}"
        echo "server_wrapper=${server_wrapper[*]}"
        echo "seed=$SEED"
        echo "duration_s=$duration"
        echo "pinned=$pinned"
        echo "server_core=$SERVER_CORE"
        echo "loadgen_core=$LOADGEN_CORE"
        echo "loadgen_exit=$loadgen_exit"
        echo "server_exit=$server_exit"
        echo "stopped_by=$stopped_by"
        echo "peak_threads=$(cat "$run_dir/peak_threads")"
        echo "peak_rss_kb=$peak_rss_kb"
    } >"$run_dir/run.env"
    rm -f "$run_dir/peak_threads"

    echo "  $name run $repeat: loadgen exit $loadgen_exit, server exit $server_exit ($stopped_by)"
}

mkdir -p "$results_dir"
printf '%s\n' "${variant_names[@]}" >"$results_dir/variants.txt"

total=$((${#variant_names[@]} * repeats))
total_s=0
for ((index = 0; index < ${#variant_names[@]}; index++)); do
    total_s=$((total_s + $(variant_duration "$index") * repeats))
done
echo "run: $preset_name, ${#variant_names[@]} variants x $repeats repeats = $total runs," \
    "about $(((total_s + 59) / 60)) min of load, pinned=$pinned"
echo "run: writing to $results_dir"

for ((index = 0; index < ${#variant_names[@]}; index++)); do
    for ((repeat = 1; repeat <= repeats; repeat++)); do
        run_once "$index" "$repeat"
    done
done

# shellcheck source=python_env.sh
source "$ROOT/scripts/python_env.sh"
cd "$ROOT/scripts"
"${summarize_python[@]}" summarize.py "$results_dir"
if ((${#plot_python[@]} > 0)); then
    "${plot_python[@]}" plot.py "$results_dir"
fi
