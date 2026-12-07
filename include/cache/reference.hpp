#pragma once
#include "cache/model.hpp"
#include <set>
namespace cache {
// Independent single-level LRU oracle. Each set is an MRU-first sequence.
class Reference {
    struct Entry {
        U block;
        bool dirty;
    };
    Config c_;
    U ram_;
    std::vector<std::vector<Entry>> sets_;
    std::set<U> seen_;
    std::vector<U> shadow_;

  public:
    Stats stats;
    Totals total;
    Reference(Config c, U ram);
    void access(Access);
    void flush();
};
} // namespace cache
