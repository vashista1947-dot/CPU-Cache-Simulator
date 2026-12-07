# Reading the simulator

Start with the seven operations in `traces/sample.trace`. Follow one request from the CLI through `Hierarchy::access`, `transfer`, `probe`, `Shadow::observe`, and `Level::touch`. Read the benchmark runner last.

| File | Responsibility | Time and storage |
|---|---|---|
| `include/cache/model.hpp` | Value types for geometry, operations, decoded addresses, lines, counters and hierarchy ownership | One contiguous line array per level |
| `src/level.cpp` | Validates geometry, decodes addresses, selects a victim, updates replacement metadata and the 3C shadow | O(W) real tag scan, expected O(1) shadow update |
| `src/hierarchy.cpp` | Splits ranges at lower-level boundaries, handles dirty victims, fills, bypass and flush | O(sum of ways scanned by all generated probes) per request |
| `include/cache/reference.hpp`, `src/reference.cpp` | Independent single-level LRU oracle using MRU-first vectors and ordered first-touch tracking | O(W + C + log D) per request |
| `src/trace.cpp` | Strict line parser and deterministic workload generators | O(input characters) parsing, O(N) generation plus a fixed permutation for pointer chasing |
| `src/main.cpp` | Command validation, comparison jobs, human output and per-level CSV/JSON rows | O(N) materialized trace, O(jobs × levels) result rows |
| `benchmarks/runner.cpp` | Fresh simulators, median and batch timing, immutable trace sharing and job scheduling | O(N × passes) accesses per job |
| `benchmarks/hardware.cpp` | Measures host array traversal and dependent-load cycles | O(array size) per timed pass |
| `benchmarks/lookup.cpp`, `benchmarks/overheads.cpp` | Isolate layout, alignment, hashing, query order, node reuse and shared cache-line writes | Five timed trials after warm-up |
| `tests/model_tests.cpp`, `tests/cli.cmake` | Hand-computed traces, differential checks after every operation, and CLI output assertions | Ten model/runner groups and four CLI tests in CTest |

W is associativity, C is the number of physical lines at one level, D is the number of distinct blocks observed there, and N is the trace length. A hierarchy probe can trigger several child probes. A line fill may span multiple smaller lines at the next level. In that case even three levels do not imply a maximum of three lookups per CPU operation.

## Address decoding

Divide a byte address by line size to get a unique block number. Take the block modulo the number of sets for the set index, then divide by that count for the tag. The code stores the full block ID, which also makes reconstructing an evicted line's base address straightforward. Power-of-two dimensions use precomputed shifts and masks. The fallback supports odd sizes and ways when the capacity fits complete sets. At the top of the 64-bit space a final partial addressable line transfers only the remaining bytes.

## What happens on a miss

1. Charge the level's lookup latency, look for a valid matching block and update the local shadow on every probe.
2. A no-write-allocate store miss forwards the bytes and returns. Otherwise use the first invalid way or select a policy victim.
3. Propagate a dirty victim before fetching the incoming line. The victim's block ID determines its destination.
4. A full-line internal write supplies its own contents. A partial-line write-allocate miss needs a read to preserve untouched bytes.
5. Install the new block and update replacement state. Write-back marks it dirty. Write-through forwards exactly the incoming bytes.

Each recursive call goes strictly down the hierarchy. There are no upper-level invalidations or recursive calls into an active level. Spans into a level's line array stay valid because the array's size is fixed after construction.

## Which hit counts

A CPU demand carries its original byte address. If a line fill splits, only the fragment containing that byte carries demand attribution. Other fragments and dirty writebacks still incur lookup and RAM costs. After a hit, maintenance traffic proceeds without demand attribution. This gives at most one serving cache level per CPU request. The global hit rates sum to the overall rate. A lower level may have many more probes than demand requests.

## Following the two LRU implementations

The reference searches a vector shadow from newest to oldest and rotates the touched block to its front. A separate ordered set answers whether a block has ever occurred. The optimized shadow hashes a block to a list iterator. A hit splices that node to the front. On full-shadow replacement it reuses both the list node and the extracted hash node. The seen set can still grow with distinct blocks. Exact cold-miss classification requires remembering first touches.

The real cache uses flat storage indexed by `set * ways + way`. Its timestamp selects the oldest eligible line. No tree traversal or virtual policy call is required in ordinary tag lookup. The PLRU tree uses one byte per internal node for simple indexing. A line carries both stamp and frequency fields even when a chosen policy ignores them. The lookup experiment measures this memory-layout trade-off separately.

## Reproducing the original demo

Use `--cache-size 1024 --associativity 2 --trace traces/sample.trace` with each write policy. For the four-capacity chart, use `--sweep --associativity 2 --trace traces/sweep.trace`. The original seven operations give two hits, four compulsory misses and one conflict miss under both write policies. The pre-flush RAM-write counts are one for write-back and two for write-through.

## Engineering audit of the starting commit

The old program used signed `1 << bits`, multiplied dimensions before dividing, accepted zero divisors and truncated logarithms for non-power-of-two dimensions. Those patterns risked undefined shifts, unsigned multiplication wrap, division by zero, or indexing the wrong set. Signed statistics could overflow and per-set 32-bit LRU clocks could wrap. The constructor allocated per set, while the repeated-miss path could traverse the whole cache. The ordered set of seen blocks only identified first touches. There were no executable tests, RAM reads, byte counts, dirty drain, external traces or independent timing harness.

The replacement uses checked 64-bit cumulative counters. Frequency saturates to preserve deterministic LFU ties at the representable limit. An overflow stops the run with an error. Printed totals are produced only after a completed run. Very large valid geometries still require enough physical memory for the line and shadow metadata.
