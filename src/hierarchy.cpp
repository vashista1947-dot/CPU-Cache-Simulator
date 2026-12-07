#include "cache/model.hpp"
namespace cache {
Hierarchy::Hierarchy(std::span<const Config> configs, U ram_latency, U seed)
    : ram_latency_(ram_latency) {
    if (configs.empty() || configs.size() > 3)
        throw std::invalid_argument("choose one to three levels");
    for (auto &c : configs)
        c.validate();
    levels_.reserve(configs.size());
    for (auto &c : configs)
        levels_.emplace_back(c, seed++);
}
void Hierarchy::access(Access a) {
    add(total_.requests);
    transfer(0, a.address, 1, a.write ? Operation::write : Operation::read, a.address);
}
void Hierarchy::transfer(std::size_t depth, U start, U bytes, Operation op,
                         std::optional<U> demand) {
    if (depth == levels_.size()) {
        bool write = op != Operation::read && op != Operation::fill;
        add(write ? total_.writes : total_.reads);
        add(write ? total_.bytes_written : total_.bytes_read, bytes);
        add(total_.cycles, ram_latency_);
        return;
    }
    auto &level = levels_[depth];
    while (bytes) {
        auto decoded = level.decode(start);
        U part = std::min(bytes, level.config.line - decoded.offset);
        bool primary = demand && *demand >= start && *demand - start < part;
        probe(depth, decoded, start, part, op, primary ? demand : std::nullopt);
        bytes -= part;
        if (bytes)
            start += part;
    }
}
void Hierarchy::writeback(std::size_t depth, Line &l) {
    U line = levels_[depth].config.line, base = l.block * line;
    transfer(depth + 1, base, extent(base, line), Operation::writeback, std::nullopt);
    l.dirty = false;
}
void Hierarchy::probe(std::size_t depth, Address decoded, U address, U bytes, Operation op,
                      std::optional<U> demand) {
    auto &level = levels_[depth];
    auto &c = level.config;
    auto &s = level.stats;
    auto [block, set, tag, offset] = decoded;
    (void)tag;
    if (op == Operation::fill)
        add(s.fill_probes);
    if (op == Operation::store)
        add(s.forwarded_stores);
    if (op == Operation::writeback)
        add(s.writeback_probes);
    bool write = op != Operation::read && op != Operation::fill;
    auto outbound = op == Operation::writeback ? op : Operation::store;
    auto ways = level.ways(set);
    auto it = std::find_if(ways.begin(), ways.end(),
                           [block](auto &l) { return l.valid && l.block == block; });
    bool hit = it != ways.end();
    add(total_.cycles, c.latency);
    if (write)
        add(hit ? s.write_hits : s.write_misses);
    else
        add(hit ? s.read_hits : s.read_misses);
    if (demand)
        add(hit ? s.demand_hits : s.demand_misses);
    level.shadow.observe(block, !hit, s);
    if (!hit && write && c.allocate == Allocate::no) {
        transfer(depth + 1, address, bytes, outbound, demand);
        return;
    }
    std::size_t way;
    if (!hit) {
        way = level.victim(set, ways);
        auto &victim = ways[way];
        if (victim.valid) {
            add(victim.dirty ? s.dirty_evictions : s.clean_evictions);
            if (victim.dirty)
                writeback(depth, victim);
        }
        U base = address - offset, length = extent(base, c.line);
        // A full-line internal write supplies every byte without a read for ownership.
        if (!write || bytes != length || demand)
            transfer(depth + 1, base, length, Operation::fill, demand);
        victim = Line{block, 0, 0, true, false};
        add(s.fills);
    } else {
        way = static_cast<std::size_t>(it - ways.begin());
    }
    level.touch(set, way, !hit);
    if (write) {
        if (c.write == Write::back)
            ways[way].dirty = true;
        else
            transfer(depth + 1, address, bytes, outbound, std::nullopt);
    }
}
void Hierarchy::flush() {
    U before = total_.cycles;
    for (std::size_t depth = 0; depth < levels_.size(); ++depth) {
        for (auto &l : levels_[depth].lines()) {
            if (l.valid && l.dirty) {
                writeback(depth, l);
                add(levels_[depth].stats.flush_writes);
            }
        }
    }
    add(total_.flushes);
    add(total_.flush_cycles, total_.cycles - before);
}
} // namespace cache
