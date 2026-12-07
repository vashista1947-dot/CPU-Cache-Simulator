"""Render graphs directly from the committed CSV files using Matplotlib."""
import csv
import sys
from pathlib import Path
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path("results")
def read(name):
    with (root / name).open(newline="") as file:
        return list(csv.DictReader(file))
rows = read("simulation.csv")
def series(name):
    return [r for r in rows if r["series"] == name and r["level"] == "1"]
def numbers(group, key, scale=1):
    return [float(r[key]) * scale for r in group]
def decorate(ax, title, ylabel):
    ax.set_title(title, loc="left", weight="bold", fontsize=11)
    ax.set_ylabel(ylabel, fontsize=9)
    ax.grid(axis="y", alpha=.22)
    ax.spines[["right", "top"]].set_visible(False)

fig, axes = plt.subplots(2, 3, figsize=(15, 8), constrained_layout=True)
ax = axes.flat
color = "#247276"
group = series("sizes")
ax[0].plot(numbers(group, "cache_bytes", 1/1024), numbers(group, "local_hit_rate", 100), "o-", color=color)
ax[0].set_xlabel("Capacity (KiB)")
decorate(ax[0], "Mixed reads and writes", "L1 hit rate (%)")
group = series("associativity")
ax[1].bar([r["ways"] for r in group], [100 - x for x in numbers(group, "local_hit_rate", 100)], color=color)
ax[1].set_xlabel("Ways")
decorate(ax[1], "Sixteen colliding blocks", "L1 miss rate (%)")
group = series("policies")
ax[2].bar([r["policy"].upper() for r in group], numbers(group, "accesses_per_second", 1e-6), color=color)
decorate(ax[2], "Replacement under mixed traffic", "Million accesses/s")
group = [r for r in series("hierarchy") if r["workload"] in ("sequential", "random", "row", "column", "instruments")]
ax[3].bar([r["workload"] for r in group], numbers(group, "amat"), color=color)
ax[3].tick_params(axis="x", labelrotation=25)
decorate(ax[3], "Three-level hierarchy", "Simulated cycles/request")
group = series("writes")
ax[4].bar([r["write"].upper() for r in group], numbers(group, "ram_bytes_written", 1/1024), color=color)
decorate(ax[4], "RAM write traffic after flush", "KiB written")
group = series("baseline")
ax[5].bar([r["engine"] for r in group], numbers(group, "accesses_per_second", 1e-6), color=["#879aa5",color])
decorate(ax[5], "Equivalent LRU models", "Million accesses/s")
fig.savefig(root / "simulation.png", dpi=145)
plt.close(fig)

fig, axes = plt.subplots(1, 2, figsize=(12, 4.7), constrained_layout=True)
for kind in ("sequential", "random", "pointer", "row", "column"):
    group = [r for r in read("hardware.csv") if r["pattern"] == kind]
    axes[0].plot(numbers(group, "data_bytes", 1/1024), numbers(group, "median_ns_per_load"), "o-", label=kind)
axes[0].set(xscale="log", yscale="log", xlabel="Data array (KiB)")
decorate(axes[0], "Host memory traversal", "Median ns/load")
for kind in ("aos", "soa", "padded", "hash"):
    group = [r for r in read("lookup.csv") if r["layout"] == kind]
    axes[1].plot(numbers(group, "ways"), numbers(group, "median_ns_per_query"), "o-", label=kind)
axes[1].set(xscale="log", yscale="log", xlabel="Ways in one set")
decorate(axes[1], "Isolated tag lookup", "Median ns/query")
for ax in axes:
    ax.legend(frameon=False)
fig.savefig(root / "hardware.png", dpi=145)
