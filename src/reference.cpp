#include "cache/reference.hpp"
namespace cache {
Reference::Reference(Config c, U ram) : c_(c), ram_(ram) {
    c.validate();
    if (c.policy != Policy::lru)
        throw std::invalid_argument("reference requires LRU");
    sets_.resize(c.capacity / c.line / c.ways);
}
void Reference::access(Access a) {
    U b = a.address / c_.line;
    auto &set = sets_[b % sets_.size()];
    auto slot = std::find_if(set.begin(), set.end(), [b](auto e) { return e.block == b; });
    bool hit = slot != set.end();
    auto old = std::find(shadow_.begin(), shadow_.end(), b);
    bool fresh = seen_.insert(b).second;
    if (!hit)
        add(fresh ? stats.compulsory : old == shadow_.end() ? stats.capacity : stats.conflict);
    if (old != shadow_.end())
        shadow_.erase(old);
    else if (shadow_.size() == c_.capacity / c_.line)
        shadow_.pop_back();
    shadow_.insert(shadow_.begin(), b);
    add(total.requests);
    add(total.cycles, c_.latency);
    add(hit ? stats.demand_hits : stats.demand_misses);
    if (a.write)
        add(hit ? stats.write_hits : stats.write_misses);
    else
        add(hit ? stats.read_hits : stats.read_misses);
    bool bypass = !hit && a.write && c_.allocate == Allocate::no;
    if (a.write && (bypass || c_.write == Write::through)) {
        add(total.writes);
        add(total.bytes_written);
        add(total.cycles, ram_);
    }
    if (bypass)
        return;
    bool dirty = a.write && c_.write == Write::back;
    if (hit) {
        dirty |= slot->dirty;
        set.erase(slot);
    } else {
        add(stats.fills);
        add(total.reads);
        add(total.cycles, ram_);
        add(total.bytes_read, extent(b * c_.line, c_.line));
        if (set.size() == c_.ways) {
            auto evicted = set.back();
            set.pop_back();
            add(evicted.dirty ? stats.dirty_evictions : stats.clean_evictions);
            if (evicted.dirty) {
                add(total.writes);
                add(total.cycles, ram_);
                add(total.bytes_written, extent(evicted.block * c_.line, c_.line));
            }
        }
    }
    set.insert(set.begin(), {b, dirty});
}
void Reference::flush() {
    add(total.flushes);
    for (auto &set : sets_)
        for (auto &line : set)
            if (line.dirty) {
                line.dirty = false;
                add(stats.flush_writes);
                add(total.writes);
                add(total.cycles, ram_);
                add(total.flush_cycles, ram_);
                add(total.bytes_written, extent(line.block * c_.line, c_.line));
            }
}
} // namespace cache
