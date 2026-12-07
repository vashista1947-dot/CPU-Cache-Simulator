#include "cache/bench.hpp"
#include "cache/reference.hpp"
#include "cache/trace.hpp"
#include <array>
#include <iostream>
#include <sstream>
using namespace cache;
namespace {
int checks = 0;
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        ++checks;                                                                                  \
        if (!(x))                                                                                  \
            throw std::logic_error(std::string(#x) + " at line " + std::to_string(__LINE__));      \
    } while (false)
template <class F> void rejected(F f) {
    bool threw = false;
    try {
        f();
    } catch (const std::exception &) {
        threw = true;
    }
    CHECK(threw);
}
Hierarchy make(std::initializer_list<Config> cs) {
    return Hierarchy(std::span(cs.begin(), cs.size()));
}
void read(Hierarchy &h, std::initializer_list<U> seq) {
    for (auto a : seq)
        h.access({a, false});
}
auto &stats(const Hierarchy &h) { return h.levels()[0].stats; }
void geometry() {
    for (auto c : {Config{0, 1, 1}, Config{1, 0, 1}, Config{1, 1, 0}, Config{12, 5, 2},
                   Config{16, 4, 3}, Config{6, 1, 3, 1, Policy::plru}})
        rejected([&] { c.validate(); });
    for (auto c :
         {Config{90, 5, 3}, Config{64, 4, 2}, Config{7, 7, 1}, Config{U{1} << 63, U{1} << 63, 1}}) {
        Decoder decode(c);
        for (U a : std::array<U, 5>{0, 17, 31, U{1} << 45, max_u}) {
            auto d = decode(a);
            CHECK(d.block == a / c.line && d.offset == a % c.line);
            CHECK(d.set == d.block % (c.capacity / c.line / c.ways));
            CHECK(d.tag == d.block / (c.capacity / c.line / c.ways));
        }
    }
    rejected([] { make({}); });
    rejected([] { make({{}, {}, {}, {}}); });
}
void organizations() {
    for (auto ways : {1, 2, 4}) {
        auto h = make({{4, 1, static_cast<U>(ways)}});
        read(h, {0, 1, 2, 3, 0, 1, 2, 3});
        CHECK(stats(h).read_hits == 4 && stats(h).compulsory == 4);
    }
}
void classification() {
    auto h = make({{2, 1, 1}});
    read(h, {1, 0, 2, 0}); // cache full, but 0 still in two-entry FA LRU
    CHECK(stats(h).compulsory == 3 && stats(h).conflict == 1 && !stats(h).capacity);
    auto k = make({{2, 1, 1}});
    read(k, {0, 2, 1, 0});
    CHECK(stats(k).capacity == 1 && stats(k).conflict == 0);
    auto j = make({{2, 1, 1}});
    read(j, {0, 1, 0, 2, 0}); // hit must refresh shadow before block 2
    CHECK(stats(j).conflict == 1);
}
void policies() {
    auto outcome = [](Policy p, std::initializer_list<U> seq, U probe, U ways) {
        auto h = make({{ways, 1, ways, 1, p}});
        read(h, seq);
        auto before = stats(h).read_hits;
        read(h, {probe});
        return stats(h).read_hits != before;
    };
    CHECK(outcome(Policy::lru, {0, 1, 0, 2}, 0, 2));
    CHECK(!outcome(Policy::fifo, {0, 1, 0, 2}, 0, 2));
    CHECK(outcome(Policy::lfu, {0, 0, 0, 1, 2}, 0, 2));
    CHECK(!outcome(Policy::lfu, {0, 1, 2}, 0, 2));
    CHECK(!outcome(Policy::plru, {0, 1, 2, 3, 0, 4}, 2, 4));
    CHECK(outcome(Policy::plru, {0, 1, 2, 3, 0, 4}, 1, 4));
    CHECK(!outcome(Policy::random, {0, 1, 2}, 0, 2)); // mt19937_64(42) first draw is even
    auto trace = generate("mixed", 5000, 23);
    Job job{{{16, 1, 4, 4, Policy::random}}};
    CHECK(run(job, trace, 0).levels == run(job, trace, 0).levels);
}
void writes() {
    for (auto write : {Write::back, Write::through})
        for (auto alloc : {Allocate::yes, Allocate::no}) {
            auto h = make({{8, 8, 1, 4, Policy::lru, write, alloc}});
            h.access({0, true});
            read(h, {0});
            h.access({1, true});
            read(h, {8});
            auto t = h.totals();
            auto s = stats(h);
            CHECK(t.reads == 2 && t.bytes_read == 16 && s.fills == 2);
            CHECK(s.write_hits == 1 && s.write_misses == 1);
            CHECK(s.dirty_evictions == (write == Write::back) &&
                  s.clean_evictions == (write == Write::through));
            CHECK(t.bytes_written == (write == Write::through ? 2u : 8u + (alloc == Allocate::no)));
        }
    auto h = make({{4, 4, 1}});
    h.access({3, true});
    CHECK(!h.totals().writes);
    h.flush();
    h.flush();
    read(h, {3});
    CHECK(h.totals().writes == 1 && h.totals().flush_cycles == 200 && stats(h).flush_writes == 1 &&
          stats(h).read_hits == 1);
}
void hierarchy() {
    auto h = make({{4, 4, 1, 4}, {8, 4, 1, 12}, {16, 4, 1, 40}});
    read(h, {0, 4, 0, 8, 0}); // block 0 survives in L3 after block 2 displaces it in L2
    CHECK(h.totals().reads == 3 && h.levels()[1].stats.demand_hits == 1 &&
          h.levels()[2].stats.demand_hits == 1);
    CHECK(h.totals().cycles == 5 * 4 + 5 * 12 + 4 * 40 + 3 * 200);
    auto w = make({{4, 4, 1, 1}, {4, 4, 1, 2}});
    w.access({0, true});
    w.access({4, true});
    w.flush();
    CHECK(w.totals().bytes_read == 8 && w.totals().bytes_written == 8);
    CHECK(w.levels()[1].stats.write_hits == 2 && w.levels()[1].stats.dirty_evictions == 1);
    auto split = make({{6, 6, 1, 1}, {12, 2, 1, 2}});
    split.access({5, true});
    split.flush();
    CHECK(split.totals().reads == 3 && split.totals().writes == 3 &&
          split.totals().bytes_written == 6);
    CHECK(split.levels()[1].stats.demand_misses == 1 && split.levels()[1].stats.read_misses == 3);
    auto partial = make({{2, 2, 1}, {4, 4, 1}});
    partial.access({0, true});
    read(partial, {4});
    partial.flush();
    CHECK(partial.totals().bytes_written == 4 && partial.totals().bytes_read == 8);
    CHECK(partial.levels()[1].stats.fill_probes == 2 &&
          partial.levels()[1].stats.writeback_probes == 1);
    auto bypass = make({{4, 4, 1, 4, Policy::lru, Write::back, Allocate::no}, {8, 4, 1}});
    bypass.access({1, true});
    bypass.access({1, true});
    CHECK(stats(bypass).fills == 0 && bypass.levels()[1].stats.demand_hits == 1 &&
          bypass.totals().reads == 1);
    CHECK(bypass.levels()[1].stats.forwarded_stores == 2);
    auto small_lower = make({{8, 4, 1}, {4, 4, 1}});
    small_lower.access({0, true});
    read(small_lower, {4, 0});
    small_lower.flush();
    CHECK(stats(small_lower).read_hits == 1 && small_lower.totals().reads == 2);
    CHECK(small_lower.levels()[1].stats.write_misses == 1 &&
          small_lower.totals().bytes_written == 4);
}
void boundary() {
    auto h = make({{15, 5, 1}});
    h.access({max_u, true});
    h.flush();
    CHECK(h.totals().bytes_written == 1 && h.totals().bytes_read == 1);
    read(h, {0, U{1} << 32, 0});
    CHECK(stats(h).compulsory == 3);
    rejected([] {
        auto x = make({{1, 1, 1, max_u}});
        read(x, {0});
    });
}
void trace() {
    std::istringstream ok(" # comment\nW 0XfF # last byte\nR ffffffffffffffff\n");
    auto a = parse(ok);
    CHECK(a.size() == 2 && a[0].address == 255 && a[0].write && a[1].address == max_u);
    for (auto bad : {"R", "X 1", "R -1", "W 0x", "R 1G", "R 10000000000000000", "W A extra"}) {
        rejected([&] {
            std::istringstream input(bad);
            parse(input);
        });
    }
    for (auto w : workloads) {
        CHECK(generate(w, 1000, 7) == generate(w, 1000, 7));
        CHECK(generate(w, 0, 42).empty());
    }
    rejected([] { generate("typo", 0, 0); });
    rejected([] { generate("streaming", max_u / 64 + 2, 42); });
    auto h = make({{}});
    CHECK(h.totals() == Totals{});
}
void differential() {
    std::mt19937_64 rng(1147);
    for (auto line : {1, 3, 16})
        for (auto sets : {1, 3, 8})
            for (auto ways : {1, 2, 5})
                for (auto w : {Write::back, Write::through})
                    for (auto a : {Allocate::yes, Allocate::no}) {
                        Config c{static_cast<U>(line * sets * ways),
                                 static_cast<U>(line),
                                 static_cast<U>(ways),
                                 4,
                                 Policy::lru,
                                 w,
                                 a};
                        auto h = make({c});
                        Reference r(c, 200);
                        for (int i = 0; i < 500; ++i) {
                            Access op{(i % 29 == 0 ? max_u - 256 : 0) + rng() % 256,
                                      (rng() & 1) != 0};
                            h.access(op);
                            r.access(op);
                            if (i % 71 == 0) {
                                h.flush();
                                r.flush();
                            }
                            CHECK(stats(h) == r.stats && h.totals() == r.total);
                        }
                    }
}
void parallel() {
    std::vector<Job> jobs;
    for (auto p : {Policy::lru, Policy::fifo, Policy::lfu, Policy::random, Policy::plru})
        jobs.push_back({{{512, 16, 4, 4, p}}});
    auto t = generate("mixed", 500, 33);
    auto a = run_jobs(jobs, t, 1, 1), b = run_jobs(jobs, t, 1, 4);
    for (std::size_t i = 0; i < a.size(); ++i)
        CHECK(a[i].levels == b[i].levels && a[i].total == b[i].total);
    jobs.back().configs[0].ways = 0;
    rejected([&] { run_jobs(jobs, t, 0, 4); });
}
} // namespace
int main(int argc, char **argv) try {
    if (argc != 2)
        return 2;
    const std::pair<std::string_view, void (*)()> groups[] = {{"geometry", geometry},
                                                              {"organizations", organizations},
                                                              {"classification", classification},
                                                              {"policies", policies},
                                                              {"writes", writes},
                                                              {"hierarchy", hierarchy},
                                                              {"boundary", boundary},
                                                              {"trace", trace},
                                                              {"differential", differential},
                                                              {"parallel", parallel}};
    for (auto [name, f] : groups)
        if (name == argv[1]) {
            f();
            std::cout << name << ": " << checks << " checks\n";
            return 0;
        }
    return 2;
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
