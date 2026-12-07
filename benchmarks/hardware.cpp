#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
#include <string_view>
#include <vector>
using U = std::uint64_t;
using Clock = std::chrono::steady_clock;
namespace {
volatile U sink;
template <class Kernel>
void measure(std::string_view name, std::size_t bytes, std::size_t count, Kernel kernel) {
    std::vector<double> ns;
    U checksum{};
    for (unsigned run = 0; run < 6; ++run) {
        std::atomic_signal_fence(std::memory_order_seq_cst);
        auto start = Clock::now();
        checksum = kernel();
        sink = checksum;
        std::atomic_signal_fence(std::memory_order_seq_cst);
        auto stop = Clock::now();
        if (run)
            ns.push_back(std::chrono::duration<double, std::nano>(stop - start).count() / count);
    }
    std::sort(ns.begin(), ns.end());
    std::cout << name << ',' << bytes << ',' << count << ',' << ns[2] << ',' << checksum << '\n';
}
} // namespace
int main() {
    std::cout << "pattern,data_bytes,loads,median_ns_per_load,checksum\n" << std::setprecision(10);
    for (std::size_t side : {64, 128, 256, 512, 1024, 2048}) {
        auto n = side * side;
        std::vector<unsigned> data(n), order(n), next(n);
        std::mt19937 rng(42);
        for (auto &x : data)
            x = rng();
        std::iota(order.begin(), order.end(), 0u);
        std::shuffle(order.begin(), order.end(), rng);
        for (std::size_t i = 0; i < n; ++i)
            next[order[i]] = order[(i + 1) % n];
        measure("sequential", n * sizeof(unsigned), n,
                [&] { return std::accumulate(data.begin(), data.end(), U{}); });
        measure("random", n * sizeof(unsigned), n, [&] {
            U sum = 0;
            for (auto i : order)
                sum += data[i];
            return sum;
        });
        measure("row", n * sizeof(unsigned), n, [&] {
            U sum = 0;
            for (std::size_t r = 0; r < side; ++r)
                for (std::size_t c = 0; c < side; ++c)
                    sum += data[r * side + c];
            return sum;
        });
        measure("column", n * sizeof(unsigned), n, [&] {
            U sum = 0;
            for (std::size_t c = 0; c < side; ++c)
                for (std::size_t r = 0; r < side; ++r)
                    sum += data[r * side + c];
            return sum;
        });
        measure("pointer", n * sizeof(unsigned), n, [&] {
            unsigned pos = 0;
            U sum = 0;
            for (std::size_t i = 0; i < n; ++i) {
                pos = next[pos];
                sum += pos;
            }
            return sum;
        });
    }
}
