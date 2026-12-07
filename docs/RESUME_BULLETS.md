# CPU Cache and Memory Hierarchy Simulator | C++20, CMake, Performance Engineering

- Built a trace-driven C++20 simulator with three independently configurable cache levels, five replacement policies and byte-level accounting for fills, evictions and writebacks.
- Improved throughput from 2.87M to 7.52M accesses/s against a counter-verified LRU reference on 100,000 synthetic mixed requests, and benchmarked traces up to 10M requests on an Intel Core i5-1235U.
- Verified cache behavior with 54,000 randomized stepwise comparisons across 108 LRU configurations and 14 passing CTest entries in both Release and ASan/UBSan builds.

The throughput comparison used Windows 11, Clang 23.1.7, `-O3 -DNDEBUG`, seed 42, a single benchmark job and the median of three timed runs. The [measurements](../results/simulation.csv) and [methodology](PROFILING.md) provide the interview context.
