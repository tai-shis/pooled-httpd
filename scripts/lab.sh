#!/usr/bin/env bash
#
# Live demo: runs ./server | ./view in this terminal with ./loadgen in the
# background. When the load generator finishes, the server gets SIGINT, drains,
# and exits, and the view exits on pipe EOF. Ctrl-C stops everything early.
#
# Usage: scripts/lab.sh [<preset> <variant>] [--server "<flags>"] [--loadgen "<flags>"]
#   <preset> <variant>  one variant of an experiment preset, for example
#                       "e3 priority_w1_a0.5". Leave both out for the default
#                       demo: pool of 4, priority queue, w = 0.5, alpha = 0.5,
#                       16 connections, default route weights.
#   <preset> alone      lists that preset's variants.
#   --server, --loadgen extra flags added after the preset's, so they win.
#
# Examples:
#   scripts/lab.sh
#   scripts/lab.sh e3 fifo
#   scripts/lab.sh e5 reject_cap6 --loadgen "--duration 60"
#   scripts/lab.sh --server "--threads 8 --w 1.5" --loadgen "--connections 64"
#
# Environment (optional):
#   PORT      server port (default 8080)
#   DURATION  loadgen run length in seconds, warm-up included (default 30).
#             A --duration in the variant or in --loadgen wins.
#   SERVER_CORE, LOADGEN_CORE
#             pin the server and the load generator with taskset (default: no pinning)
#
# Logs go to a new folder under ${TMPDIR:-/tmp}; the path is printed at the end.

set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)

PORT=${PORT:-8080}
DEMO_DURATION=${DURATION:-30}
LISTEN_TIMEOUT_TENTHS=50

DEFAULT_SERVER_FLAGS="--quiet --model pool --threads 4 --capacity 64 --policy priority --w 0.5 --alpha 0.5"
DEFAULT_LOADGEN_FLAGS="--connections 16"

usage() {
    sed -n '/^# Usage:/,/^# Logs go/p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//' >&2
    exit 2
}

preset_arg=""
variant_arg=""
extra_server=""
extra_loadgen=""

while (($# > 0)); do
    case $1 in
    --server)
        (($# >= 2)) || usage
        extra_server=$2
        shift 2
        ;;
    --loadgen)
        (($# >= 2)) || usage
        extra_loadgen=$2
        shift 2
        ;;
    -h | --help)
        usage
        ;;
    -*)
        echo "lab: unknown option '$1'" >&2
        usage
        ;;
    *)
        if [[ -z $preset_arg ]]; then
            preset_arg=$1
        elif [[ -z $variant_arg ]]; then
            variant_arg=$1
        else
            usage
        fi
        shift
        ;;
    esac
done

# Filled in by the preset through variant(), the same way run.sh reads it.
SERVER_COMMON=""
LOADGEN_COMMON=""
variant_names=()
variant_server_flags=()
variant_loadgen_flags=()
variant_server_wrappers=()

variant() {
    variant_names+=("$1")
    variant_server_flags+=("$2")
    variant_loadgen_flags+=("${3:-}")
    variant_server_wrappers+=("${4:-}")
}

if [[ -z $preset_arg ]]; then
    demo_name="default demo"
    server_text=$DEFAULT_SERVER_FLAGS
    loadgen_text=$DEFAULT_LOADGEN_FLAGS
    wrapper_text=""
else
    if [[ -f $preset_arg ]]; then
        preset_file=$preset_arg
    else
        preset_file="$ROOT/scripts/presets/$preset_arg.sh"
    fi
    [[ -f $preset_file ]] || { echo "lab: no preset at $preset_file" >&2; exit 2; }

    # The preset's DURATION is sized for experiments, not a live demo, so it is
    # read into a local copy and then ignored.
    saved_duration=$DEMO_DURATION
    # shellcheck source=/dev/null
    source "$preset_file"
    DEMO_DURATION=$saved_duration

    if [[ -z $variant_arg ]]; then
        echo "Variants in $(basename "$preset_file" .sh):"
        printf '  %s\n' "${variant_names[@]}"
        exit 0
    fi

    index=-1
    for ((i = 0; i < ${#variant_names[@]}; i++)); do
        if [[ ${variant_names[i]} == "$variant_arg" ]]; then
            index=$i
        fi
    done
    if ((index < 0)); then
        echo "lab: no variant '$variant_arg' in $(basename "$preset_file" .sh)." \
            "Run 'scripts/lab.sh $preset_arg' to list them." >&2
        exit 2
    fi

    demo_name="$(basename "$preset_file" .sh) $variant_arg"
    server_text="$SERVER_COMMON ${variant_server_flags[index]}"
    loadgen_text="$LOADGEN_COMMON ${variant_loadgen_flags[index]}"
    wrapper_text=${variant_server_wrappers[index]}
fi

read -ra server_flags <<<"$server_text $extra_server"
# --duration goes first so a --duration in the variant or --loadgen wins
read -ra loadgen_flags <<<"--duration $DEMO_DURATION $loadgen_text $extra_loadgen"
read -ra server_wrapper <<<"$wrapper_text"

server_pin=()
loadgen_pin=()
[[ -n ${SERVER_CORE:-} ]] && server_pin=(taskset -c "$SERVER_CORE")
[[ -n ${LOADGEN_CORE:-} ]] && loadgen_pin=(taskset -c "$LOADGEN_CORE")

if ss -Hltn "sport = :$PORT" | grep -q .; then
    echo "lab: port $PORT is already in use. Set PORT to a free port." >&2
    exit 1
fi

flock /tmp/pooled-httpd-build.lock make -s -C "$ROOT" all >/dev/null

log_dir=$(mktemp -d "${TMPDIR:-/tmp}/pooled-httpd-lab.XXXXXX")

server_pid=""
loadgen_job=""
cleanup() {
    if [[ -n $loadgen_job ]]; then
        # The load generator is a child of the background subshell, so it is
        # stopped first; stopping only the subshell would leave it running.
        pkill -TERM -P "$loadgen_job" 2>/dev/null
        kill -TERM "$loadgen_job" 2>/dev/null
    fi
    [[ -n $server_pid ]] && kill -INT "$server_pid" 2>/dev/null
    # The view hides the cursor while it draws.
    [[ -t 1 ]] && printf '\033[?25h'
    return 0
}
trap cleanup EXIT
trap 'exit 130' INT TERM

# The server writes snapshots to fd 3, which the view reads below. exec keeps
# the server's pid equal to $!, so it can be sent SIGINT directly.
exec 3< <(exec "${server_wrapper[@]}" "${server_pin[@]}" "$ROOT/server" "${server_flags[@]}" \
    --port "$PORT" --logpath "$log_dir/server.log" 2>"$log_dir/server.err")
server_pid=$!

for ((tries = 0; tries < LISTEN_TIMEOUT_TENTHS; tries++)); do
    ss -Hltn "sport = :$PORT" | grep -q . && break
    sleep 0.1
done
if ! ss -Hltn "sport = :$PORT" | grep -q .; then
    echo "lab: server did not start listening, see $log_dir/server.err" >&2
    exit 1
fi

# Runs the load, then stops the server so the view gets EOF.
(
    "${loadgen_pin[@]}" "$ROOT/loadgen" "${loadgen_flags[@]}" --port "$PORT" \
        --logpath "$log_dir/loadgen.log" --quiet >"$log_dir/loadgen.out" 2>"$log_dir/loadgen.err" ||
        true
    kill -INT "$server_pid" 2>/dev/null || true
) 2>/dev/null &
loadgen_job=$!

"$ROOT/view" <&3 || true
exec 3<&-

# The view handles Ctrl-C itself and exits normally, so bash never sees the
# interrupt. Once the view is gone the demo is over: stop the load generator
# if it is still running (after a normal run it has already finished).
pkill -TERM -P "$loadgen_job" 2>/dev/null || true
wait "$loadgen_job" 2>/dev/null || true
loadgen_job=""
server_exit=0
wait "$server_pid" 2>/dev/null || server_exit=$?
server_pid=""

echo
echo "lab: $demo_name finished (server exit $server_exit)"
echo "  server:  ${server_wrapper[*]:+${server_wrapper[*]} }${server_flags[*]}"
echo "  loadgen: ${loadgen_flags[*]}"
grep -h "^loadgen: " "$log_dir/loadgen.out" | sed 's/^/  /' || true
grep -h "Context Switches" "$log_dir/server.err" | sed 's/^/  server: /' || true
echo "  logs:    $log_dir"
