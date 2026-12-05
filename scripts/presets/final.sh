# Final: the configuration we settled on, and the default for scripts/lab.sh.
# Pool of 16 workers with the priority queue at w = 0.5, alpha = 0.5, and a
# load that calls every route.
#
# 64 connections against 16 workers keeps requests waiting in the queue, so
# the priority policy has something to reorder. With 16 connections or fewer,
# every request would go straight to an idle worker.

DURATION=10

SERVER_COMMON="--quiet --model pool --threads 16 --capacity 64"
LOADGEN_COMMON="--connections 64 --weights fast=50,slow=20,bimodal=30,api=30,db=30"

variant default "--policy priority --w 0.5 --alpha 0.5"
