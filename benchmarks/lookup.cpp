#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <numeric>
#include <random>
#include <string_view>
#include <unordered_map>
#include <vector>
namespace {
using U = std::uint64_t;
struct Entry {
    U tag, stamp, count, flags;
};
struct alignas(64) Padded {
    Entry entry;
};
volatile U sink;
template <class F>
void measure(std::string_view name, U ways, const std::vector<U> &queries, U expected, F lookup) {
    std::vector<double> samples;
    for (int r = 0; r < 6; ++r) {
        auto start = std::chrono::steady_clock::now();
        U sum = 0;
        for (auto key : queries)
            sum += lookup(key);
        sink = sum;
        auto stop = std::chrono::steady_clock::now();
        if (sum != expected)
            throw std::logic_error("lookup checksum disagreement");
        if (r)
            samples.push_back(std::chrono::duration<double, std::nano>(stop - start).count() /
                              queries.size());
    }
    std::sort(samples.begin(), samples.end());
    std::cout << name << ',' << ways << ',' << queries.size() << ',' << samples[2] << ','
              << expected << '\n';
}
} // namespace
int main() {
    std::cout << "layout,ways,queries,median_ns_per_query,checksum\n";
    for (U ways : {1, 4, 8, 16, 64, 256}) {
        std::vector<U> tags(ways), queries(100000);
        std::vector<Entry> aos(ways);
        std::vector<Padded> padded(ways);
        std::unordered_map<U, U> index;
        for (U i = 0; i < ways; ++i) {
            tags[i] = 2 * i;
            aos[i].tag = tags[i];
            padded[i].entry = aos[i];
            index.emplace(tags[i], i + 1);
        }
        std::mt19937_64 rng(42);
        U expected = 0;
        for (auto &key : queries) {
            key = rng() % (2 * ways);
            if (key % 2 == 0)
                expected += key / 2 + 1;
        }
        auto scan = [ways](U key, auto tag) {
            for (U i = 0; i < ways; ++i)
                if (tag(i) == key)
                    return i + 1;
            return U{0};
        };
        measure("aos", ways, queries, expected,
                [&](U k) { return scan(k, [&](U i) { return aos[i].tag; }); });
        measure("soa", ways, queries, expected,
                [&](U k) { return scan(k, [&](U i) { return tags[i]; }); });
        measure("padded", ways, queries, expected,
                [&](U k) { return scan(k, [&](U i) { return padded[i].entry.tag; }); });
        measure("hash", ways, queries, expected, [&](U k) {
            auto it = index.find(k);
            return it == index.end() ? U{0} : it->second;
        });
    }
}
