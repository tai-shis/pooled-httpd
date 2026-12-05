# E3: queue policy, FIFO vs. priority, with w and alpha sweeps.
# Measures per-route queue wait (wait_ms_fast, wait_ms_slow, wait_ms_bimodal).
# The w and alpha values below are placeholders until SCH-81 decides them.

DURATION=10

SERVER_COMMON="--quiet --model pool --threads 4 --capacity 64"
LOADGEN_COMMON="--connections 16 --weights fast=50,slow=20,bimodal=30"

variant fifo "--policy fifo"

for w in 0 0.5 1 1.5; do
    variant "priority_w${w}_a0.5" "--policy priority --w $w --alpha 0.5"
done

for alpha in 0.2 0.8; do
    variant "priority_w1_a$alpha" "--policy priority --w 1 --alpha $alpha"
done
