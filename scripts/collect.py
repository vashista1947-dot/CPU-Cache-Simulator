"""Collect Release measurements from built executables. Run from the repository root."""
import argparse
import csv
import io
import json
import os
import platform
import subprocess
from datetime import datetime, timezone
from pathlib import Path

parser = argparse.ArgumentParser()
parser.add_argument("--build", type=Path, default=Path("build"))
parser.add_argument("--out", type=Path, default=Path("results"))
parser.add_argument("--large", action="store_true", help="also time 1M, 5M and 10M requests")
args = parser.parse_args()
args.out.mkdir(parents=True, exist_ok=True)
suffix = ".exe" if os.name == "nt" else ""
build = args.build.resolve()
entries = {}
for line in (build / "CMakeCache.txt").read_text().splitlines():
    if ":" in line and "=" in line and not line.startswith(("//", "#")):
        name, value = line.split("=", 1)
        entries[name.split(":")[0]] = value
if entries.get("CMAKE_BUILD_TYPE") != "Release":
    parser.error("choose a single-configuration Release build")
compiler = entries["CMAKE_CXX_COMPILER"]
cpu = platform.processor()
if os.name == "nt":
    import winreg
    with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DESCRIPTION\System\CentralProcessor\0") as key:
        cpu = winreg.QueryValueEx(key, "ProcessorNameString")[0]
elif Path("/proc/cpuinfo").exists():
    cpu = next((s.split(":", 1)[1].strip() for s in Path("/proc/cpuinfo").read_text().splitlines() if s.startswith("model name")), cpu)
metadata = {"cpu": cpu, "os": platform.platform(), "compiler": subprocess.check_output([compiler, "--version"], text=True).splitlines()[0],
            "flags": (entries.get("CMAKE_CXX_FLAGS", "") + " " + entries["CMAKE_CXX_FLAGS_RELEASE"]).strip(),
            "seed": 42, "timer": "steady_clock", "repeats": 3, "concurrent_jobs": 1, "commands": []}
rows = []
metadata["measured_utc"] = datetime.now(timezone.utc).isoformat()
revision = subprocess.run(["git", "rev-parse", "HEAD"], capture_output=True, text=True)
if revision.returncode == 0:
    metadata["source_commit"] = revision.stdout.strip()
def collect(series, *options, count=100000):
    command = ["--benchmark", "--format", "csv", "--seed", "42", "--repeats", "3", "--accesses", str(count), *map(str, options)]
    metadata["commands"].append(["cache_simulator", *command])
    data = subprocess.check_output([build / ("cache_simulator" + suffix), *command], text=True)
    for row in csv.DictReader(io.StringIO(data)):
        rows.append({"series": series, **row})

collect("baseline", "--workload", "mixed", "--baseline")
collect("policies", "--workload", "mixed", "--compare-policies")
for size in (4096, 8192, 16384, 32768, 65536, 131072):
    collect("sizes", "--cache-size", size)
for ways in (1, 2, 4, 8, 16):
    collect("associativity", "--cache-size", 32768, "--associativity", ways, "--workload", "conflict")
for workload in ("sequential", "random", "strided", "temporal", "spatial", "conflict", "mixed", "pointer",
                 "row", "column", "streaming", "market-data", "order-book", "instruments", "messages"):
    collect("hierarchy", "--hierarchy", "--workload", workload)
for write in ("wb", "wt"):
    collect("writes", "--flush", "--write", write)
if args.large:
    for count in (1000000, 5000000, 10000000):
        collect("scale", count=count)
with (args.out / "simulation.csv").open("w", newline="") as file:
    writer = csv.DictWriter(file, rows[0].keys())
    writer.writeheader()
    writer.writerows(rows)
for exe, filename in (("lookup_bench", "lookup.csv"), ("hardware_bench", "hardware.csv"),
                      ("overhead_bench", "overheads.csv")):
    data = subprocess.check_output([build / (exe + suffix)], text=True)
    (args.out / filename).write_text(data)
    metadata["commands"].append([exe])
(args.out / "metadata.json").write_text(json.dumps(metadata, indent=2) + "\n")
