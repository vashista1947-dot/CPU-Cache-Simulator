#pragma once
#include "cache/model.hpp"
namespace cache {
struct Job {
    std::vector<Config> configs;
    U ram = 200, seed = 42;
    bool flush = false, reference = false;
};
struct Result {
    Totals total;
    std::vector<Stats> levels;
    double seconds{}, p50{}, p95{}, p99{};
};
Result run(const Job &, std::span<const Access>, unsigned repeats);
std::vector<Result> run_jobs(std::span<const Job>, std::span<const Access>, unsigned repeats,
                             unsigned threads);
U peak_rss_bytes();
} // namespace cache
