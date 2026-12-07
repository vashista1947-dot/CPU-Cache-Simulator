#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <list>
#include <random>
#include <thread>
#include <vector>

namespace {
using U = std::uint64_t;
using Clock = std::chrono::steady_clock;
volatile U sink;
template <class F> double ns_per_op(U n, F work) {
    auto begin = Clock::now();
    sink = work();
    return std::chrono::duration<double, std::nano>(Clock::now() - begin).count() / n;
}
template <class F> void report(const char *name, U count, F sample) {
    std::array<double, 5> times{};
    sample();
    for (auto &time : times)
        time = sample();
    std::sort(times.begin(), times.end());
    std::cout << name << ',' << count << ',' << times[2] << '\n';
}
struct Compact {
    std::atomic<U> count{};
};
struct alignas(64) Padded {
    std::atomic<U> count{};
};
template <class Slot> double counters(U n) {
    alignas(64) std::array<Slot, 2> slots{};
    // Barrier completion timestamps exclude thread creation and joining.
    Clock::time_point started, finished;
    std::barrier start(3, [&]() noexcept { started = Clock::now(); });
    std::barrier stop(3, [&]() noexcept { finished = Clock::now(); });
    auto increment = [&](int i) {
        start.arrive_and_wait();
        for (U j = 0; j < n; ++j)
            slots[i].count.fetch_add(1, std::memory_order_relaxed);
        stop.arrive_and_wait();
    };
    std::jthread a(increment, 0), b(increment, 1);
    start.arrive_and_wait();
    stop.arrive_and_wait();
    sink = slots[0].count.load() + slots[1].count.load();
    return std::chrono::duration<double, std::nano>(finished - started).count() / (2 * n);
}
} // namespace
int main() {
    constexpr U n = 200000;
    std::cout << "experiment,operations,median_ns_per_op\n";
    for (bool recycle : {false, true}) {
        report(recycle ? "recycle_list_node" : "allocate_list_node", n, [&] {
            std::list<U> queue(512);
            return ns_per_op(n, [&] {
                U sum = 0;
                for (U i = 0; i < n; ++i) {
                    sum += queue.back();
                    if (recycle) {
                        queue.splice(queue.begin(), queue, std::prev(queue.end()));
                        queue.front() = i;
                    } else {
                        queue.pop_back();
                        queue.push_front(i);
                    }
                }
                return sum;
            });
        });
    }
    std::vector<unsigned> keys(n);
    std::mt19937 rng(42);
    for (auto &key : keys)
        key = rng() % 16;
    for (bool sorted : {false, true}) {
        if (sorted)
            std::sort(keys.begin(), keys.end());
        report(sorted ? "ordered_queries" : "shuffled_queries", n, [&] {
            // Same keys, same number of comparisons. Volatile loads retain the scan.
            volatile unsigned tags[]{0, 2, 4, 6, 8, 10, 12, 14};
            return ns_per_op(n, [&] {
                U sum = 0;
                for (auto key : keys)
                    for (unsigned i = 0; i < 8; ++i)
                        if (tags[i] == key) {
                            sum += i + 1;
                            break;
                        }
                return sum;
            });
        });
    }
    report("adjacent_thread_counters", 2 * n, [&] { return counters<Compact>(n); });
    report("separate_thread_counters", 2 * n, [&] { return counters<Padded>(n); });
}
