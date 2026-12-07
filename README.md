# CPU Cache and Memory Hierarchy Simulator

A trace-driven C++20 simulator for studying how data layout, replacement and write policies change cache hits, RAM traffic and estimated access cost. A companion benchmark measures the time the host actually spends processing the trace. Synthetic market-data, instrument-record and order-book patterns make the experiments relevant to low-latency C++ work.

## Build and try it

Requires CMake 3.20+ and a C++20 standard library with `std::jthread` and `std::barrier`. The simulator and tests use the standard library plus platform APIs for peak process memory.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/cache_simulator --trace traces/sample.trace --cache-size 1024 --associativity 2
./build/cache_simulator --hierarchy --workload instruments --accesses 1000000
```

Windows with Ninja and LLVM-MinGW uses the same CMake commands and produces `.exe` files. Keep the toolchain's runtime DLL directory on PATH. With a multi-configuration generator, add `--config Release` to the build and `-C Release` to CTest. The results collector expects a single-configuration Release build.

## Architecture

```mermaid
flowchart LR
    T[Trace file or seeded generator] --> C[Ordered CPU byte requests]
    C --> L1[L1]
    L1 -->|fills and stores| L2[L2]
    L2 -->|fills and stores| L3[L3]
    L3 --> M[Main memory]
    L1 -. local probes .-> S1[FA LRU shadow]
    L2 -. local probes .-> S2[FA LRU shadow]
    L3 -. local probes .-> S3[FA LRU shadow]
```

| Default level | Capacity | Line | Ways | Lookup cycles |
|---|---:|---:|---:|---:|
| L1 | 32 KiB | 64 B | 8 | 4 |
| L2 | 256 KiB | 64 B | 8 | 12 |
| L3 | 8 MiB | 64 B | 16 | 40 |

Single-level L1 is the default. `--hierarchy` enables all three. RAM costs 200 cycles per transaction by default. These are illustrative simulation parameters. Each level is independently configurable, non-inclusive and write-allocate/write-back by default. Dirty evictions travel down before the incoming fill. A lower-level eviction leaves upper copies resident. Different line sizes are supported by splitting incoming ranges and merging partial stores through a line fetch when needed.

For capacity C, line length B and W ways there are C/B/W sets. A 64-bit byte address A maps to block A/B, set (A/B) modulo sets, and tag block/sets, using integer division. One way is direct-mapped. One set is fully associative. The decoder uses shifts and masks where applicable and supports other integral geometries.

## Replacement and miss classification

| Policy | On a hit | On replacement in a full set | Metadata and typical trade-off |
|---|---|---|---|
| LRU | Refresh timestamp, O(1) | Oldest touch, O(W) | One timestamp per line. Recency helps hot records but a stream can displace them. |
| FIFO | Leave insertion time alone, O(1) | Oldest insertion, O(W) | One timestamp per line. Cheap updates can discard a popular old line. |
| LFU | Increase frequency and refresh time, O(1) | Lowest frequency, then oldest touch, O(W) | Counter plus timestamp. Persistent popularity helps stable hot sets and adapts slowly to phase changes. |
| Random | No policy update | Seeded uniform way, expected O(1) after the empty-slot check | One generator per level. Useful as a reproducible policy baseline. |
| Tree PLRU | Change path bits, O(log W) | Follow the victim path, O(log W) after the empty-slot check | W−1 direction bytes per set. Approximates recency with power-of-two associativity. |

Every real tag lookup scans at most W ways and every miss checks for an invalid way. The physical line struct has common fields across policies. PLRU adds a separate contiguous tree array.

Each level tracks previously observed blocks and maintains an equally sized fully associative LRU shadow. A miss on a first observation is compulsory. A repeated real miss with a shadow hit is conflict. A repeated miss in both is capacity. Real hits, internal fills, stores and writebacks all update that level's shadow. The categories sum to **all local probe misses**. With non-LRU replacement or no-write-allocate, policy effects can appear in the conflict/capacity buckets. The classic 3C interpretation assumes LRU and allocation on misses.

## Run experiments

```sh
./build/cache_simulator --help
./build/cache_simulator --cache-size 32768 --line-size 64 --associativity 8 --policy lru --workload random --accesses 1000000
./build/cache_simulator --level 128,16,2,4,lru,wb,wa --level 768,48,4,12,fifo,wt,nwa --trace traces/sample.trace --format json
./build/cache_simulator --sweep --trace traces/sweep.trace
./build/cache_simulator --benchmark --baseline --workload mixed --accesses 100000 --seed 42 --format csv
./build/cache_simulator --compare-policies --benchmark --jobs 3 --repeats 3 --workload mixed
./build/cache_simulator --trace traces/sample.trace --write wt --allocate nwa --flush
```

A `--level` tuple supplies capacity bytes, line bytes, ways, lookup cycles, replacement, write policy and allocation policy in order. Repeat up to three times. `--ram-latency` controls main memory. `--format text|csv|json` selects output. Quiet mode suppresses human output and preserves machine-readable output. The four-size sweep reproduces the original ASCII chart with default two-way sets.

| Workload names | Access pattern |
|---|---|
| sequential, streaming, strided | Repeating contiguous eight-byte records, one fresh line per access, or a fixed 256-byte stride |
| random, mixed, conflict | Uniform blocks, random probes with roughly 25% writes, or 16 blocks spaced 4 KiB apart |
| temporal, spatial, pointer | Hot/cold mixture, bursts within a randomly chosen line, or a dependent permutation cycle |
| row, column | Opposite traversal orders over a 256 × 256 array of eight-byte elements |
| market-data, order-book, instruments, messages | Synthetic rotating record buffer, random book records with updates, hot instrument records, or streaming 32-byte message slots |

Each operation represents **one byte** at the chosen record address. A record stride describes layout, not a multi-byte operand size. The HFT-inspired traces contain synthetic addresses. External traces accept uppercase `R` or `W`, whitespace and a hexadecimal address with optional `0x`. Blank lines and `#` comments are allowed. Malformed input reports the line number.

## Read the output

The original seven-operation write-back demo produced this excerpt with a 1 KiB, two-way L1.

```text
Misses    compulsory=4  capacity=0  conflict=1
RAM       ram_reads=5  ram_accesses=6  ram_writes=1  ram_bytes_read=320  ram_bytes_written=64
Model     cycles=1228  flushes=0  flush_cycles=0  amat=175.428571429
```

The two write hits account for the other requests. Switching to write-through produces two one-byte RAM writes. The four original sweep points reproduce 0%, 31.25%, 56.25% and 56.25% hit rates.

Local demand hit rate divides by demands reaching that level. Global rate divides by all CPU requests. Overall rate sums global rates. Each lower-level fragment records its incoming traffic kind separately. Only the fragment containing the CPU-requested byte carries the demand. Thus a writeback can incur cycles and RAM traffic without adding a CPU demand. RAM reads, writes and byte totals include all propagated traffic.

By default the final dirty lines remain resident. `--flush` drains levels from L1 downward, retains valid lines, and reports the resulting traffic. AMAT equals (total cycles − explicit flush cycles) / CPU requests, with zero for an empty trace. Serialized demand-induced writebacks count toward AMAT. Target capacity, latency and RAM traffic refer to the modeled machine.

## Measured results

Intel Core i5-1235U, Windows 11, Clang 23.1.7, `-O3 -DNDEBUG`, seed 42, one benchmark job. Each row is the median of three timed runs after warm-up. The single-level mixed workload uses 1,024 candidate blocks, a 32 KiB eight-way LRU cache and write-back/write-allocate.

| Engine | CPU requests | Wall time | Million accesses/s | Modeled cycles/request |
|---|---:|---:|---:|---:|
| Corrected reference | 100,000 | 34.786 ms | 2.875 | 143.512 |
| Optimized | 100,000 | 13.304 ms | 7.517 | 143.512 |
| Optimized | 1,000,000 | 115.872 ms | 8.630 | 144.068 |
| Optimized | 5,000,000 | 589.933 ms | 8.476 | 144.044 |
| Optimized | 10,000,000 | 1.987 s | 5.034 | 144.016 |

The equivalent-model comparison gives **2.61× throughput** at 100,000 requests. Both engines reported 50,054 hits and 1,267,840 bytes written before flush. Their p99 batch means were 610.16 and 203.13 ns/access, respectively. This speed ratio is relative to the corrected reference built for differential testing. The historical seven-operation program was verified separately. The largest run peaked at 158.48 MiB for the entire process, including its resident trace.

![Six measured comparisons of simulated behavior and processing throughput](results/simulation.png)

With flush enabled on the same 100,000 requests, write-back moved 1,281,728 bytes to RAM and write-through moved 25,126. These synthetic stores modify just one byte each. Dirty evictions send full lines, so counting bytes and counting transactions can give different impressions of a policy.

## Host performance findings

- At eight ways, scanning line records took 9.22 ns/query and hash lookup took 14.33. At 256 ways, the same measurements were 116.16 and 11.86 ns/query. The default small sets use contiguous line records. Wide-set scans remain an identifiable cost.
- List-node recycling took 2.97 ns/operation versus 45.56 for removal and fresh allocation in the isolated queue experiment. The shadow reuses list and hash nodes once full.
- At 16 MiB, row traversal averaged 0.33 ns/load, column traversal 17.21, and a dependent pointer chain 158.40. The first two kernels produced the same checksum. These are elapsed times per element across a traversal, including any vectorization or overlap.
- The same tag queries in mixed and ordered sequences measured 7.83 and 1.48 ns/query. Adjacent and separated atomic counters measured 16.66 and 4.71 ns/increment in a two-thread test. Scheduling and hardware-event attribution were uncontrolled.

![Measured host traversals and tag lookup by working-set size](results/hardware.png)

The raw [simulation data](results/simulation.csv), [traversal timings](results/hardware.csv), [lookup timings](results/lookup.csv), [overhead experiments](results/overheads.csv) and [machine metadata](results/metadata.json) accompany the graphs.

## Verification and limitations

All 14 CTest entries passed locally in Release and in Debug with AddressSanitizer and UndefinedBehaviorSanitizer. Linux CI and host PMU measurements remain unverified. The test suite exercises odd and power-of-two dimensions, the maximum 64-bit address, cold and full-cache conflict misses, all replacement policies, all write-policy combinations, flush idempotence, unequal line sizes, non-inclusive eviction, demand attribution, malformed traces, empty inputs, overflow and serial/parallel equivalence. In 108 single-level LRU configurations, the differential test checks every statistic after each of 500 operations, including periodic flushes. The multilevel model has targeted deterministic tests; the independent oracle covers single-level LRU.

This architectural model serializes lookups and transfers. It omits instruction execution, virtual translation, coherence, prefetch, memory-level parallelism and data contents. It is unsuitable for cycle-accurate CPU or trading-latency predictions. Exact first-touch tracking grows with distinct blocks, and fair repeated benchmarks retain the entire trace in memory. Future extensions worth validating are streaming replay for one-pass studies, an independent multilevel oracle and a measured high-associativity lookup index.

## Repository guide

```text
include/cache/       model, trace, benchmark and reference interfaces
src/                 hierarchy, decoder, policies, oracle, generators and CLI
benchmarks/          timing runner and three host microbenchmarks
tests/               model tests, differential checks and CLI scenarios
traces/              both historical demo traces
scripts/             measurement collection and Matplotlib plotting
results/             measured CSV, environment metadata and graphs
docs/                profiling, source walkthrough, interview and resume material
.github/workflows/   Linux GCC, Clang and sanitizer build matrix
CMakeLists.txt       build and CTest entry point
```

Start with the [project walkthrough](docs/PROJECT_WALKTHROUGH.md), then use the [48-question interview guide](docs/INTERVIEW_GUIDE.md) to trace a miss by hand. Reproduction, Linux profiling and sanitizer commands are in the [profiling guide](docs/PROFILING.md). The [resume bullets](docs/RESUME_BULLETS.md) quote verified measurements.
