# E5: full-queue behaviour, queue capacity and block vs. reject.
# Measures latency and 503 rate. With 2 threads and C = 16, capacity 14 is
# the first size where the queue never overflows (2 + 14 = 16), so the sweep
# runs from always full up to never full.

DURATION=10

SERVER_COMMON="--quiet --model pool --threads 2"
LOADGEN_COMMON="--connections 16"

for capacity in 2 6 10 14; do
    variant "block_cap$capacity" "--capacity $capacity --full block"
    variant "reject_cap$capacity" "--capacity $capacity --full reject"
done
