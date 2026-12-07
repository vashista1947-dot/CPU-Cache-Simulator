#pragma once
#include "cache/model.hpp"
#include <istream>
namespace cache {
inline constexpr std::string_view workloads[] = {
    "sequential", "random",      "strided",    "temporal",    "spatial",
    "conflict",   "mixed",       "pointer",    "row",         "column",
    "streaming",  "market-data", "order-book", "instruments", "messages"};
std::vector<Access> generate(std::string_view name, U count, U seed);
std::vector<Access> parse(std::istream &);
} // namespace cache
