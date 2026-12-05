"""Draws the graphs for one run.sh results directory from its summary.csv.

Usage: uv run --with matplotlib python plot.py <results dir> [<results dir> ...]

The experiment comes from the directory name (e1-..., e2-..., and so on).
Each directory gets one PNG per experiment, saved next to summary.csv. E3 also
gets e3_tau.png, drawn from run 1's snapshots. Every graph is also copied to
docs/figures/ (tracked by git), where the newest run of each experiment wins.
Error bars are one standard deviation over the repeats, where summary.csv has it.
"""

import csv
import re
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402

# Categorical slots 1 to 3 of the validated reference palette (light mode).
BLUE, ORANGE, AQUA = "#2a78d6", "#eb6834", "#1baf7a"
SURFACE = "#fcfcfb"
TEXT_PRIMARY, TEXT_SECONDARY, GRID = "#0b0b0b", "#52514e", "#e4e3df"

plt.rcParams.update(
    {
        "figure.facecolor": SURFACE,
        "axes.facecolor": SURFACE,
        "savefig.facecolor": SURFACE,
        "axes.edgecolor": GRID,
        "axes.labelcolor": TEXT_SECONDARY,
        "axes.titlecolor": TEXT_PRIMARY,
        "axes.titlesize": 11,
        "axes.labelsize": 9,
        "axes.grid": True,
        "axes.axisbelow": True,
        "axes.spines.top": False,
        "axes.spines.right": False,
        "grid.color": GRID,
        "grid.linewidth": 0.8,
        "xtick.color": TEXT_SECONDARY,
        "ytick.color": TEXT_SECONDARY,
        "xtick.labelsize": 8,
        "ytick.labelsize": 8,
        "legend.frameon": False,
        "legend.fontsize": 8,
        "lines.linewidth": 2,
        "lines.markersize": 6,
        "font.size": 9,
    }
)


def read_summary(results_dir):
    with (results_dir / "summary.csv").open() as handle:
        return list(csv.DictReader(handle))


def number(row, column):
    value = row.get(column, "")
    return float(value) if value not in ("", None) else 0.0


def sd(row, column):
    return number(row, f"{column}_sd") if f"{column}_sd" in row else 0.0


def line(axis, rows, x_values, column, label, color, marker):
    if not rows:
        return
    axis.errorbar(
        x_values,
        [number(row, column) for row in rows],
        yerr=[sd(row, column) for row in rows],
        label=label,
        color=color,
        marker=marker,
        markeredgecolor=SURFACE,
        markeredgewidth=1.5,
        capsize=3,
        elinewidth=1,
    )


def power_of_two_axis(axis, values, label):
    axis.set_xscale("log", base=2)
    axis.set_xticks(values)
    axis.set_xticklabels([str(int(value)) for value in values])
    axis.minorticks_off()
    axis.set_xlabel(label)


def value_labels(axis, bars, values, unit=""):
    for bar, value in zip(bars, values):
        axis.annotate(
            f"{value:.1f}{unit}",
            (bar.get_x() + bar.get_width() / 2, bar.get_height()),
            xytext=(0, 3),
            textcoords="offset points",
            ha="center",
            fontsize=8,
            color=TEXT_PRIMARY,
        )


def linear_axis(axis, values, label):
    axis.set_xticks(values)
    axis.set_xticklabels([str(int(value)) for value in values])
    axis.set_xlabel(label)


def split(rows, prefix):
    """Rows whose variant is exactly prefix plus a number, with that number as x."""
    picked = []
    for row in rows:
        match = re.fullmatch(re.escape(prefix) + r"(\d+)", row["variant"])
        if match:
            row["_x"] = float(match.group(1))
            picked.append(row)
    return sorted(picked, key=lambda row: row["_x"])


def capped_points(axis, rows, prefix, column):
    """Draws variants named <prefix><C>_cap<N> as single points at x = C."""
    for row in rows:
        match = re.fullmatch(re.escape(prefix) + r"(\d+)_cap(\d+)", row["variant"])
        if match:
            axis.errorbar(
                [float(match.group(1))],
                [number(row, column)],
                yerr=[sd(row, column)],
                label=f"thread-per-request, {match.group(2)}-thread cap",
                color=AQUA,
                marker="D",
                markersize=8,
                markeredgecolor=SURFACE,
                markeredgewidth=1.5,
                linestyle="none",
                capsize=3,
                elinewidth=1,
            )


def pool_label(pool_rows):
    """Legend text "pool (N threads)", N from the last --threads in the server flags."""
    flags = pool_rows[0].get("server_flags", "") if pool_rows else ""
    threads = re.findall(r"--threads (\d+)", flags)
    return f"pool ({threads[-1]} threads)" if threads else "pool"


def plot_e1(rows, figure):
    panels = [
        ("throughput_ok_rps", "Throughput (200 responses/s)"),
        ("latency_p95_ms", "p95 latency (ms)"),
        ("failures", "Connection failures"),
        ("rate_503", "503 rate (share of responses)"),
        ("peak_threads", "Peak server threads"),
    ]
    mixes = [
        ("", "default mix (fast, slow, bimodal, api)"),
        ("cpu_", "CPU-only mix (fast, slow)"),
    ]
    mixes = [(prefix, name) for prefix, name in mixes if split(rows, f"{prefix}pool_c")]
    figure.set_size_inches(19, 1 + 3.5 * len(mixes))
    grid = figure.subplots(len(mixes), len(panels), squeeze=False, sharey="col")
    for axes, (prefix, mix_name) in zip(grid, mixes):
        pool, tpr = split(rows, f"{prefix}pool_c"), split(rows, f"{prefix}tpr_c")
        x_values = [row["_x"] for row in pool]
        for axis, (column, title) in zip(axes, panels):
            line(axis, pool, x_values, column, pool_label(pool), BLUE, "o")
            line(axis, tpr, x_values, column, "thread-per-request", ORANGE, "s")
            capped_points(axis, rows, f"{prefix}tpr_c", column)
            axis.set_title(f"{title}\n{mix_name}", fontsize=9)
            power_of_two_axis(axis, x_values, "Concurrent connections (C)")
        axes[0].legend()
    # Limits go on after every row is drawn, so shared columns fit all rows.
    for axis, (column, _) in zip(grid[0], panels):
        if column == "rate_503":
            axis.set_ylim(0, 1.05)
        else:
            axis.set_ylim(bottom=0)
    figure.suptitle("E1: thread-per-request vs. pool", color=TEXT_PRIMARY)


def plot_e2(rows, figure):
    cpu, sleep = split(rows, "cpu_t"), split(rows, "sleep_t")
    # An unfinished run can leave one mix shorter than the other.
    x_values = sorted({row["_x"] for row in cpu + sleep})
    panels = [
        ("throughput_ok_rps", "Throughput (200 responses/s)"),
        ("service_minus_cpu_ms", "Service time minus CPU time (ms)"),
        ("involuntary_switches", "Involuntary context switches (whole run)"),
    ]
    # Results from before the server printed getrusage() have no switch counts.
    panels = [panel for panel in panels if any(row.get(panel[0]) for row in rows)]
    axes = figure.subplots(1, len(panels))
    for axis, (column, title) in zip(axes, panels):
        line(axis, cpu, [row["_x"] for row in cpu], column, "CPU-heavy (fast, slow)", BLUE, "o")
        line(axis, sleep, [row["_x"] for row in sleep], column, "sleep-heavy (api)", ORANGE, "s")
        axis.set_title(title)
        power_of_two_axis(axis, x_values, "Pool size (threads), server on 1 core")
        axis.set_ylim(bottom=0)
    axes[0].legend()
    figure.suptitle("E2: pool size vs. cores", color=TEXT_PRIMARY)


def plot_e3(rows, figure):
    axis = figure.subplots(1, 1)
    routes = [("fast", BLUE), ("slow", ORANGE), ("bimodal", AQUA)]
    width = 0.26
    gap = 0.02
    for index, (route, color) in enumerate(routes):
        positions = [i + (index - 1) * (width + gap) for i in range(len(rows))]
        axis.bar(
            positions,
            [number(row, f"wait_ms_{route}") for row in rows],
            width=width,
            color=color,
            label=f"/{route}",
        )
    labels = [row["variant"].replace("priority_", "priority\n").replace("_", " ") for row in rows]
    axis.set_xticks(range(len(rows)))
    axis.set_xticklabels(labels)
    axis.set_ylabel("Mean queue wait (ms)")
    axis.set_ylim(bottom=0)
    axis.grid(axis="x", visible=False)
    axis.legend(ncols=3, loc="upper left")
    figure.suptitle("E3: queue policy, mean wait per route", color=TEXT_PRIMARY)


def read_tau_series(snapshots_path, route):
    """(time in s, tau in ms) for one route, one point per snapshot block."""
    times, taus = [], []
    current_t = None
    for line_text in snapshots_path.read_text().splitlines():
        if line_text.startswith("snap "):
            current_t = float(re.search(r"\bt=([\d.]+)", line_text).group(1))
        elif line_text.startswith("route ") and f"name=/{route} " in line_text:
            tau_ns = int(re.search(r"\btau_ns=(\d+)", line_text).group(1))
            if current_t is not None:
                times.append(current_t)
                taus.append(tau_ns / 1_000_000)
    return times, taus


def plot_e3_tau(results_dir, figure):
    """tau for /bimodal over one run, one panel per alpha (w = 1)."""
    series = [("0.2", BLUE), ("0.5", ORANGE), ("0.8", AQUA)]
    axes = figure.subplots(len(series), 1, sharex=True, sharey=True)
    for axis, (alpha, color) in zip(axes, series):
        snapshots = results_dir / f"priority_w1_a{alpha}" / "run1" / "snapshots.txt"
        if snapshots.exists():
            times, taus = read_tau_series(snapshots, "bimodal")
            axis.plot(times, taus, color=color, linewidth=1.5)
        axis.set_title(f"alpha = {alpha}", fontsize=9, loc="left")
    axes[0].set_ylim(bottom=0)
    axes[len(series) // 2].set_ylabel("Predicted service time, tau (ms)")
    axes[-1].set_xlabel("Time since server start (s), run 1")
    figure.suptitle(
        "E3: tau for /bimodal (90% ~1 ms, 10% ~100 ms) under priority, w = 1",
        color=TEXT_PRIMARY,
    )


def plot_e4(rows, figure):
    panels = [
        ("throughput_ok_rps", "Throughput (200 responses/s)", ""),
        ("lockwait_pct", "Queue lock wait (%)", "%"),
        ("contended_pct", "Contended acquisitions (%)", "%"),
    ]
    axes = figure.subplots(1, len(panels))
    names = [row["variant"].replace("_", " ") for row in rows]
    for axis, (column, title, unit) in zip(axes, panels):
        values = [number(row, column) for row in rows]
        bars = axis.bar(names, values, color=[BLUE, ORANGE][: len(rows)], width=0.6)
        value_labels(axis, bars, values, unit)
        axis.set_title(title)
        axis.set_ylim(0, max(max(values) * 1.2, 1))
        axis.grid(axis="x", visible=False)
    figure.suptitle("E4: ring buffer (FIFO) vs. heap (priority), server on 1 core",
                    color=TEXT_PRIMARY)


def plot_e5(rows, figure):
    block, reject = split(rows, "block_cap"), split(rows, "reject_cap")
    x_values = [row["_x"] for row in block]
    panels = [
        ("latency_ok_mean_ms", "Mean latency, 200 responses (ms)"),
        ("throughput_ok_rps", "Throughput (200 responses/s)"),
        ("rate_503", "503 rate (share of responses)"),
    ]
    axes = figure.subplots(1, len(panels))
    for axis, (column, title) in zip(axes, panels):
        line(axis, block, x_values, column, "block", BLUE, "o")
        line(axis, reject, x_values, column, "reject", ORANGE, "s")
        axis.set_title(title)
        linear_axis(axis, x_values, "Queue capacity (2 threads, C = 16)")
        axis.set_ylim(bottom=0)
    axes[2].set_ylim(0, 1.05)
    axes[0].legend()
    figure.suptitle("E5: full-queue behaviour", color=TEXT_PRIMARY)


PLOTTERS = {
    "e1": (plot_e1, (19, 8)),
    "e2": (plot_e2, (15, 4)),
    "e3": (plot_e3, (11, 4.5)),
    "e4": (plot_e4, (11, 4)),
    "e5": (plot_e5, (13, 4)),
}

# Extra graphs drawn from the raw run files instead of summary.csv.
EXTRA_PLOTTERS = {
    "e3": [("e3_tau", plot_e3_tau, (11, 7))],
}


# Tracked copies of the newest graphs, for the report and slides.
FIGURES_DIR = Path(__file__).resolve().parent.parent / "docs" / "figures"


def save(figure, results_dir, name):
    """Saves the graph in the results folder and copies it to docs/figures/."""
    FIGURES_DIR.mkdir(parents=True, exist_ok=True)
    for out in (results_dir / f"{name}.png", FIGURES_DIR / f"{name}.png"):
        figure.savefig(out, dpi=150)
        print(f"plot: wrote {out}")
    plt.close(figure)


def main():
    if len(sys.argv) < 2:
        sys.exit("usage: plot.py <results dir> [<results dir> ...]")
    for argument in sys.argv[1:]:
        results_dir = Path(argument)
        experiment = results_dir.name.split("-")[0]
        if experiment not in PLOTTERS:
            print(f"plot: skipping {results_dir}, no graph for '{experiment}'")
            continue
        if not (results_dir / "summary.csv").exists():
            print(f"plot: skipping {results_dir}, it has no summary.csv")
            continue
        plotter, size = PLOTTERS[experiment]
        figure = plt.figure(figsize=size, layout="constrained")
        plotter(read_summary(results_dir), figure)
        save(figure, results_dir, experiment)

        for name, extra_plotter, extra_size in EXTRA_PLOTTERS.get(experiment, []):
            figure = plt.figure(figsize=extra_size, layout="constrained")
            extra_plotter(results_dir, figure)
            save(figure, results_dir, name)


if __name__ == "__main__":
    main()
