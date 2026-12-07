# Measuring the simulator and the host

## Reproduce the measurements

Build with CMake in Release mode. From the repository root, collect the suite and regenerate the plots.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
python scripts/collect.py --build build --large
python -m pip install matplotlib
python scripts/plot.py
```

The collector uses only the Python standard library. The plotting step requires Matplotlib. `--large` adds 1M, 5M and 10M mixed-request cases. Each row of `results/simulation.csv` identifies the seed, engine, level, complete level geometry, workload and number of repetitions. Rows from the same hierarchy repeat the machine-wide totals. Read those totals once per configuration. `results/metadata.json` records the exact invocation list and build environment.

The simulator pre-generates or parses the trace once. The benchmark performs one untimed warm-up, then times three complete replays by default. Every replay starts with an empty model. Construction, trace generation, parsing, flush, formatting and teardown fall outside the interval. Allocations triggered by a new block during replay remain inside it. The reported seconds are the nearest-rank median of whole-run wall times. Throughput and mean ns/access derive from that same median.

A separate pass times consecutive batches of 256 requests. Each sample is elapsed nanoseconds divided by batch length. The last partial batch is excluded unless the entire trace fits in one batch. The percentiles summarize these batch means. Small traces give few samples. A reported zero timing field in simulation-only mode means timing was disabled. Peak memory is a process high-water mark, including trace, libraries, allocator state and other jobs in the process. Zero means the host API supplied no value.

For the reference comparison, the executable checks every final counter before timing either engine. The reference implements the corrected single-level model. The historical demo uses a different miss definition and supports only two built-in traces. Its demo results were replayed separately. Running independent jobs concurrently preserves functional results but changes resource contention. Use `--jobs 1` for comparable wall times.

## Host experiments

`hardware_bench` traverses six working-set sizes. Each kernel runs once to warm up and five times for timing. The output includes a checksum consumed outside the loop. Row and column kernels visit identical values in different orders. Random indexing reads a second index array with the same element count as the data. Pointer chasing follows one shuffled cycle and each load supplies the index of the next. The data-byte column describes the primary array. Core affinity, frequency, interrupts and system load were uncontrolled in the recorded Windows run.

`lookup_bench` asks identical random queries of a single set, with roughly half missing. It compares an array of line records, a compact array of tags, padded records and a hash index. Every implementation checks its checksum against the query generator. Setup and index maintenance fall outside the interval. The experiment measures a lookup cost, so a win here alone cannot establish a faster end-to-end replacement policy.

`overhead_bench` measures list-node allocation versus recycling, mixed versus ordered queries over identical keys, and two threads incrementing either adjacent or separated relaxed atomic counters. Ordering also changes instruction execution behavior. A branch-miss counter would be needed to attribute the timing change to prediction. Thread placement affects the sharing experiment. The production runner keeps mutable per-access state private and publishes each result once.

## Linux profiling

Run these on a Linux host with permitted PMU access. Keep the compiler, machine and seed with each result. These commands include process setup. Sample profiles or use the benchmark's steady-clock timings to narrow the interval.

```sh
cmake -S . -B build-prof -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build-prof --parallel
perf stat -r 5 -e cycles,instructions,cache-references,cache-misses,branches,branch-misses -- ./build-prof/cache_simulator --workload mixed --accesses 10000000 --quiet
perf record -g --call-graph dwarf -- ./build-prof/cache_simulator --workload mixed --accesses 10000000 --quiet
perf report --stdio
valgrind --tool=cachegrind --branch-sim=yes ./build-prof/cache_simulator --workload mixed --accesses 100000 --quiet
valgrind --leak-check=full --error-exitcode=1 ./build-prof/cache_tests differential
```

Divide instructions by cycles for IPC. Generic cache events map to processor-specific hardware events. Cachegrind models the running simulator's instruction and data streams. Neither source of host events counts the simulated architecture's cache misses.

## Sanitizers

```sh
cmake -S . -B build-san -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=clang++ -DSANITIZER=address,undefined
cmake --build build-san --parallel
UBSAN_OPTIONS=halt_on_error=1 ctest --test-dir build-san --output-on-failure
cmake -S . -B build-tsan -DCMAKE_BUILD_TYPE=Debug -DCMAKE_CXX_COMPILER=g++ -DSANITIZER=thread
cmake --build build-tsan --parallel
ctest --test-dir build-tsan --output-on-failure
```

Local verification used Clang with ASan and UBSan on Windows. The host denied WSL access; Linux perf, Cachegrind, Valgrind leak checking and TSan were unexecuted here. The CI workflow defines Linux GCC, Clang and sanitizer jobs. Their status must be checked on GitHub after publication.
