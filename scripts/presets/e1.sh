# E1: thread-per-request vs. pool, varying C.
# Measures throughput, latency, peak threads, peak memory, and failures.
# run.sh raises ulimit -n to the hard limit before every run.
#
# Two mixes: the default mix (includes /api, which sleeps) and a CPU-only mix
# (fast, slow). The CPU-only mix shows whether tpr's lead comes from the
# sleeping route.
#
# Runs last 10 s. At C = 256 and above each connection finishes only a few
# requests per run, so those variants run for 20 s.
#
# --receive 60000 keeps loadgen from giving up on slow requests at high C. With
# the 5 s default, the pool kept serving requests whose clients had already
# timed out, so high-C results measured the timeout, not the thread model.

DURATION=10

SERVER_COMMON="--quiet --threads 16 --capacity 64"
LOADGEN_COMMON="--receive 60000"

duration_for() {
    if (($1 >= 256)); then
        echo "--duration 20"
    fi
}

for connections in 8 64 256 1024; do
    extra=$(duration_for "$connections")
    variant "pool_c$connections" "--model pool" "--connections $connections $extra"
    variant "tpr_c$connections" "--model tpr" "--connections $connections $extra"
done

for connections in 8 64 256 1024; do
    extra=$(duration_for "$connections")
    variant "cpu_pool_c$connections" "--model pool" \
        "--connections $connections --weights fast=50,slow=20 $extra"
    variant "cpu_tpr_c$connections" "--model tpr" \
        "--connections $connections --weights fast=50,slow=20 $extra"
done

# tpr with its threads capped at 200 by a cgroup (systemd TasksMax), C = 1024.
# Past the cap, pthread_create fails with EAGAIN and the server answers 503, so
# rate_503 shows tpr failing at a C the load generator can reach.
# --receive 60000 stops loadgen from timing out first, so the failures come
# from the cap and not from client timeouts.
variant "cpu_tpr_c1024_cap200" "--model tpr" \
    "--connections 1024 --weights fast=50,slow=20 --receive 60000 --duration 20" \
    "systemd-run --user --scope -q -p TasksMax=200"
