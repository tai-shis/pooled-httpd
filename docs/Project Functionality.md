# Project Functionality

## Overview

We built a multi-threaded HTTP server in C and used it to compare two designs:

- **Threading model:** a fixed pool of worker threads against one new thread per connection (thread-per-request).
- **Queue policy:** first-in, first-out (FIFO) against a priority queue that serves the shortest predicted job first.

We measure each design on the single-core course VM and link the results to course concepts. High thread counts cost context switches and memory, and a shared queue costs lock waits. The experiments show where these costs appear and where they do not.

The deliverable contains:

- A server with two threading models (pool, thread-per-request) and two queue policies (FIFO, priority).
- Instrumentation compiled into the server. It records queue wait, service time, CPU time, lock wait, and context switches.
- A seeded load generator that measures client-side latency.
- A live view that shows the server's state while it runs.
- Five experiments (E1 to E5), with scripts that run them and plot the results.

## Architecture

The project has three executables. Each runs as a separate process.

| Executable | Role |
|---|---|
| `./server` | Accepts connections, queues them, and runs the matching route on a worker thread |
| `./loadgen` | Sends requests to the server over TCP and records the latency of each one |
| `./view` | Reads the server's snapshot lines from a pipe and draws a text dashboard |

**Data flow:** the load generator connects to the server. The acceptor thread (the producer) accepts each connection and puts it in the bounded queue. A worker thread (a consumer) takes it from the queue, runs the route, and sends the response. Every 100 ms, a stats thread prints a snapshot of the server's state to stdout. `./view` reads these lines through a shell pipe (`./server | ./view`).

**Repository layout:**

- `src/server/`, `src/loadgen/`, `src/view/`: one directory per executable, each with its own Makefile, `include/`, `tests/`, and `bin/`.
- `src/common/`: code that more than one executable uses (configuration, routes, the queue, the snapshot format, time helpers). It builds as `libcommon.a`.
- The top-level Makefile builds `common` first, then each executable. Shared flags are in `config.mk`.
- `scripts/`: the experiment runner (`run.sh`, `run_all.sh`), the presets (`scripts/presets/`), the summary and plot scripts (`summarize.py`, `plot.py`, `plot.sh`, `python_env.sh`), and the live demo (`lab.sh`).
- `third_party/unity/`: the Unity test framework, with its license.
- `docs/`: this document, the other project documents, and the experiment graphs (`docs/figures/`).

The release binaries go to the repository root (`./server`, `./loadgen`, `./view`). Debug and ThreadSanitizer (TSan) builds get a suffix (`./server-debug`, `./server-tsan`), so they never replace the release binaries.

## Server

The server accepts one connection at a time. Each connection carries exactly one request (`Connection: close`). The flags are listed in [Server Configuration](./Server%20Configuration.md).

### Threading models

- **Thread pool:** a fixed number of worker threads (`--threads`) take connections from the bounded queue.
- **Thread-per-request:** the acceptor starts one new detached thread for each connection. The number of threads has no cap. If `pthread_create` fails (for example, at the process's thread limit), the server answers **503 Service Unavailable**.

### Route behaviour

The memo asked us to choose how a route spends its time. We built both kinds of route, because the choice changes the results on a single core:

- **CPU routes** busy-loop. A CPU route needs the CPU for its whole service time. On one core, only one thread runs at a time, so more threads cannot finish CPU work faster. Extra threads only add context switches.
- **Sleep routes** call `nanosleep`, like a request that waits on a disk or a database. A sleeping thread uses no CPU, so another thread can run in that time. More threads can overlap their waits.

The experiments compare the two (see E1 and E2).

### Routes

| Route | Type | Service time | Used in |
|---|---|---|---|
| `/fast` | CPU | ~1 ms, ±10% | E1 to E5 |
| `/slow` | CPU | ~50 ms, ±10% | E1 to E5 |
| `/bimodal` | CPU | 90% ~1 ms, 10% ~100 ms | E1, E3, E4, E5 |
| `/api` | Sleep | ~20 ms, ±10% | E1, E2, E4, E5 |
| `/db` | Sleep | ~10 ms, ±50% | Not used in our experiments |

- **The service times are rough estimates.** We chose them for their ratios (for example, `/slow` is about 50 times `/fast`).
- **CPU routes** loop for the service time multiplied by `ITERATIONS_PER_MS`. This constant is an estimate, so the real time of a CPU route depends on the machine's clock speed. The debug and TSan builds run the loop more slowly, so the experiments use the release build.
- **Sleep routes** retry an interrupted sleep (`EINTR`) with the time that remains.
- **Jitter:** each request gets the route's mean plus a uniform jitter of up to ±`jitter_pct`% of the mean. `/bimodal` picks its long mean (~100 ms) on 10% of requests.
- **Seeds:** each worker has its own `rand_r()` state, seeded from `--seed`. The same seed gives the same sequence, and no random state is shared between threads.
- **Code:** the route table is in `src/common/routes.c`. `get_service_ms()` and `service_route()` are in `src/server/serverlib.c`.

### Queue policies

- **FIFO:** a ring buffer.
- **Priority:** a min-heap ordered by `priority = enqueue_time + w * tau[route]`. The acceptor computes the priority once, at enqueue. The lowest value is served first. This approximates non-preemptive shortest-job-first on predicted service times, so we call it "priority" and not SJF.
- **tau:** a per-route exponential average of the measured service time: `tau_next = alpha * t + (1 - alpha) * tau`. The first sample sets tau. The defaults are alpha = 0.5 and w = 1. tau has its own mutex, separate from the queue's.
- **Aging:** the `enqueue_time` term ages every request, so no separate starvation check is needed. With w = 0, the priority queue behaves like FIFO. A larger w is closer to SJF and ages more slowly.
- **No preemption:** a request runs to completion once a worker takes it.
- **Reading the request:** in priority mode, the acceptor must know the route before it can compute the priority, so it reads the request line itself (bounded by the receive timeout).
- **Queue item:** one struct serves both policies (fd, route, enqueue time, priority). FIFO ignores the priority.

### Queue synchronization

The queue is a bounded buffer with three semaphores: `mutex` (starts at 1), `empty_slots` (starts at the capacity), and `full_slots` (starts at 0). FIFO and priority use the same code.

- A producer waits on `empty_slots`, then on `mutex`. A consumer waits on `full_slots`, then on `mutex`. Reversing this order can deadlock, and we use it as our deadlock example.
- **Full queue:** with `--full block` (the default), the acceptor waits for a free slot. With `--full reject`, the acceptor answers 503 at once.
- **Lock wait:** every acquisition of `mutex` first tries `sem_trywait`. If that fails, the acquisition is "contended", and the server times the wait.

### Signals and shutdown

- **Signals:** at startup, before it creates any other thread, the server blocks SIGINT and SIGTERM. Every later thread inherits this mask. One thread, named `signal`, receives the two signals with `sigwait()`. It then sets an atomic stop flag and writes one byte to a pipe (the "self-pipe"). The server ignores SIGPIPE, so a write to a closed connection returns an error instead of ending the process.
- **Waking the acceptor:** the acceptor waits in `poll()` on the listening socket and on the read end of the self-pipe. The byte from the signal thread wakes it, and it stops accepting.
- **Shutdown order:**
  1. The acceptor closes the listening socket.
  2. **Drain:** the server shuts down the queue and wakes the workers. Workers serve every request that is still in the queue, then exit. A worker that finds the queue empty posts `full_slots` again, so the next worker also wakes. The server joins all workers.
  3. In thread-per-request mode, the server waits until no request thread is still running.
  4. The stats thread prints one last snapshot block, so the final totals include the drained requests. Then it exits.
  5. The server frees its memory, stops the signal thread, and prints the voluntary and involuntary context switch counts from `getrusage()` to stderr.

### Robustness

- **HTTP parsing:** the server reads until it receives `\r\n\r\n`, across split reads, and parses only the request line. It answers 400 for a malformed request, 404 for an unknown route, 405 for a wrong method, and 408 for a client that sends nothing before the receive timeout.
- **Socket timeouts:** `SO_RCVTIMEO` and `SO_SNDTIMEO`, so a silent client cannot hold a worker forever.
- **System call errors:** retry on `EINTR`, loop on short reads and writes, back off for 100 ms on `EMFILE` and `ENFILE`, and close the connection on `EPIPE`.

## Instrumentation and output

The instrumentation is compiled into the server. It times every request with `CLOCK_MONOTONIC` and keeps totals overall and per route.

| Interval | From and to | What it shows |
|---|---|---|
| Queue wait | enqueue to dequeue | FIFO against priority, convoy effect, starvation |
| Service time | dequeue to done | Feeds tau. Shows CPU contention |
| Server residence | accept to done | Total time the server holds a request (client latency comes from the load generator) |
| Lock wait | before lock to acquired | Contention on the queue mutex |

- **CPU time:** the server also records each request's CPU time (`CLOCK_THREAD_CPUTIME_ID`). Service time minus CPU time is the time the worker spent off the CPU.
- **Context switches:** `getrusage()` at shutdown gives the voluntary and involuntary counts for the whole process.
- **Shared totals:** one stats struct under a mutex, used by both models. Each thread updates it once per request.
- **Worker states:** each worker writes its own state (Running, Idle, Blocked, Lock). The stats thread reads them.
- **Stats thread:** every 100 ms, it copies the totals and prints one snapshot block.
- **Overhead check:** `--no-stats` turns the instrumentation off. The stats struct is then never created, and every stats call does nothing.
- **Output streams:** stdout is line-buffered. It carries one `config` line at startup, then one block per snapshot: a `snap` line (totals), one `worker` line per worker, one `route` line per route, and `end`. Counters and `_ns` fields are running sums, so a reader takes the difference between two blocks. stderr carries errors and the context switch counts at shutdown.
- **Headless:** the server never draws anything itself. The benchmarks run the same binary with no reader. If a reader stops reading the pipe, only the stats thread blocks.

## Load generator

`./loadgen` is a seeded, closed-loop client. It opens C concurrent connections (`--connections`). Each connection sends its next request when the previous one completes, so C sets the load (not an arrival rate).

- **Flags:** C (`--connections`), run length (`--duration`, default 20 s), seed (`--seed`), route weights (`--weights`, for example `fast=50,slow=20`), and the receive timeout (`--receive`, default 5,000 ms). The full list is in [Server Configuration](./Server%20Configuration.md).
- **Warm-up:** the first 5 seconds of every run are not counted. This is for our tau values to "spin up" from their intial values (0).
- **Request log:** one line per request (route, latency, status). Each worker thread writes its own lines to the shared log file.
- **Failures:** a request whose connect, send, or receive fails or times out counts as a failure. The connection then pauses for 20 ms.
- **Full queue:** a closed loop never puts more than C requests in the server. To fill the queue, C must be larger than the number of workers plus the queue capacity.

## Live view and lab script
p
`./server [flags] | ./view` connects the two through a shell pipe. The view parses the snapshot lines and redraws a text dashboard:

- **Workers:** one cell per worker (Running, Idle, Blocked, Lock) in pool mode, or the live thread count in thread-per-request mode.
- **Queue:** occupancy against capacity, and the policy.
- **Per-route table:** current tau, average service time, average queue wait, and request count.
- **Totals:** requests per second, lock wait %, contended and uncontended acquisitions, and the 503 count.

`scripts/lab.sh` runs the live demo. It starts `./server | ./view` in the terminal and `./loadgen` in the background. It takes one variant of an experiment preset (for example `scripts/lab.sh e3 fifo`). With no preset, it runs the `final` preset, our default demo configuration: a pool of 16 workers, the priority queue at w = 0.5 and alpha = 0.5, 64 connections, and a mix that calls every route. `--server` and `--loadgen` add flags on top of the preset. When the load generator finishes, the script sends SIGINT to the server. The server drains and exits, and the view exits at the end of the pipe. Ctrl-C stops all three early.

## Experiments

### Setup

- **Machine:** the single-core course VM. All results below come from it.
- **Single core:** only one thread runs at a time, so more threads cannot give a parallel speedup. By Amdahl's Law, the speedup from N threads depends on the part of the work that can run in parallel. On one core, CPU work has no part that runs in parallel, so more threads only add context switches. Sleep routes are the exception: a sleeping thread lets another thread use the CPU.
- **Runs:** every run uses seed 1. Each variant runs 3 times. The first 5 seconds of each run are warm-up.
- **Runner:** `scripts/run.sh <preset> [repeats]` runs every variant of a preset. For each run, it starts the server, runs the load generator, and sends SIGINT to the server. If the server does not exit within 15 seconds, the runner sends SIGKILL and records it. On a machine with more than one core, the runner pins the server to core 0 and the load generator to core 1 with `taskset`. On the VM, this does not apply. Before each run, the runner raises `ulimit -n` to the hard limit, so threads run out before file descriptors do. `scripts/run_all.sh` runs E1 to E5 in order.
- **Summary:** `scripts/summarize.py` writes `runs.csv` (one row per run) and `summary.csv` (one row per variant, averaged over its runs) to `results/<preset>-<timestamp>/`. `scripts/plot.py` draws the graphs. `scripts/python_env.sh` uses `uv` if it is installed, or else `python3`. Without matplotlib, the scripts skip the graphs and still write the CSVs. `scripts/plot.sh` rebuilds the CSVs and graphs from existing results without running the experiments again.
- **Where each value comes from:**
  - **Load generator's request log** (after warm-up): throughput (all responses, and 200 responses only), mean and p95 latency, 503 rate, and failures.
  - **Server's last snapshot block** (includes warm-up): mean queue wait and service time, overall and per route, service time minus CPU time, contended %, and the rejected count.
  - **Snapshots after warm-up:** mean lock wait %.
  - **Server's stderr at shutdown** (includes warm-up): voluntary and involuntary context switches.
  - **Runner:** the server's peak thread count, peak memory, and how it stopped.

### Results at a glance

| Experiment | Expected | Result |
|---|---|---|
| E1: pool against thread-per-request | Similar at low C. Thread-per-request degrades, then fails at high C | **Partly matched.** Similar at low C. Thread-per-request degraded in tail latency, memory, and failed requests, but not in throughput, and it never failed with 503 |
| E2: pool size against cores | CPU-heavy throughput peaks near the core count, then falls. Sleep-heavy throughput rises with threads | **Mostly matched.** CPU-heavy peaked at 1 worker (one core) but did not fall. Sleep-heavy rose with every doubling |
| E3: queue policy | Priority lowers `/fast` wait and raises `/slow` wait, more so as w grows | **Matched** |
| E4: queue structure | The heap raises lock wait | **Did not match.** Lock wait was 0% for both |
| E5: full-queue behaviour | A larger queue gives fewer 503s and higher latency. Reject bounds latency | **Partly matched.** Reject bounded latency, and the latency of 200 responses rose with capacity. 503s dropped only at the largest capacity, and block latency did not change |

### E1: thread pool against thread-per-request

![E1](./figures/e1.png)

- **Setup:** C = 8, 64, 256, and 1,024. The pool has 16 workers and a queue capacity of 64. Two mixes: the default mix (includes `/api`, which sleeps) and a CPU-only mix (`fast=50,slow=20`). Runs last 10 s, or 20 s for C = 256 and above. The load generator's receive timeout is 60 s (`--receive 60000`), so at high C it waits for slow requests instead of giving up.
- **Measured:** throughput, latency, peak thread count, peak memory, and failures.
- **Expected:** the two models perform about the same at low C. Thread-per-request degrades as C grows, then fails (`EAGAIN`, 503) when C is large.
- **Observed:**
  - Throughput stayed flat for both models at every C: about 200 to 225 requests/s with the default mix, and about 135 to 170 requests/s with the CPU-only mix. The two models were within about 10% of each other.
  - Mean latency was close between the models. The 95th percentile (p95) was not. At C = 64, p95 was 640 ms for the pool and 1,397 ms for thread-per-request. At C = 256, it was 1,411 ms and 4,138 ms.
  - At C = 1,024, the pool's p95 (9,995 ms) was higher than thread-per-request's (4,423 ms). Thread-per-request had about 1,162 failed requests per run, and the pool had about 53.
  - Thread-per-request's peak thread count followed C (11, 66, 256, and 261 to 338 threads). The pool stayed at 18. Thread-per-request's peak memory reached about 4 to 4.7 MB, and the pool's stayed at about 1.2 MB.
  - Thread-per-request never answered 503.
- **Compared with expected:**
  - About the same at low C: **matched.** At C = 8, throughput was 208 and 198 requests/s, and p95 was 186 and 168 ms.
  - Thread-per-request degrades as C grows: **partly matched.** Its tail latency, memory, and failed requests grew faster than the pool's. Its throughput did not degrade.
  - Thread-per-request fails with `EAGAIN` and 503 at high C: **did not match.** No 503 appeared at any C.
  - **Overall: partly matched.**
- **Why:** on one core, the CPU is the limit for both models, so throughput cannot grow with C. Thread-per-request pays for its extra threads in tail latency, memory, and failed connections. Our load did not reach the thread limit, so `pthread_create` never failed and no 503 appeared. At some higher thread count, we expect the context switch overhead to dominate, so that thread-per-request spends most of its time switching between threads. Our runs did not reach that point.

### E2: pool size against cores

![E2](./figures/e2.png)

- **Setup:** pool sizes of 1, 2, 4, 8, 16, 32, 64, and 128 workers. Queue capacity 256, C = 256. Two mixes: CPU-heavy (`fast=50,slow=20`) and sleep-heavy (`api=1`). Runs last 15 s.
- **Measured:** throughput, service time minus CPU time, and involuntary context switches.
- **Expected:** CPU-heavy throughput peaks when the number of workers is near the number of cores, then falls as extra threads add context switches. Once the number of runnable threads is larger than the number of cores, the gap between service time and CPU time grows. Sleep-heavy throughput rises with more threads.
- **Observed:**
  - **CPU-heavy:** throughput stayed at about 128 to 138 requests/s from 1 to 128 workers. Mean service time grew with the pool size, from 7 ms with 1 worker to 851 ms with 128. Service time minus CPU time grew with it, from 0.3 ms to 844 ms. Involuntary context switches stayed at about 10,000 to 12,000 per run.
  - **Sleep-heavy:** throughput doubled each time the pool size doubled, from 49 requests/s with 1 worker to 6,012 requests/s with 128. Service time stayed at about 20 ms.
- **Compared with expected:**
  - CPU-heavy throughput peaks near the core count: **matched.** The VM has one core, and throughput was already at its highest with 1 worker.
  - CPU-heavy throughput then falls: **did not match.** It stayed flat up to 128 workers.
  - The gap between service time and CPU time grows past the core count: **matched.** It grew from 0.3 ms to 844 ms.
  - Sleep-heavy throughput rises with more threads: **matched.**
  - **Overall: mostly matched.**
- **Why:** on one core, CPU-heavy throughput is already at its maximum with 1 worker, which matches a peak at the core count. Extra workers do not add throughput. Instead, each request waits longer for the CPU, which shows in the gap between service time and CPU time. Throughput did not fall, because a context switch costs little next to 1 to 50 ms of work per request. Sleep-heavy requests use almost no CPU, so each extra worker adds another request that waits at the same time.

### E3: queue policy

![E3](./figures/e3.png)

![E3 tau](./figures/e3_tau.png)

- **Setup:** 4 workers, queue capacity 64, C = 16, mix `fast=50,slow=20,bimodal=30`. Variants: FIFO, priority with w = 0, 0.5, 1, and 1.5 (alpha = 0.5), and priority with alpha = 0.2 and 0.8 (w = 1). Runs last 10 s.
- **Measured:** mean queue wait per route.
- **Expected:** priority lowers the queue wait for `/fast` and raises it for `/slow`. A larger w moves further in that direction, and a smaller w limits the wait for `/slow`. `/bimodal` shows where the prediction fails, and alpha sets how far tau swings.
- **Observed:**

| Variant | `/fast` wait (ms) | `/slow` wait (ms) | `/bimodal` wait (ms) |
|---|---|---|---|
| FIFO | 75 | 76 | 74 |
| Priority, w = 0 | 73 | 71 | 72 |
| Priority, w = 0.5 | 58 | 134 | 67 |
| Priority, w = 1 | 43 | 165 | 60 |
| Priority, w = 1.5 | 30 | 199 | 58 |
| Priority, w = 1, alpha = 0.2 | 43 | 173 | 60 |
| Priority, w = 1, alpha = 0.8 | 42 | 170 | 62 |

  - With w = 0, the priority queue matched FIFO, as designed.
  - Throughput went from 155 requests/s (FIFO) to 171 requests/s (w = 1.5).
  - alpha barely changed the waits. The tau graph shows the effect of alpha on `/bimodal`: a larger alpha makes tau jump higher after each long request (peaks near 110 ms at 0.2, 160 ms at 0.5, and 185 ms at 0.8) and fall back faster.
- **Compared with expected:**
  - Priority lowers the `/fast` wait and raises the `/slow` wait: **matched.**
  - A larger w moves further in that direction, and a smaller w limits the `/slow` wait: **matched.** The `/slow` wait rose from 71 ms at w = 0 to 199 ms at w = 1.5.
  - `/bimodal` shows where the prediction fails: **matched.** tau jumps after each long request, so the short requests that follow are predicted as long.
  - alpha sets how far tau swings: **matched** in the tau graph. alpha had little effect on the mean waits.
  - **Overall: matched.**
- **Why:** the priority term `w * tau` moves short jobs ahead of long ones, like SJF. FIFO serves in arrival order, so a short request can wait behind a long one. The `enqueue_time` term ages every request, so `/slow` waits longer but is still served. `/bimodal`'s tau sits between its short and long means, so its wait sits between `/fast` and `/slow`.

### E4: queue structure

![E4](./figures/e4.png)

- **Setup:** ring buffer (FIFO) against heap (priority). 4 workers, queue capacity 64, C = 16, default mix. Runs last 10 s.
- **Measured:** queue lock wait, contended %, and throughput.
- **Expected:** the heap makes the critical section longer, so lock wait rises.
- **Observed:** lock wait and contended % were 0.00% for both. Throughput was 194 requests/s (ring buffer) and 190 requests/s (heap).
- **Compared with expected:**
  - The heap raises lock wait: **did not match.** Neither structure had any lock wait.
  - **Overall: did not match.**
- **Why:** on one core, only one thread runs at a time. The critical section is a few instructions long, so a thread is almost never preempted while it holds the mutex. No other thread finds the mutex locked. 

### E5: full-queue behaviour

![E5](./figures/e5.png)

- **Setup:** 2 workers, C = 16, default mix. Queue capacity 2, 6, 10, and 14, each with `--full block` and `--full reject`. With capacity 14, the 2 workers and 14 slots together hold all 16 connections, so the sweep runs from a queue that is always full to one that should never overflow. Runs last 10 s.
- **Measured:** mean latency and the 503 rate.
- **Expected:** a larger queue gives fewer errors but a higher latency. The reject policy puts an upper bound on latency.
- **Observed:**
  - **Block:** mean latency was about 101 to 106 ms at every capacity, with no 503s. Throughput was about 150 to 159 requests/s.
  - **Reject:** 98.8% of responses were 503 at capacities 2 to 10, and 94.8% at capacity 14. Mean latency over all responses was about 2.5 ms, because a 503 returns at once. Mean latency of the 200 responses rose with capacity: 56 ms at 2, 102 ms at 6, 153 ms at 10, and 124 ms at 14. Throughput of 200 responses was 75 to 80 requests/s, and 127 requests/s at capacity 14.
- **Compared with expected:**
  - A larger queue gives fewer 503s: **partly matched.** The 503 rate dropped only at capacity 14, from 98.8% to 94.8%.
  - A larger queue gives higher latency: **partly matched.** Under reject, the latency of 200 responses rose with capacity up to 10. Under block, latency did not change with capacity.
  - Reject puts an upper bound on latency: **matched.** Rejected requests returned in about 2.5 ms.
  - **Overall: partly matched.**
- **Why:** under block, the load generator always keeps 16 requests in progress. Connections that do not fit in the queue wait in the kernel's listen backlog instead, and the load generator's latency includes that wait. The total number of waiting requests is the same at every capacity, so latency stays at about 16 requests divided by about 157 requests/s, or about 102 ms. We have not found why capacity 14 still rejects most requests.

### Course concepts

- **Threads and resource limits:** E1 shows thread creation cost and the growth in threads and memory under thread-per-request.
- **CPU scheduling:** E2 shows runnable threads against one core, and the time CPU routes spend waiting for the CPU.
- **Scheduling algorithms:** E3 shows FCFS against an SJF-style policy, the convoy effect, burst prediction by exponential averaging, and aging.
- **Critical sections and semaphores:** E4 compares lock wait for the ring buffer and the heap. The queue is a bounded buffer built on three semaphores.
- **Producer-consumer:** E5 shows queue occupancy and blocking against rejecting on a full queue.
- **Deadlock:** the order of the semaphore waits in the queue (see Queue synchronization).
- **IPC:** the live view reads the server's output through a pipe, the load generator talks to the server over TCP sockets, and SIGINT and SIGTERM start a graceful shutdown.

## Thread safety

We identified eight pieces of shared state. Each has a protection. Only the work queue uses the semaphore buffer.

| # | Shared state | Writers and readers | Protection |
|---|---|---|---|
| 1 | Work queue (ring buffer or heap) | Acceptor enqueues, workers dequeue | Three semaphores (bounded buffer) |
| 2 | Per-route tau | Workers write, acceptor reads at enqueue | Its own mutex |
| 3 | Stop flag | Signal thread writes, acceptor reads | Atomic integer |
| 4 | Stats totals | Every thread writes after each request, stats thread reads | Mutex |
| 5 | Random number state | Each worker | One state per worker, never shared |
| 6 | Load generator's request log | Every load generator thread writes | No lock (see below) |
| 7 | Live thread count (thread-per-request) | Request threads at start and exit | Atomic integer |
| 8 | Worker states | Each worker writes its own entry, stats thread reads | Atomics, no lock |

**Request log (#6):** each line is built in a stack buffer and sent with one `write()` call. The log file is opened with `O_APPEND`, so each write lands whole at the end of the file. Lines are shorter than `PIPE_BUF`, so writes to a pipe are also atomic.

### Course requirements we follow

- **Thread-safe library calls:** before we use a system call or library function, we check the ATTRIBUTES section of its man page for MT-Safe or MT-Unsafe. We record each result in our [Programming Standard](./Programming%20Standard.md).
- **Signals:** no code runs in a signal handler. SIGINT and SIGTERM are blocked in every thread and received with `sigwait()` in one thread, so the shutdown code is ordinary thread code.
- **Deadlock avoidance:** the queue always waits on `empty_slots` or `full_slots` before `mutex`. ThreadSanitizer and Helgrind check the lock order.

## Testing and quality assurance

The test plan is in [Test Plan](./Test%20Plan.md). Each run of a tool becomes a test plan entry.

| Tool | Finds | How we run it |
|---|---|---|
| ThreadSanitizer (`-fsanitize=thread`) | Data races, with the source line | Separate build (`make tsan`, `make test-tsan`) |
| Helgrind (Valgrind) | Races, lock-order problems, `pthread` misuse | The release binary under load |
| Valgrind memcheck with `--track-fds=yes` | Leaks, use-after-free, uninitialized reads, file descriptor leaks | The release binary under load |

- **Unit tests:** Unity, with one test program per module.
- **Integration tests:** also Unity. A test program in `src/server/tests/` starts `./server`, connects over real sockets, and checks the responses. Each test runs against the FIFO policy and against the priority policy. The last test sends SIGTERM and checks that the server exits cleanly. Under the TSan build, a reported race makes that exit fail.
- **Ownership:** the author of a ticket writes that ticket's tests, and runs `make test` before merging.
- **Thread names:** threads are named with `pthread_setname_np` (`worker-N`, `stats`, `request`, `signal`), so debuggers and `top -H` show which thread is which.
- **Make targets:** `make`, `make clean`, `make debug`, `make tsan`, `make test`, and `make test-tsan`. Release, debug, and TSan builds use separate object directories and separate binary names, so TSan also covers the shared `common` library.

## Limitations and known bugs

- **Priority mode and slow clients:** in priority mode, the acceptor reads each request line itself. A client that connects and sends slowly delays every other accept, up to the receive timeout. Our load generator does not do this.
- **CPU route times depend on the machine:** `ITERATIONS_PER_MS` is an estimate, so the CPU routes take a different real time on each machine.
- **E1 does not reach the thread limit:** at C = 1,024, thread-per-request did not run out of threads, so the experiments do not show `pthread_create` failing.
- **Mixed measurement windows:** the load generator's values exclude the 5-second warm-up, but the server's snapshot totals and context switch counts include it.
- **E5 at capacity 14:** 2 workers plus 14 slots equals C = 16, so the queue should never overflow, but 94.8% of responses were still 503. We have not found the cause.
- **Second shutdown signal:** after the first SIGINT or SIGTERM, the signal thread exits. A second Ctrl-C during a long drain does nothing. SIGKILL still stops the server.
- **Server `--quiet`:** the server accepts the flag, but only the load generator uses it.

## Scope

**Core system:** everything above.

**Optional features that we completed:**

- Route weights for the load generator (`--weights`, planned as `--mix`).
- p95 latency in `summary.csv` (planned as histograms and percentiles).
- `scripts/lab.sh` as a shell script for the live demo.

**Optional features that we did not complete:**

- `./lab` as a C program (with `fork`, `execv`, `waitpid`, `pipe`, and `dup2`), then a full ncurses lab.
- Live controls, such as changing the queue policy during a run.
- Per-worker queues.
- An `epoll`-based model.
- Latency histograms.

**Dropped from the original idea:** `/heavy`, `/chain`, a `/db` connection pool and its experiment (E7), the observer-effect experiment (E6), a capped thread-per-request model, the condition-variable synchronization variant, config-file parsing, per-worker stats slots, a separate CSV writer, `/cpu?n=`, `/flaky`, open-loop load, replay mode, a `/stats` route, a monitor thread inside the server, and shared-memory export.

**Out of scope:** HTTPS, POST bodies, chunked encoding, keep-alive, full HTTP/1.1 compliance, changing settings during a run, and comparisons on multi-core machines (all results come from the single-core course VM).

## Decisions

| Decision | Choice |
|---|---|
| Signal handling | A dedicated `sigwait()` thread. Our first version used a `sigaction` handler, but under the TSan build the handler never ran, so the server did not stop |
| Waking the acceptor at shutdown | A self-pipe: the signal thread writes one byte to a pipe that the acceptor polls |
| Default full-queue policy | Block (`--full block`). `--full reject` is used in E5 |
| w and alpha sweep values (E3) | w = 0, 0.5, 1, and 1.5 at alpha = 0.5. alpha = 0.2 and 0.8 at w = 1 |
| Warm-up | 5 seconds, fixed in the load generator |
| Reading the request in priority mode | The acceptor reads the request line |
| Queue item | One struct for both policies |
| tau locking | tau has its own mutex |
| Default alpha and w | alpha = 0.5, w = 1 |
| Division of work | Tickets that anyone on the team can take whenever possible |

## Appendix: memo feedback

| Feedback point | Response |
|---|---|
| **Project builds on the course VM** | The project builds with `make` on the course VM. Each executable has its own Makefile, and the top-level Makefile builds all of them. |
| **Route behaviour** | We built both CPU-bound and sleeping routes, and the experiments compare them. See Route behaviour, E1, and E2. |
| **Visualization** | `./view` is written in C. The graphs come from `scripts/plot.py` (Python with matplotlib). |
| **Core and optional stretch** | The core system and the optional features are listed separately in Scope. |
| **Test plan** | Unit and integration tests with Unity, plus ThreadSanitizer, Helgrind, and memcheck. See Testing and quality assurance, and the [Test Plan](./Test%20Plan.md). |
| **Division of work** | As in Project 1, we use tickets in Linear. Each member takes tickets based on ability and interest, and the ticket's author writes its tests. Code is merged through pull requests on GitHub. |

**Phase order:**

1. Server and queue
2. Thread-per-request
3. Instrumentation
4. Load generator
5. Experiments
6. Live view
7. Report
8. Slides
