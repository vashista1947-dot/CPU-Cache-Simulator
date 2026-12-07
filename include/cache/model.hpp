#pragma once
#include <algorithm>
#include <bit>
#include <cstdint>
#include <limits>
#include <list>
#include <optional>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace cache {
using U = std::uint64_t;
constexpr U max_u = std::numeric_limits<U>::max();
inline void add(U &value, U increment = 1) {
    if (increment > max_u - value)
        throw std::overflow_error("statistics overflow");
    value += increment;
}
enum class Policy { lru, fifo, lfu, random, plru };
enum class Write { back, through };
enum class Allocate { yes, no };
struct Config {
    U capacity = 32768, line = 64, ways = 8, latency = 4;
    Policy policy = Policy::lru;
    Write write = Write::back;
    Allocate allocate = Allocate::yes;
    void validate() const;
};
struct Access {
    U address;
    bool write;
    bool operator==(const Access &) const = default;
};
struct Address {
    U block, set, tag, offset;
};
class Decoder {
    U line_, sets_;
    int line_shift_, set_shift_;

  public:
    explicit Decoder(const Config &);
    Address operator()(U address) const;
};
struct Stats {
    U read_hits{}, read_misses{}, write_hits{}, write_misses{}; // all probes
    U demand_hits{}, demand_misses{}, compulsory{}, capacity{}, conflict{};
    U fill_probes{}, forwarded_stores{}, writeback_probes{};
    U fills{}, dirty_evictions{}, clean_evictions{}, flush_writes{};
    bool operator==(const Stats &) const = default;
};
struct Totals {
    U requests{}, reads{}, writes{}, bytes_read{}, bytes_written{}, cycles{}, flushes{},
        flush_cycles{};
    bool operator==(const Totals &) const = default;
};
class Shadow {
    std::size_t limit_;
    std::list<U> order_;
    std::unordered_map<U, std::list<U>::iterator> lookup_;
    std::unordered_set<U> seen_;

  public:
    explicit Shadow(std::size_t capacity) : limit_(capacity) {}
    Shadow(const Shadow &) = delete; // hash entries borrow iterators into this list
    Shadow(Shadow &&) = default;
    void observe(U block, bool miss, Stats &);
};
struct Line {
    U block{}, stamp{}, frequency{};
    bool valid{}, dirty{};
};
class Level {
    std::vector<Line> lines_;
    std::vector<unsigned char> tree_;
    std::mt19937_64 rng_;
    U clock_{};

  public:
    Config config;
    Decoder decode;
    Stats stats;
    Shadow shadow;
    Level(Config, U seed);
    Level(Level &&) = default;
    Level(const Level &) = delete;
    std::span<Line> ways(U set);
    std::size_t victim(U set, std::span<Line>);
    void touch(U set, std::size_t way, bool inserted);
    std::span<Line> lines() { return lines_; }
};
class Hierarchy {
    enum class Operation { read, write, fill, store, writeback };
    std::vector<Level> levels_;
    U ram_latency_;
    Totals total_;
    void transfer(std::size_t depth, U start, U bytes, Operation, std::optional<U> demand);
    void probe(std::size_t depth, Address decoded, U address, U bytes, Operation,
               std::optional<U> demand);
    void writeback(std::size_t depth, Line &);

  public:
    Hierarchy(std::span<const Config>, U ram_latency = 200, U seed = 42);
    void access(Access);
    void flush();
    const Totals &totals() const { return total_; }
    const auto &levels() const { return levels_; }
};
inline U extent(U base, U size) { return std::min(size - 1, max_u - base) + 1; }
} // namespace cache
