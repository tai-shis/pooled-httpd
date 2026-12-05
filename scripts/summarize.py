"""Builds runs.csv and summary.csv from one run.sh results directory.

Usage: uv run python summarize.py <results dir>

Per run, from:
  loadgen.log    throughput, latency (all responses, and 200 responses only),
                 503 rate (warm-up already dropped by loadgen)
  loadgen.out    connection failures, warm-up length
  snapshots.txt  lock wait, contention, service minus CPU time, and wait and
                 service time overall and per route (running totals from the
                 last block, so these include warm-up)
  server.err     voluntary and involuntary context switches, from the server's
                 getrusage() print at shutdown (whole run, warm-up included).
                 Empty if the server did not shut down cleanly.
  run.env        peak threads, peak memory, how the server stopped
summary.csv averages each numeric column over a variant's runs, and adds a
standard deviation for throughput and latency.
"""

import csv
import re
import statistics
import sys
from pathlib import Path

ROUTES = ["fast", "slow", "bimodal", "api", "db"]
SD_COLUMNS = [
    "throughput_rps",
    "throughput_ok_rps",
    "latency_mean_ms",
    "latency_p95_ms",
    "latency_ok_mean_ms",
    "latency_ok_p95_ms",
]
NS_PER_MS = 1_000_000


def parse_pairs(line):
    """'a=1 b=x' -> {'a': '1', 'b': 'x'}"""
    return dict(part.split("=", 1) for part in line.split() if "=" in part)


def mean(values):
    return statistics.fmean(values) if values else None


def percentile(values, fraction):
    """Nearest-rank percentile, fraction in (0, 1]."""
    if not values:
        return None
    ordered = sorted(values)
    rank = max(1, round(fraction * len(ordered) + 0.5))
    return ordered[min(rank, len(ordered)) - 1]


def read_run_env(run_dir):
    env = {}
    for line in (run_dir / "run.env").read_text().splitlines():
        key, _, value = line.partition("=")
        env[key] = value
    return env


def summarize_loadgen(run_dir, duration_s):
    latencies, statuses = [], []
    for line in (run_dir / "loadgen.log").read_text().splitlines():
        fields = parse_pairs(line)
        latencies.append(float(fields["latency_ms"]))
        statuses.append(int(fields["status"]))

    out = (run_dir / "loadgen.out").read_text()
    warmup = re.search(r"warmup_s=(\d+)", out)
    failures = re.search(r"failures=(\d+)", out)
    warmup_s = int(warmup.group(1)) if warmup else 0
    measured_s = duration_s - warmup_s

    responses = len(statuses)
    ok_latencies = [latency for latency, status in zip(latencies, statuses) if status == 200]
    return {
        "measured_s": measured_s,
        "responses": responses,
        "throughput_rps": responses / measured_s if measured_s > 0 else None,
        "throughput_ok_rps": statuses.count(200) / measured_s if measured_s > 0 else None,
        "latency_mean_ms": mean(latencies),
        "latency_p95_ms": percentile(latencies, 0.95),
        "latency_ok_mean_ms": mean(ok_latencies),
        "latency_ok_p95_ms": percentile(ok_latencies, 0.95),
        "rate_503": statuses.count(503) / responses if responses else None,
        "failures": int(failures.group(1)) if failures else None,
    }


def per_request_ms(total_ns, requests):
    return total_ns / requests / NS_PER_MS if requests else None


def summarize_snapshots(run_dir, warmup_s):
    snaps = []
    last_routes = {}
    for line in (run_dir / "snapshots.txt").read_text().splitlines():
        if line.startswith("snap "):
            snaps.append(parse_pairs(line))
            last_routes = {}
        elif line.startswith("route "):
            fields = parse_pairs(line)
            last_routes[fields["name"].lstrip("/")] = fields
    if not snaps:
        return {}

    measured = [snap for snap in snaps if float(snap["t"]) > warmup_s]
    last = snaps[-1]
    contended = int(last["contended"])
    uncontended = int(last["uncontended"])
    requests = int(last["reqs"])
    row = {
        "server_requests": requests,
        "wait_mean_ms": per_request_ms(int(last["wait_ns"]), requests),
        "service_mean_ms": per_request_ms(int(last["svc_ns"]), requests),
        "service_minus_cpu_ms": per_request_ms(int(last["svc_ns"]) - int(last["cpu_ns"]), requests),
        "lockwait_pct": mean([float(snap["lockwait"].rstrip("%")) for snap in measured]),
        "contended_pct": 100 * contended / (contended + uncontended)
        if contended + uncontended
        else None,
        "rejected": int(last["rejected"]),
    }
    for route in ROUTES:
        fields = last_routes.get(route)
        route_requests = int(fields["reqs"]) if fields else 0
        if route_requests:
            row[f"wait_ms_{route}"] = per_request_ms(int(fields["wait_ns"]), route_requests)
            row[f"service_ms_{route}"] = per_request_ms(int(fields["svc_ns"]), route_requests)
    return row


def summarize_context_switches(run_dir):
    """Reads the server's shutdown lines 'Voluntary Context Switches: N' and
    'Involuntary Context Switches: N'."""
    text = (run_dir / "server.err").read_text()
    voluntary = re.search(r"^Voluntary Context Switches: (\d+)$", text, re.MULTILINE)
    involuntary = re.search(r"^Involuntary Context Switches: (\d+)$", text, re.MULTILINE)
    return {
        "voluntary_switches": int(voluntary.group(1)) if voluntary else None,
        "involuntary_switches": int(involuntary.group(1)) if involuntary else None,
    }


def summarize_run(run_dir):
    env = read_run_env(run_dir)
    duration_s = int(env["duration_s"])
    row = {
        "variant": env["variant"],
        "repeat": int(env["repeat"]),
        "server_exit": int(env["server_exit"]),
        "stopped_by": env["stopped_by"],
        "loadgen_exit": int(env["loadgen_exit"]),
        "peak_threads": int(env["peak_threads"]) if env["peak_threads"] else None,
        "peak_rss_kb": int(env["peak_rss_kb"]) if env["peak_rss_kb"] else None,
    }
    loadgen = summarize_loadgen(run_dir, duration_s)
    row.update(loadgen)
    row.update(summarize_snapshots(run_dir, duration_s - loadgen["measured_s"]))
    row.update(summarize_context_switches(run_dir))
    row["server_flags"] = env["server_flags"]
    row["loadgen_flags"] = env["loadgen_flags"]
    return row


def column_order(rows, first):
    columns = list(first)
    for row in rows:
        for key in row:
            if key not in columns:
                columns.append(key)
    return columns


def format_value(value):
    if isinstance(value, float):
        return f"{value:.4f}"
    return "" if value is None else value


def write_csv(path, rows, columns):
    with path.open("w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=columns)
        writer.writeheader()
        for row in rows:
            writer.writerow({key: format_value(row.get(key)) for key in columns})


def average_runs(variant, runs):
    row = {"variant": variant, "runs": len(runs)}
    for key in runs[0]:
        if key in ("variant", "repeat"):
            continue
        values = [run.get(key) for run in runs]
        numbers = [value for value in values if isinstance(value, (int, float))]
        if numbers and len(numbers) == len([value for value in values if value is not None]):
            row[key] = mean(numbers)
            if key in SD_COLUMNS:
                row[f"{key}_sd"] = statistics.stdev(numbers) if len(numbers) > 1 else 0.0
        else:
            distinct = sorted({str(value) for value in values if value is not None})
            row[key] = "|".join(distinct)
    return row


def main():
    if len(sys.argv) != 2:
        sys.exit("usage: summarize.py <results dir>")
    results_dir = Path(sys.argv[1])
    variants = (results_dir / "variants.txt").read_text().split()

    run_rows, summary_rows = [], []
    for variant in variants:
        run_dirs = sorted((results_dir / variant).glob("run*"), key=lambda p: int(p.name[3:]))
        # run.sh writes run.env last, so a run without it was stopped partway.
        unfinished = [run_dir for run_dir in run_dirs if not (run_dir / "run.env").exists()]
        for run_dir in unfinished:
            print(f"summarize: skipping {run_dir}, it did not finish", file=sys.stderr)
        runs = [summarize_run(run_dir) for run_dir in run_dirs if run_dir not in unfinished]
        if not runs:
            continue
        run_rows.extend(runs)
        summary_rows.append(average_runs(variant, runs))

    if not run_rows:
        print(f"summarize: no finished runs in {results_dir}, nothing written", file=sys.stderr)
        return

    first = ["variant", "repeat"]
    write_csv(results_dir / "runs.csv", run_rows, column_order(run_rows, first))
    write_csv(results_dir / "summary.csv", summary_rows,
              column_order(summary_rows, ["variant", "runs"]))
    print(f"summarize: wrote {results_dir / 'runs.csv'} and {results_dir / 'summary.csv'}")


if __name__ == "__main__":
    main()
