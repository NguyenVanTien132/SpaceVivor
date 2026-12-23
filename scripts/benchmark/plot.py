"""Draws the report charts from one spacevivor_benchmark result folder.

usage: python scripts/benchmark/plot.py [results_dir]

Without an argument it uses the newest folder in out/benchmark/. PNGs go to
<results_dir>/plots/. Every point is the median over the repeats; the frame-time
charts pair the repeats of the two arms first (see paired_series). Needs matplotlib
(optional: pip install matplotlib).
"""
import csv
import statistics
import sys
from collections import defaultdict
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.ticker import NullFormatter  # noqa: E402

# First three categorical slots of the dataviz reference palette, then muted ink for theory lines.
SERIES = ["#2a78d6", "#eb6834", "#1baf7a"]
THEORY = "#8a8985"
INK = "#0b0b0b"
INK_2 = "#52514e"
GRID = "#e4e3df"
SURFACE = "#fcfcfb"
GAME_CELL = 128.0
# One arm's p50 differing by more than this between repeats means the machine changed speed.
DRIFT_WARNING = 1.25

plt.rcParams.update({
    "figure.facecolor": SURFACE, "axes.facecolor": SURFACE, "savefig.facecolor": SURFACE,
    "axes.edgecolor": GRID, "axes.labelcolor": INK_2, "text.color": INK,
    "xtick.color": INK_2, "ytick.color": INK_2, "axes.grid": True, "axes.axisbelow": True, "grid.color": GRID,
    "grid.linewidth": 0.8, "axes.spines.top": False, "axes.spines.right": False,
    "lines.linewidth": 2, "lines.markersize": 7, "legend.frameon": False, "font.size": 11,
})


def read(folder, name):
    with open(folder / name, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f))


def medians(rows, key, value):
    """{key(row): median(value(row))} over the repeats."""
    groups = defaultdict(list)
    for row in rows:
        groups[key(row)].append(value(row))
    return {k: statistics.median(v) for k, v in groups.items()}


def theory(ax, xs, anchor_x, anchor_y, power, label):
    """Reference curve c * x^power through the measured point at anchor_x."""
    c = anchor_y / anchor_x ** power
    ax.plot(xs, [c * x ** power for x in xs], linestyle="--", linewidth=1.5, color=THEORY, label=label)


def save(fig, out, name):
    for ax in fig.axes:
        ax.xaxis.set_minor_formatter(NullFormatter())  # only the measured points are labelled
    fig.tight_layout()
    fig.savefig(out / name, dpi=150)
    plt.close(fig)
    print(out / name)


def broadphase_time(hash_rows, out, dist, number):
    rows = [r for r in hash_rows if r["distribution"] == dist]
    total = medians(rows, lambda r: (r["mode"], float(r["cell_size"]), int(r["n"])),
                    lambda r: (float(r["build_ns"]) + float(r["query_ns"])) / 1e6)
    ns = sorted({int(r["n"]) for r in rows})
    hashed = [total[("hash", GAME_CELL, n)] for n in ns]
    brute = [total[("brute", 0.0, n)] for n in ns]
    fig, ax = plt.subplots(figsize=(7, 4.5))
    ax.plot(ns, hashed, marker="o", color=SERIES[0], label=f"Spatial hash (cell {GAME_CELL:g})")
    ax.plot(ns, brute, marker="o", color=SERIES[1], label="Brute force")
    theory(ax, ns, ns[0], hashed[0], 1, "n (theory, scaled)")
    theory(ax, ns, ns[0], brute[0], 2, "n² (theory, scaled)")
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xticks(ns, [str(n) for n in ns])
    ax.set_xlabel("Bodies (N)")
    ax.set_ylabel("Build + query, ms per pass")
    ax.set_title(f"Broad-phase time, {dist} distribution", loc="left")
    ax.legend()
    save(fig, out, f"{number}_broadphase_{dist}.png")


def candidates(hash_rows, out):
    pairs = medians(hash_rows, lambda r: (r["distribution"], r["mode"], float(r["cell_size"]), int(r["n"])),
                    lambda r: float(r["candidate_pairs"]))
    ns = sorted({int(r["n"]) for r in hash_rows})
    fig, ax = plt.subplots(figsize=(7, 4.5))
    ax.plot(ns, [pairs[("uniform", "hash", GAME_CELL, n)] for n in ns], marker="o", color=SERIES[0],
            label="Hash, uniform")
    ax.plot(ns, [pairs[("cluster", "hash", GAME_CELL, n)] for n in ns], marker="s", color=SERIES[2],
            label="Hash, cluster")
    ax.plot(ns, [pairs[("uniform", "brute", 0.0, n)] for n in ns], marker="o", color=SERIES[1],
            label="Brute force (both)")
    ax.set_xscale("log")
    ax.set_yscale("log")
    ax.set_xticks(ns, [str(n) for n in ns])
    ax.set_xlabel("Bodies (N)")
    ax.set_ylabel("Candidates per pass")
    ax.set_title("Broad-phase candidates", loc="left")
    ax.legend()
    save(fig, out, "3_candidates.png")


def cell_size(hash_rows, out):
    rows = [r for r in hash_rows if r["mode"] == "hash"]
    total = medians(rows, lambda r: (r["distribution"], int(r["n"]), float(r["cell_size"])),
                    lambda r: (float(r["build_ns"]) + float(r["query_ns"])) / 1e6)
    cells = sorted({float(r["cell_size"]) for r in rows})
    ns = sorted({int(r["n"]) for r in rows})
    shown = [n for n in ns if n in (1000, 4000, 8000)] or ns[-3:]
    fig, axes = plt.subplots(1, 2, figsize=(11, 4.5), sharey=True)
    for ax, dist in zip(axes, ("uniform", "cluster")):
        for color, n in zip(SERIES, shown):
            ax.plot(cells, [total[(dist, n, c)] for c in cells], marker="o", color=color, label=f"N = {n}")
        ax.axvline(GAME_CELL, color=THEORY, linestyle=":", linewidth=1.5)
        ax.set_xscale("log", base=2)
        ax.set_yscale("log")
        ax.set_xticks(cells, [f"{c:g}" for c in cells])
        ax.set_xlabel("Cell size (world units, game uses 128)")
        ax.set_title(dist.capitalize(), loc="left")
    axes[0].set_ylabel("Build + query, ms per pass")
    axes[0].legend()
    fig.suptitle("Spatial hash time by cell size", x=0.01, ha="left")
    save(fig, out, "4_cell_size.png")


def pool_time(pool_rows, out):
    per_op = medians(pool_rows, lambda r: (r["mode"], r["phase"], int(r["burst"])),
                     lambda r: float(r["acquire_ns_per_op"]) + float(r["release_ns_per_op"]))
    bursts = sorted({int(r["burst"]) for r in pool_rows})
    fig, ax = plt.subplots(figsize=(7, 4.5))
    for color, mode, label in ((SERIES[0], "pool", "Pool"), (SERIES[1], "direct", "Create and destroy")):
        ax.plot(bursts, [per_op[(mode, "steady", b)] for b in bursts], marker="o", color=color,
                label=f"{label}, steady")
        ax.plot(bursts, [per_op[(mode, "first", b)] for b in bursts], marker="o", color=color, linestyle="--",
                linewidth=1.5, label=f"{label}, first burst")
    ax.set_xscale("log")
    ax.set_xticks(bursts, [str(b) for b in bursts])
    ax.set_ylim(bottom=0)
    ax.set_xlabel("Burst size (enemies)")
    ax.set_ylabel("Acquire + release, ns per entity")
    ax.set_title("Pool against direct creation", loc="left")
    ax.legend()
    save(fig, out, "5_pool_time.png")


def pool_allocs(pool_rows, out):
    counts = medians(pool_rows, lambda r: (r["mode"], r["phase"], int(r["burst"])),
                     lambda r: (float(r["operator_new_count"]), float(r["flecs_alloc_count"])))
    bursts = sorted({int(r["burst"]) for r in pool_rows})
    groups = [("pool", "first"), ("pool", "steady"), ("direct", "first"), ("direct", "steady")]
    colors = [SERIES[0], SERIES[0], SERIES[1], SERIES[1]]
    fig, axes = plt.subplots(1, 2, figsize=(11, 4.5))
    width = 0.2
    # In direct mode every entity costs one operator new in the A/B switch's own bookkeeping set.
    for ax, index, title in ((axes[0], 0, "operator new (direct: 1 per entity is A/B bookkeeping)"),
                             (axes[1], 1, "flecs allocator")):
        for g, ((mode, phase), color) in enumerate(zip(groups, colors)):
            xs = [i + (g - 1.5) * width for i in range(len(bursts))]
            ax.bar(xs, [counts[(mode, phase, b)][index] for b in bursts], width * 0.9, color=color,
                   alpha=1.0 if phase == "first" else 0.45, label=f"{mode}, {phase}")
        ax.set_xticks(range(len(bursts)), [str(b) for b in bursts])
        ax.set_xlabel("Burst size (enemies)")
        ax.set_title(title, loc="left")
        ax.grid(axis="x", visible=False)
    axes[0].set_ylabel("Allocations per burst")
    axes[0].legend()
    fig.suptitle("Allocations: first burst against steady bursts", x=0.01, ha="left")
    save(fig, out, "6_pool_allocs.png")


def paired_series(rows, column, values, stat):
    """{value: {n: ms}} for one frame-time statistic of a scene.

    The benchmark runs repeat k of every arm back to back, so a change in CPU speed
    between repeats hits all arms of that repeat alike. The first arm is drawn at its
    median over the repeats. Every other arm is drawn at that median times the median
    of its per-repeat ratio to the first arm, which keeps the gap between the lines
    equal to the paired ratio. A median taken per arm could set a fast repeat of one
    arm against a slow repeat of the other.
    """
    by_repeat = {value: defaultdict(dict) for value in values}
    for row in rows:
        if row[column] in by_repeat:
            by_repeat[row[column]][int(row["n"])][int(row["repeat"])] = float(row[stat])
    base = by_repeat[values[0]]
    series = {values[0]: {n: statistics.median(reps.values()) for n, reps in base.items()}}
    for value in values[1:]:
        series[value] = {}
        for n, reps in by_repeat[value].items():
            shared = sorted(set(reps) & set(base.get(n, {})))
            if shared:
                ratio = statistics.median(reps[k] / base[n][k] for k in shared)
                series[value][n] = series[values[0]][n] * ratio
            else:
                series[value][n] = statistics.median(reps.values())
    return series


def warn_about_drift(rows, scene, column, labels):
    for value, label in labels:
        by_n = defaultdict(list)
        for row in rows:
            if row[column] == value:
                by_n[int(row["n"])].append(float(row["frame_ms_p50"]))
        for n, p50s in sorted(by_n.items()):
            if min(p50s) > 0 and max(p50s) / min(p50s) > DRIFT_WARNING:
                print(f"warning: {scene} N={n} {label}: p50 differs {max(p50s) / min(p50s):.2f}x between repeats; "
                      "measure again on mains power with a stable CPU speed")


def frame_time(macro_rows, out, scene, column, labels, number, title, log=False):
    rows = [r for r in macro_rows if r["scene"] == scene]
    if not rows:
        return
    warn_about_drift(rows, scene, column, labels)
    ns = sorted({int(r["n"]) for r in rows})
    values = [value for value, _ in labels]
    fig, ax = plt.subplots(figsize=(7, 4.5))
    for color, (value, label) in zip(SERIES, labels):
        for stat, style in (("frame_ms_p50", "-"), ("frame_ms_p95", "--"), ("frame_ms_p99", ":")):
            series = paired_series(rows, column, values, stat)[value]
            # A series may stop early (brute force with the mix loadout ends at N=1000).
            xs = [n for n in ns if n in series]
            ax.plot(xs, [series[n] for n in xs], marker="o" if style == "-" else None, linestyle=style,
                    color=color, label=f"{label} {stat[-3:]}")
    ax.set_xticks(ns, [str(n) for n in ns])
    if log:
        ax.set_yscale("log")
    else:
        ax.set_ylim(bottom=0)
    ax.set_xlabel("Enemies (N)")
    ax.set_ylabel("World step, ms")
    ax.set_title(title, loc="left")
    ax.legend(ncol=2, fontsize=9)
    save(fig, out, f"{number}_frame_{scene}.png")


def main():
    if len(sys.argv) > 1:
        folder = Path(sys.argv[1])
    else:
        runs = sorted(p for p in Path("out/benchmark").glob("*") if (p / "meta.csv").exists())
        if not runs:
            sys.exit("no results in out/benchmark/")
        folder = runs[-1]
    out = folder / "plots"
    out.mkdir(exist_ok=True)
    if (folder / "micro_hash.csv").exists():
        hash_rows = read(folder, "micro_hash.csv")
        broadphase_time(hash_rows, out, "uniform", 1)
        broadphase_time(hash_rows, out, "cluster", 2)
        candidates(hash_rows, out)
        if len({r["cell_size"] for r in hash_rows if r["mode"] == "hash"}) > 1:
            cell_size(hash_rows, out)
    if (folder / "micro_pool.csv").exists():
        pool_rows = read(folder, "micro_pool.csv")
        pool_time(pool_rows, out)
        pool_allocs(pool_rows, out)
    if (folder / "macro.csv").exists():
        macro_rows = read(folder, "macro.csv")
        frame_time(macro_rows, out, "crowd", "broadphase", (("hash", "Hash"), ("brute", "Brute force")), 7,
                   "Frame time, crowd scene")
        frame_time(macro_rows, out, "churn", "allocation", (("pool", "Pool"), ("direct", "Direct")), 8,
                   "Frame time, churn scene (2% of N replaced each frame)")
        broadphase = (("hash", "Hash"), ("brute", "Brute force"))
        frame_time(macro_rows, out, "fire_start", "broadphase", broadphase, 9,
                   "Frame time while shooting, starter weapon", log=True)
        frame_time(macro_rows, out, "fire_mix", "broadphase", broadphase, 10,
                   "Frame time while shooting, 24 mixed ultimates", log=True)
        frame_time(macro_rows, out, "fire_pierce", "broadphase", broadphase, 11,
                   "Frame time while shooting, 24 piercing ultimates, immortal crowd", log=True)


if __name__ == "__main__":
    main()
