#include "cache/bench.hpp"
#include "cache/reference.hpp"
#include <atomic>
#include <chrono>
#include <cmath>
#include <exception>
#include <thread>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>

#include <psapi.h>
#elif defined(__linux__) || defined(__APPLE__)
#include <sys/resource.h>
#endif
namespace cache {
using Clock = std::chrono::steady_clock;
static void snapshot(Result &result, const Hierarchy &sim) {
    result.total = sim.totals();
    result.levels.clear();
    for (auto &l : sim.levels())
        result.levels.push_back(l.stats);
}
static void snapshot(Result &result, const Reference &sim) {
    result.total = sim.total;
    result.levels = {sim.stats};
}
static double percentile(std::vector<double> &values, double p) {
    if (values.empty())
        return 0;
    auto i = static_cast<std::size_t>(std::ceil(p * static_cast<double>(values.size()))) - 1;
    std::nth_element(values.begin(), values.begin() + i, values.end());
    return values[i];
}
template <class Factory>
static Result measure(Factory create, std::span<const Access> trace, unsigned repeats, bool flush) {
    Result result;
    std::vector<double> times, batches;
    // Run 0 warms host code and data. Each run still starts with an empty model.
    for (U run = 0; run <= repeats; ++run) {
        auto sim = create();
        auto start = Clock::now();
        for (auto a : trace)
            sim.access(a);
        auto end = Clock::now();
        if (run)
            times.push_back(std::chrono::duration<double>(end - start).count());
        if (flush)
            sim.flush();
        snapshot(result, sim);
    }
    if (repeats) {
        auto sim = create();
        constexpr std::size_t batch = 256;
        for (std::size_t i = 0; i < trace.size(); i += batch) {
            auto part = trace.subspan(i, std::min(batch, trace.size() - i));
            auto start = Clock::now();
            for (auto a : part)
                sim.access(a);
            auto elapsed = std::chrono::duration<double, std::nano>(Clock::now() - start).count();
            if (part.size() == batch || trace.size() < batch)
                batches.push_back(elapsed / static_cast<double>(part.size()));
        }
        result.seconds = percentile(times, .5);
        result.p50 = percentile(batches, .50);
        result.p95 = percentile(batches, .95);
        result.p99 = percentile(batches, .99);
    }
    return result;
}
Result run(const Job &job, std::span<const Access> trace, unsigned repeats) {
    if (job.reference) {
        if (job.configs.size() != 1)
            throw std::invalid_argument("reference requires a single level");
        return measure([&] { return Reference(job.configs.front(), job.ram); }, trace, repeats,
                       job.flush);
    }
    return measure([&] { return Hierarchy(job.configs, job.ram, job.seed); }, trace, repeats,
                   job.flush);
}
std::vector<Result> run_jobs(std::span<const Job> jobs, std::span<const Access> trace,
                             unsigned repeats, unsigned threads) {
    if (!threads)
        throw std::invalid_argument("jobs must be positive");
    std::vector<Result> results(jobs.size());
    std::vector<std::exception_ptr> errors(jobs.size());
    std::atomic_size_t next{};
    auto worker = [&] {
        for (;;) {
            auto i = next.fetch_add(1, std::memory_order_relaxed);
            if (i >= jobs.size())
                return;
            try {
                results[i] = run(jobs[i], trace, repeats);
            } catch (...) {
                errors[i] = std::current_exception();
            }
        }
    };
    {
        std::vector<std::jthread> workers;
        auto n = std::min<std::size_t>(threads, jobs.size());
        for (std::size_t i = 1; i < n; ++i)
            workers.emplace_back(worker);
        worker();
    }
    for (const auto &error : errors)
        if (error)
            std::rethrow_exception(error);
    return results;
}
U peak_rss_bytes() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
        return counters.PeakWorkingSetSize;
#elif defined(__linux__) || defined(__APPLE__)
    rusage usage{};
    if (!getrusage(RUSAGE_SELF, &usage)) {
#ifdef __APPLE__
        return static_cast<U>(usage.ru_maxrss);
#else
        return static_cast<U>(usage.ru_maxrss) * 1024;
#endif
    }
#endif
    return 0;
}
} // namespace cache
