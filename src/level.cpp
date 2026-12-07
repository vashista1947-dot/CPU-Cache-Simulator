#include "cache/model.hpp"
namespace cache {
void Config::validate() const {
    if (!line || !ways || !capacity || capacity % line || (capacity / line) % ways)
        throw std::invalid_argument(
            "capacity must contain a positive integral number of complete sets");
    if (capacity / line > std::vector<Line>().max_size())
        throw std::length_error("too many cache lines");
    if (policy == Policy::plru && !std::has_single_bit(ways))
        throw std::invalid_argument("tree PLRU needs power-of-two associativity");
}
static int shift(U n) { return std::has_single_bit(n) ? std::countr_zero(n) : -1; }
Decoder::Decoder(const Config &c) {
    c.validate();
    line_ = c.line;
    sets_ = c.capacity / c.line / c.ways;
    line_shift_ = shift(line_);
    set_shift_ = shift(sets_);
}
Address Decoder::operator()(U address) const {
    U block = line_shift_ >= 0 ? address >> line_shift_ : address / line_;
    U offset = line_shift_ >= 0 ? address & (line_ - 1) : address % line_;
    U set = set_shift_ >= 0 ? block & (sets_ - 1) : block % sets_;
    U tag = set_shift_ >= 0 ? block >> set_shift_ : block / sets_;
    return {block, set, tag, offset};
}
void Shadow::observe(U block, bool miss, Stats &counters) {
    auto found = lookup_.find(block);
    if (found != lookup_.end()) {
        if (miss)
            add(counters.conflict);
        order_.splice(order_.begin(), order_, found->second);
        return;
    }
    bool first = seen_.insert(block).second;
    if (miss)
        add(first ? counters.compulsory : counters.capacity);
    if (order_.size() == limit_) {
        // Reuse both the hash node and list node when replacing an entry.
        auto node = lookup_.extract(order_.back());
        order_.splice(order_.begin(), order_, std::prev(order_.end()));
        order_.front() = block;
        node.key() = block;
        lookup_.insert(std::move(node));
    } else {
        order_.push_front(block);
        lookup_.emplace(block, order_.begin());
    }
}
Level::Level(Config c, U seed) : rng_(seed), config(c), decode(c), shadow(c.capacity / c.line) {
    lines_.resize(c.capacity / c.line);
    if (c.policy == Policy::plru)
        tree_.resize(lines_.size() - lines_.size() / c.ways);
}
std::span<Line> Level::ways(U set) {
    return std::span(lines_).subspan(set * config.ways, config.ways);
}
std::size_t Level::victim(U set, std::span<Line> candidates) {
    auto empty =
        std::find_if(candidates.begin(), candidates.end(), [](auto &l) { return !l.valid; });
    if (empty != candidates.end())
        return static_cast<std::size_t>(empty - candidates.begin());
    if (config.policy == Policy::random) {
        // Rejection sampling removes modulo bias, including for odd associativity.
        U n = config.ways, draw;
        do {
            draw = rng_();
        } while (draw < (U{0} - n) % n);
        return draw % n;
    }
    if (config.policy == Policy::plru) {
        U node = 1, base = set * (config.ways - 1);
        while (node < config.ways)
            node = 2 * node + tree_[base + node - 1];
        return node - config.ways;
    }
    auto older = [this](const Line &a, const Line &b) {
        if (config.policy == Policy::lfu && a.frequency != b.frequency)
            return a.frequency < b.frequency;
        return a.stamp < b.stamp;
    };
    return static_cast<std::size_t>(std::min_element(candidates.begin(), candidates.end(), older) -
                                    candidates.begin());
}
void Level::touch(U set, std::size_t way, bool inserted) {
    Line &l = ways(set)[way];
    if (config.policy == Policy::plru) {
        U node = config.ways + way, base = set * (config.ways - 1);
        while (node > 1) {
            auto other = static_cast<unsigned char>(1 - (node & 1));
            node /= 2;
            tree_[base + node - 1] = other;
        }
    } else if (config.policy != Policy::random) {
        if (inserted || config.policy != Policy::fifo) {
            add(clock_);
            l.stamp = clock_;
        }
        if (config.policy == Policy::lfu && l.frequency != max_u)
            ++l.frequency;
    }
}
} // namespace cache
