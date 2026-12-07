# Interview guide

## Dry run with a full-cache conflict

Consider a two-byte direct-mapped cache with one-byte lines. Its equally sized shadow is fully associative LRU. Start empty and read blocks 1, 0, 2, 0. Order the shadow from most to least recently used.

| Read | Real set | Real outcome | Shadow before | Shadow after | Real sets 0, 1 afterward |
|---:|---:|---|---|---|---|
| 1 | 1 | First touch, compulsory | empty | 1 | empty, 1 |
| 0 | 0 | First touch, compulsory | 1 | 0, 1 | 0, 1 |
| 2 | 0 | First touch, evict clean 0 | 0, 1 | 2, 0 | 2, 1 |
| 0 | 0 | Conflict, evict clean 2 | 2, 0 | 0, 2 | 0, 1 |

The last request misses although a fully associative cache of the same capacity would hit. With lookup latency 4 and RAM latency 200, these four reads cost 816 simulated cycles and fetch four bytes. Repeat with 0, 2, 1, 0 to see an actual capacity miss on the last request.

## Questions to work through

| # | Question | Answer |
|---:|---|---|
| 1 | What is a cache line? | The unit fetched and, for dirty write-back victims, written to the next level. A CPU request can touch one byte while a fill moves 64. |
| 2 | Why have several cache levels? | A small nearby store can serve frequent requests quickly. Larger downstream stores give more blocks a chance to avoid RAM. |
| 3 | How many sets are in default L1? | 32,768 / 64 / 8 gives 64 sets with eight lines in each. |
| 4 | Where does address 0x1040 map in default L1? | Its block is 65, offset 0, set 1, tag 1. The base is 4160. |
| 5 | When can masks replace division? | A power-of-two divisor gives low remainder bits and a shifted quotient. Each dimension is checked independently. |
| 6 | How does direct mapping differ from full associativity? | One way gives each block one possible slot. One set lets a block occupy any of the cache's lines. |
| 7 | Why keep valid bits? | A cold slot needs a state distinct from every legal block, including block zero. |
| 8 | What is spatial locality? | Nearby bytes are used close together in time. Eight adjacent eight-byte records can share a 64-byte fill. |
| 9 | What is temporal locality? | Recently used records are accessed again soon. The instruments workload repeatedly visits a small hot subset. |
| 10 | What is a compulsory miss? | The first observation of a block in that level's probe stream. A separate seen set survives eviction. |
| 11 | Why does fullness fail to identify capacity misses? | A full direct-mapped cache can evict a colliding block even when an equally sized fully associative LRU cache retains it. |
| 12 | Why update the shadow on hits? | A real hit changes the shadow's recency and can change the category of a later real miss. |
| 13 | Is the 3C attribution exact for FIFO? | The LRU shadow answers a counterfactual question. A FIFO miss classified as conflict may also be caused by replacement policy. |
| 14 | What does LRU minimize locally? | It evicts the line with the oldest last access. It cannot know which line will be needed farthest in the future. |
| 15 | When do FIFO and LRU disagree? | In a two-way set, access A, B, A, C. FIFO evicts A, while LRU evicts B. |
| 16 | How does LFU break ties? | The smaller count loses first. Equal counts use oldest touch. A new resident starts at one and evicted counts disappear. |
| 17 | How does tree PLRU work? | Internal decisions point toward the next victim subtree. A touch flips every decision on its path toward the opposite subtree. |
| 18 | Why seed random replacement? | A fixed engine and draw rule reproduce the same victim stream for a given ordered trace and geometry. |
| 19 | What does a dirty bit mean? | The resident line contains simulated writes that must propagate before its contents can be discarded. |
| 20 | What does write-through cost? | Every store reaching a resident line forwards the written range to the next level. RAM receives it only if it propagates through the remaining levels. |
| 21 | Can write-through and no-write-allocate be combined? | Yes. On a store miss the request bypasses that level. A later CPU read can still allocate there. |
| 22 | Why can a dirty eviction cost more bytes than one store? | Dirty tracking is per line. A single modified byte can cause an entire line to move on eviction. |
| 23 | Why flush from L1 toward RAM? | A dirty L1 line can dirty L2 during the flush. Visiting L2 afterward drains those writes as well. |
| 24 | What does non-inclusive mean here? | Levels evict independently. A lower-level eviction does not force an upper-level invalidation. |
| 25 | Can a full-line writeback miss avoid a RAM read? | Yes, if the receiving level allocates and the write covers the whole addressable line. A partial overwrite may need the old bytes. |
| 26 | How are unequal line sizes handled? | The receiving level splits incoming ranges at its own boundaries. Only the fragment covering the CPU byte continues demand attribution. |
| 27 | How do local and global hit rates differ? | L2 local hits divide by demand probes reaching L2. L2 global hits divide by all CPU requests. |
| 28 | How is AMAT computed? | Divide demand-stream cycles, including serialized eviction and fill work, by CPU requests. Subtract explicitly requested flush cycles first. |
| 29 | Why can AMAT exceed the simple weighted lookup formula? | Write-through, writebacks and split line fills can cause extra traffic and additional modeled cycles. |
| 30 | Why use contiguous line storage? | A scan touches adjacent ways and avoids per-set heap objects. The layout also makes position computation constant time. |
| 31 | What does RAII buy here? | Vectors, lists, streams and threads manage their own resources, including destruction on exceptions. |
| 32 | What lifetime does a span own? | It borrows an existing array. A set span is safe while the owning level and its fixed-size line storage remain alive. |
| 33 | Why hash the shadow? | An iterator lookup plus list splice usually takes constant time. A vector search and front insertion both scale with shadow size. |
| 34 | Why reuse nodes? | Rewriting an evicted node reduces allocator calls on a full-shadow replacement. Growing the seen set can still allocate. |
| 35 | Why benchmark structures of arrays? | A tags-only scan fetches fewer unused metadata bytes. A complete simulator must also update line state, so isolated lookup time covers only part of the work. |
| 36 | How can alignment hurt? | Padding every line can increase footprint and reduce the number of tags per physical cache line. It can help isolate frequently written per-thread data. |
| 37 | What is false sharing? | Independent writes to variables on one hardware cache line may move ownership between cores. The benchmark workers keep hot simulator counters private. |
| 38 | Where does branch prediction matter? | A tag scan exits early on a hit. The overhead experiment changes query order while retaining the same set of keys and comparison counts. |
| 39 | What can run in parallel? | Entire jobs share immutable trace bytes. A worker owns its simulator and writes a completed result into a distinct slot. |
| 40 | Why avoid locks inside access()? | Each model has one owner and must see requests in trace order. Adding a shared hot lock would introduce overhead without useful parallelism. |
| 41 | Why use steady_clock? | It measures elapsed durations with a monotonic clock. A median across repetitions limits the effect of an unusually slow run. |
| 42 | What do the tail percentiles represent? | The distribution of average processing times across timed batches of 256 requests. They cannot quantify the latency of a single store. |
| 43 | What would perf stat add? | Host instruction, cycle and branch/cache event counts, subject to CPU support and permissions. The simulated miss counters answer a different question. |
| 44 | What does the randomized oracle check? | Every level statistic and total for single-level LRU after each step, across geometries, write modes, high addresses and periodic flushes. |
| 45 | Why is pointer chasing relevant to trading software? | Dependent reads limit overlap and can stall the next lookup. Compact order or instrument records can change working-set behavior. Actual trading impact requires measuring the application. |
| 46 | What does the model leave out? | Instruction execution, coherence, physical address translation, hardware prefetching, overlap and out-of-order scheduling. |
| 47 | How would you validate a future optimization? | Freeze a seed and trace, compare all counters with an independent model, run sanitized tests, then benchmark equivalent work across several distributions. |
| 48 | What is the hardest result to generalize? | Host throughput depends on compiler, CPU, scheduling and trace distribution. Quote a result together with the workload, scale, build flags and machine. |
