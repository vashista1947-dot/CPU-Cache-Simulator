#include "cache/trace.hpp"
#include <charconv>
#include <numeric>
#include <sstream>
namespace cache {
std::vector<Access> parse(std::istream &input) {
    std::vector<Access> trace;
    std::string line;
    for (U number = 1; std::getline(input, line); ++number) {
        std::istringstream fields(line.substr(0, line.find('#')));
        std::string op, token, extra;
        if (!(fields >> op))
            continue;
        auto invalid = [&] {
            throw std::invalid_argument("invalid trace at line " + std::to_string(number));
        };
        if ((op != "R" && op != "W") || !(fields >> token) || fields >> extra)
            invalid();
        std::string_view hex = token;
        if (hex.starts_with("0x") || hex.starts_with("0X"))
            hex.remove_prefix(2);
        U address{};
        auto end = hex.data() + hex.size();
        auto [next, error] = std::from_chars(hex.data(), end, address, 16);
        if (error != std::errc{} || next != end)
            invalid();
        trace.push_back({address, op == "W"});
    }
    if (input.bad() || !input.eof())
        throw std::runtime_error("trace read failed");
    return trace;
}
std::vector<Access> generate(std::string_view name, U count, U seed) {
    auto selected = std::find(std::begin(workloads), std::end(workloads), name);
    if (selected == std::end(workloads))
        throw std::invalid_argument("unknown workload");
    auto kind = selected - std::begin(workloads);
    U stride = name == "streaming" ? 64 : name == "messages" ? 32 : 0;
    if (stride && count && count - 1 > max_u / stride)
        throw std::length_error("stream exceeds the 64-bit address space");
    std::vector<Access> trace;
    if (count > trace.max_size())
        throw std::length_error("trace too large");
    trace.reserve(count);
    std::mt19937_64 rng(seed);
    constexpr U blocks = 16384, side = 256;
    std::vector<U> next;
    U cursor = 0;
    if (name == "pointer") {
        std::vector<U> order(blocks);
        std::iota(order.begin(), order.end(), U{0});
        for (U n = blocks; n > 1; --n)
            std::swap(order[n - 1], order[rng() % n]);
        next.resize(blocks);
        for (U i = 0; i < blocks; ++i)
            next[order[i]] = order[(i + 1) % blocks];
    }
    U cluster = 0;
    for (U i = 0; i < count; ++i) {
        U addr = 0;
        bool write = false;
        switch (kind) {
        case 0:
            addr = (i % (blocks * 8)) * 8;
            break;
        case 1:
            addr = (rng() % blocks) * 64;
            break;
        case 2:
            addr = (i % 4096) * 256;
            break;
        case 3:
            addr = (rng() % ((i % 10) ? 64 : blocks)) * 64;
            break;
        case 4:
            if (i % 8 == 0)
                cluster = (rng() % blocks) * 64;
            addr = cluster + (i % 8) * 8;
            break;
        case 5:
            addr = (i % 16) * 4096;
            break;
        case 6:
            addr = (rng() % 1024) * 64;
            write = rng() % 4 == 0;
            break;
        case 7:
            cursor = next[cursor];
            addr = cursor * 64;
            break;
        case 8:
            addr = (i % (side * side)) * 8;
            break;
        case 9:
            addr = ((i % side) * side + (i / side) % side) * 8;
            break;
        case 10:
            addr = i * 64;
            break;
        case 11:
            addr = (i % 32768) * 32;
            break;
        case 12:
            addr = (rng() % 8192) * 64;
            write = (rng() % 5) < 2;
            break;
        case 13:
            addr = (rng() % ((i % 20) ? 32 : 4096)) * 128;
            write = i % 7 == 0;
            break;
        case 14:
            addr = i * 32;
            write = true;
            break;
        }
        trace.push_back({addr, write});
    }
    return trace;
}
} // namespace cache
