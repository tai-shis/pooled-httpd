# How to build
**In the top level directory of the project:**\
`make all` will build all executables and tests\
`make test` will build and run all necessary files, executables, and run every test that is built.

# Server Configuration Flags

Usage:

```
./server [--flag value | --flag=value] ...
```

Every flag is optional. Anything you leave out keeps its default, and the full active config is printed to stderr at startup, so each run records what it tested.

## Flag reference

| Flag | Takes | Valid values | Default | Error if invalid |
|---|---|---|---|---|
| `--model` | string | `pool`, `tpr` | `pool` | `INVALID_MODEL_TYPE` (-2) |
| `--policy` | string | `fifo`, `priority` | `fifo` | `INVALID_QUEUE_TYPE` (-3) |
| `--full` | string | `block`, `reject` | `block` | `INVALID_FULL_POLICY` (-14) |
| `--threads` | integer | 1 to 256 | `4` | `THREAD_NUM_OOB` (-4) |
| `--capacity` | integer | 1 to 256 | `64` | `QUEUE_CAP_OOB` (-5) |
| `--port` | integer | 1024 to 65535 | `8080` | `PORT_RANGE_OOB` (-6) |
| `--alpha` | decimal | 0.0 to 1.0 | `0.5` | `ALPHA_VAL_OOB` (-7) |
| `--w` | decimal | 0.0 to 10.0 | `1.0` | `WEIGHT_VAL_OOB` (-8) |
| `--seed` | integer | 0 to 2147483647 (`INT_MAX`) | `1` | `SEED_VAL_OOB` (-9) |
| `--receive` | integer (ms) | 1 to 60000 | `5000` | `RCV_WAIT_OOB` (-10) |
| `--send` | integer (ms) | 1 to 60000 | `5000` | `SND_WAIT_OOB` (-11) |
| `--logpath` | string | any path up to 4095 characters | `server.log` | `LOGPATH_TOO_LONG` (-12) |
| `--quiet` | none | (a plain on/off switch) | off | n/a |
| `--no-stats` | none | (a plain on/off switch) | stats on | n/a |
| `--connections` | integer | 1-1024 | 8 | `INVALID_CONNECTION_COUNT` | 

All bounds are inclusive: `--port 1024` and `--port 65535` are both accepted, and `--port 1023` and `--port 65536` are not.

`--threads`, `--capacity`, `--policy`, and `--full` only apply to `--model pool`. Thread-per-request has no pool or queue, so it accepts these flags and ignores them.

`--connections` is *only* for `loadgen` startup settings. `loadgen` takes the same command line arugments as the server and should match the arguments used to set up the server *minus* `--connections` flag for reasons just stated. 

## Examples

Defaults (FIFO, pool of 4 workers, queue of 64, block on a full queue, port 8080):

```bash
./server
```

Priority queue with a larger weight on predicted length:

```bash
./server --policy priority --alpha 0.5 --w 1.5
```

FIFO control run for a priority experiment (w = 0 behaves as FIFO):

```bash
./server --policy priority --w 0
```

Thread-per-request baseline on its own port, with no stderr request lines:

```bash
./server --model tpr --port 9090 --quiet
```

Fully specified run for an experiment preset:

```bash
./server --model pool --policy priority --full reject --threads 8 --capacity 128 \
         --alpha 0.3 --w 1 --seed 42 --receive 2000 --send 2000 \
         --logpath e3_priority.log
```
# Load Generator Flags

Usage:

```
./loadgen [--flag value | --flag=value] ...
```

`./loadgen` uses the same flag parser as `./server`. It uses `--port`, `--seed`, `--receive`, `--send`, `--logpath`, and `--quiet` from the table above, and the flags below. Each program accepts the other program's flags and ignores them.

| Flag | Takes | Valid values | Default | Error if invalid |
|---|---|---|---|---|
| `--connections` | integer | 1 to 1024 | `8` | `INVALID_CONNECTION_COUNT` (-15) |
| `--duration` | integer (s) | 6 to 3600 | `20` | `DURATION_OOB` (-17) |
| `--weights` | list | `name=weight` pairs, separated by commas | `fast=50,slow=20,bimodal=30,api=30` | `INVALID_ROUTE_WEIGHTS` (-16) |

`--duration` includes the 5-second warm-up. The load generator does not log requests during warm-up, so the minimum of 6 gives at least 1 measured second.

`--weights` rules:
- Names are the route paths without the slash: `fast`, `slow`, `bimodal`, `api`, `db`.
- Each weight is an integer from 0 to 1000. A route gets requests in proportion to its weight.
- A route that is not in the list gets weight 0.
- Each name can occur one time only. The total of the weights must be more than 0.
- The full value can have a maximum of 255 characters.

## Load generator examples

Defaults (8 connections, 20 seconds, all four main routes):

```bash
./loadgen
```

CPU-heavy mix with 32 connections, for E2:

```bash
./loadgen --connections 32 --weights fast=50,slow=20
```

Sleep-only mix, for E2:

```bash
./loadgen --connections 32 --weights api=1
```

Full run with its own log file:

```bash
./loadgen --port 9090 --connections 16 --duration 30 --seed 42 \
          --weights fast=50,slow=20,bimodal=30 --logpath e3_loadgen.log --quiet
```

# Scripts

Overview on how to run the scripts located in `/scripts`.\
All commands are run from the repository root.

## Quick Start

| Action | Run |
| ------ | --- |
| See the default demo | `scripts/lab.sh` |
| See a demo of one experiment variant | `scripts/lab.sh e3 fifo` |
| List an experiment's variants | `scripts/lab.sh e3` |
| Run every variant of one experiment | `scripts/run.sh e3` |
| Run one experiment with 5 repeats per variant | `scripts/run.sh e3 5` |
| Run all five experiments, E1 to E5 | `scripts/run_all.sh` |
| Rebuild the CSVs and graphs for all existing results | `scripts/plot.sh` |
| Rebuild them for one results folder | `scripts/plot.sh results/e3-20261205-101500` |

| Preset | What it compares | Variants | Run length |
|---|---|---|---|
| `e1` | Thread-per-request vs. pool, varying the number of connections (C). Measures throughput, latency, peak threads, peak memory and failures. | `pool_c<C>`, `tpr_c<C>` for C = 8, 64, 256, 1024. The same set with a CPU-only mix: `cpu_pool_c<C>`, `cpu_tpr_c<C>`. One extra, `cpu_tpr_c1024_cap200`: thread-per-request with its threads capped at 200 by a cgroup. | 10 s, or 20 s when C is 256 or more |
| `e2` | Pool size, CPU-heavy vs. sleep-heavy mixes. Measures throughput, service time minus CPU time and involuntary context switches. | `cpu_t<N>`, `sleep_t<N>` for N = 1, 2, 4, 8, 16, 32, 64, 128 | 15 s |
| `e3` | Queue policy, FIFO vs. priority, with w and alpha sweeps. Measures per-route queue wait. | `fifo`; `priority_w<w>_a0.5` for w = 0, 0.5, 1, 1.5; `priority_w1_a<alpha>` for alpha = 0.2, 0.8 | 10 s |
| `e4` | Queue structure, ring buffer (FIFO) vs. heap (priority). Measures queue lock wait, contended % and throughput. | `ring_buffer`, `heap` | 10 s |
| `e5` | Full-queue behaviour, capacity and block vs. reject. Measures latency and 503 rate. | `block_cap<N>`, `reject_cap<N>` for N = 2, 6, 10, 14 | 10 s |
| `final` | The configuration we settled on: a pool of 16 workers, the priority queue with w = 0.5 and alpha = 0.5, 64 connections, and a mix that calls every route. This is the default for `lab.sh`. | `default` | 10 s |

**Environment variables (all optional):** 
| Variable | Meaning | Default |
|---|---|---|
| `PORT` | Server port | 8080 |
| `DURATION` | Load generator run length in seconds, warm-up included. A `--duration` in the variant or in `--loadgen` wins. The preset's own `DURATION` is ignored here, because it is sized for experiments. | 30 |
| `SERVER_CORE`, `LOADGEN_CORE` | Pin the server and the load generator with `taskset` | no pinning |
