# E4: queue structure, ring buffer (FIFO) vs. heap (priority).
# Measures queue lock wait, contended %, and throughput.

DURATION=10

SERVER_COMMON="--quiet --model pool --threads 4 --capacity 64"
LOADGEN_COMMON="--connections 16"

variant ring_buffer "--policy fifo"
variant heap "--policy priority"
