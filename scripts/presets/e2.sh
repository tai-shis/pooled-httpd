# E2: pool size vs. cores, CPU-heavy vs. sleep-heavy mixes.
# Measures throughput, service minus CPU time, and involuntary context switches
# (from the server's getrusage() print at shutdown). C (256) stays above the
# largest pool so every worker has work. The sweep goes to 128 threads so
# context-switch overhead on one core has room to show.

DURATION=15

SERVER_COMMON="--quiet --model pool --capacity 256"
LOADGEN_COMMON="--connections 256 --receive 60000"

for threads in 1 2 4 8 16 32 64 128; do
    variant "cpu_t$threads" "--threads $threads" "--weights fast=50,slow=20"
    variant "sleep_t$threads" "--threads $threads" "--weights api=1"
done
