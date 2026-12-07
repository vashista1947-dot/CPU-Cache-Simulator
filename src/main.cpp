#include "cache/bench.hpp"
#include "cache/trace.hpp"
#include <charconv>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

using namespace cache;
namespace {
constexpr std::string_view names[]{"lru", "fifo", "lfu", "random", "plru"};
Policy policy(std::string_view s) {
    auto it = std::find(std::begin(names), std::end(names), s);
    if (it == std::end(names))
        throw std::invalid_argument("unknown replacement policy");
    return static_cast<Policy>(it - std::begin(names));
}
U number(std::string_view s) {
    U n{};
    auto [end, err] = std::from_chars(s.data(), s.data() + s.size(), n);
    if (err != std::errc{} || end != s.data() + s.size())
        throw std::invalid_argument("invalid unsigned integer: " + std::string(s));
    return n;
}
unsigned bounded(std::string_view s) {
    auto n = number(s);
    if (!n || n > 10000)
        throw std::invalid_argument("repetitions and jobs must be in 1..10000");
    return static_cast<unsigned>(n);
}
Write write_policy(std::string_view s) {
    if (s == "wb")
        return Write::back;
    if (s == "wt")
        return Write::through;
    throw std::invalid_argument("write policy must be wb or wt");
}
Allocate allocation(std::string_view s) {
    if (s == "wa")
        return Allocate::yes;
    if (s == "nwa")
        return Allocate::no;
    throw std::invalid_argument("allocation must be wa or nwa");
}
Config level(std::string_view s) {
    std::vector<std::string_view> fields;
    for (;;) {
        auto comma = s.find(',');
        fields.push_back(s.substr(0, comma));
        if (comma == s.npos)
            break;
        s.remove_prefix(comma + 1);
    }
    if (fields.size() != 7)
        throw std::invalid_argument("--level needs seven comma-separated fields");
    return {number(fields[0]), number(fields[1]),       number(fields[2]),    number(fields[3]),
            policy(fields[4]), write_policy(fields[5]), allocation(fields[6])};
}
void help() {
    std::cout << R"(cache_simulator [options]
  --trace FILE | --workload NAME --accesses N --seed N
  --cache-size BYTES --line-size BYTES --associativity WAYS --latency CYCLES
  --policy lru|fifo|lfu|random|plru --write wb|wt --allocate wa|nwa
  --hierarchy                  use three default levels (single-level flags configure L1)
  --level BYTES,LINE,WAYS,CYCLES,POLICY,WRITE,ALLOCATE   repeat for custom levels
  --ram-latency CYCLES --flush
  --benchmark --repeats N      warm-up, timed repeats, separate latency pass
  --compare-policies | --baseline | --sweep   compare L1 configurations
  --jobs N                     concurrent independent configurations (default 1)
  --format text|csv|json --quiet   quiet suppresses text output
Workloads: )";
    for (auto w : workloads)
        std::cout << w << ' ';
    std::cout << '\n';
}
double ratio(double a, double b) { return b ? a / b : 0; }
struct Field {
    std::string key, value;
    bool quoted;
};
struct Row {
    std::vector<Field> fields;
    template <class T> void put(std::string k, T v) {
        std::ostringstream out;
        out << std::setprecision(12) << v;
        fields.push_back({std::move(k), out.str(), false});
    }
    void label(std::string k, std::string_view v) {
        fields.push_back({std::move(k), std::string(v), true});
    }
};
void emit(std::span<const Row> rows, std::string_view format) {
    if (format == "json")
        std::cout << "[\n";
    if (format == "csv") {
        for (auto &f : rows.front().fields)
            std::cout << (&f == &rows.front().fields.front() ? "" : ",") << f.key;
        std::cout << '\n';
    }
    for (auto &row : rows) {
        if (format == "text") {
            for (auto &f : row.fields) {
                if (f.key == "engine")
                    std::cout << "\nRun       ";
                if (f.key == "cache_bytes")
                    std::cout << "\nCache     ";
                if (f.key == "demand_hits")
                    std::cout << "\nDemand    ";
                if (f.key == "read_hits")
                    std::cout << "\nProbes    ";
                if (f.key == "compulsory")
                    std::cout << "\nMisses    ";
                if (f.key == "fills")
                    std::cout << "\nTraffic   ";
                if (f.key == "ram_reads")
                    std::cout << "\nRAM       ";
                if (f.key == "cycles")
                    std::cout << "\nModel     ";
                if (f.key == "repeats") {
                    if (f.value == "0")
                        break;
                    std::cout << "\nTiming    ";
                }
                if (f.key == "batch_p50_ns")
                    std::cout << "\nBatches   ";
                std::cout << f.key << '=' << f.value << "  ";
            }
            std::cout << '\n';
            continue;
        }
        if (format == "json")
            std::cout << (&row == &rows.front() ? "" : ",\n") << "  {";
        for (auto &f : row.fields) {
            if (&f != &row.fields.front())
                std::cout << ',';
            if (format == "json")
                std::cout << std::quoted(f.key) << ':';
            if (f.quoted)
                std::cout << std::quoted(f.value);
            else
                std::cout << f.value;
        }
        if (format == "json")
            std::cout << '}';
        else
            std::cout << '\n';
    }
    if (format == "json")
        std::cout << "\n]\n";
}
} // namespace
int main(int argc, char **argv) try {
    Config first;
    Job base;
    U count = 100000;
    unsigned repeats = 3, threads = 1;
    std::string workload = "mixed", path, format = "text";
    bool hierarchy = false, bench = false, flush = false, baseline = false, compare = false,
         sweep = false, quiet = false;
    bool first_changed = false, generated_option = false, ways_changed = false;
    for (int i = 1; i < argc; ++i) {
        std::string_view opt = argv[i];
        auto arg = [&]() -> std::string_view {
            if (++i == argc)
                throw std::invalid_argument("missing value for " + std::string(opt));
            return argv[i];
        };
        if (opt == "--help") {
            help();
            return 0;
        } else if (opt == "--cache-size") {
            first.capacity = number(arg());
            first_changed = true;
        } else if (opt == "--line-size") {
            first.line = number(arg());
            first_changed = true;
        } else if (opt == "--associativity") {
            first.ways = number(arg());
            first_changed = true;
            ways_changed = true;
        } else if (opt == "--latency") {
            first.latency = number(arg());
            first_changed = true;
        } else if (opt == "--policy") {
            first.policy = policy(arg());
            first_changed = true;
        } else if (opt == "--write") {
            first.write = write_policy(arg());
            first_changed = true;
        } else if (opt == "--allocate") {
            first.allocate = allocation(arg());
            first_changed = true;
        } else if (opt == "--level")
            base.configs.push_back(level(arg()));
        else if (opt == "--ram-latency")
            base.ram = number(arg());
        else if (opt == "--seed")
            base.seed = number(arg());
        else if (opt == "--accesses") {
            count = number(arg());
            generated_option = true;
        } else if (opt == "--workload") {
            workload = arg();
            generated_option = true;
        } else if (opt == "--trace") {
            path = arg();
            if (path.empty())
                throw std::invalid_argument("empty trace path");
        } else if (opt == "--format")
            format = arg();
        else if (opt == "--repeats") {
            repeats = bounded(arg());
            bench = true;
        } else if (opt == "--jobs")
            threads = bounded(arg());
        else if (opt == "--hierarchy")
            hierarchy = true;
        else if (opt == "--flush")
            flush = true;
        else if (opt == "--benchmark")
            bench = true;
        else if (opt == "--baseline")
            baseline = true;
        else if (opt == "--compare-policies")
            compare = true;
        else if (opt == "--sweep")
            sweep = true;
        else if (opt == "--quiet")
            quiet = true;
        else
            throw std::invalid_argument("unknown option: " + std::string(opt));
    }
    if (!path.empty() && generated_option)
        throw std::invalid_argument("choose trace replay or generated workload");
    if (format != "text" && format != "csv" && format != "json")
        throw std::invalid_argument("unknown output format");
    if (baseline + compare + sweep > 1)
        throw std::invalid_argument("choose one comparison mode");
    if (!base.configs.empty() && (first_changed || hierarchy))
        throw std::invalid_argument("use --level alone for custom geometry");
    if (sweep && !ways_changed && base.configs.empty())
        first.ways = 2;
    if (base.configs.empty())
        base.configs.push_back(first);
    if (hierarchy) {
        base.configs.push_back({262144, 64, 8, 12});
        base.configs.push_back({8388608, 64, 16, 40});
    }
    base.flush = flush;
    std::vector<Job> jobs;
    if (compare) {
        for (auto name : names) {
            if (name == "plru" && !std::has_single_bit(base.configs[0].ways))
                continue;
            auto job = base;
            job.configs[0].policy = policy(name);
            jobs.push_back(job);
        }
    } else if (sweep) {
        for (U size : {128, 256, 512, 1024}) {
            auto job = base;
            job.configs[0].capacity = size;
            jobs.push_back(job);
        }
    } else {
        if (baseline) {
            if (base.configs.size() != 1 || base.configs[0].policy != Policy::lru)
                throw std::invalid_argument("--baseline needs one LRU cache");
            auto job = base;
            job.reference = true;
            jobs.push_back(job);
        }
        jobs.push_back(base);
    }
    for (auto &j : jobs) {
        if (j.configs.size() > 3)
            throw std::invalid_argument("at most three levels");
        for (auto &c : j.configs)
            c.validate();
    }
    std::vector<Access> trace;
    if (path.empty())
        trace = generate(workload, count, base.seed);
    else {
        std::ifstream file(path);
        if (!file)
            throw std::runtime_error("cannot open trace: " + path);
        trace = parse(file);
        workload = "external";
    }
    if (baseline) {
        auto check = run_jobs(jobs, trace, 0, 1);
        if (check[0].total != check[1].total || check[0].levels != check[1].levels)
            throw std::logic_error("reference disagreement");
    }
    auto results = run_jobs(jobs, trace, bench ? repeats : 0, threads);
    if (quiet && format == "text")
        return 0;
    std::vector<Row> rows;
    for (std::size_t j = 0; j < jobs.size(); ++j) {
        auto &job = jobs[j];
        auto &r = results[j];
        auto &t = r.total;
        U hits = 0;
        for (auto &s : r.levels)
            hits += s.demand_hits;
        for (std::size_t l = 0; l < r.levels.size(); ++l) {
            auto &c = job.configs[l];
            auto &s = r.levels[l];
            Row row;
            row.label("engine", job.reference ? "reference" : "optimized");
            row.label("workload", workload);
            row.put("seed", base.seed);
            row.put("requests", t.requests);
            row.put("level", l + 1);
            row.put("cache_bytes", c.capacity);
            row.put("line_bytes", c.line);
            row.put("ways", c.ways);
            row.label("policy", names[static_cast<int>(c.policy)]);
            row.label("write", c.write == Write::back ? "wb" : "wt");
            row.label("allocate", c.allocate == Allocate::yes ? "wa" : "nwa");
            row.put("level_cycles", c.latency);
            row.put("ram_latency", job.ram);
            row.put("demand_hits", s.demand_hits);
            row.put("demand_misses", s.demand_misses);
            row.put("local_hit_rate", ratio(s.demand_hits, s.demand_hits + s.demand_misses));
            row.put("global_hit_rate", ratio(s.demand_hits, t.requests));
            row.put("overall_hit_rate", ratio(hits, t.requests));
            row.put("read_hits", s.read_hits);
            row.put("read_misses", s.read_misses);
            row.put("write_hits", s.write_hits);
            row.put("write_misses", s.write_misses);
            row.put("compulsory", s.compulsory);
            row.put("capacity", s.capacity);
            row.put("conflict", s.conflict);
            row.put("fills", s.fills);
            row.put("dirty_evictions", s.dirty_evictions);
            row.put("clean_evictions", s.clean_evictions);
            row.put("flush_writes", s.flush_writes);
            row.put("incoming_fills", s.fill_probes);
            row.put("incoming_stores", s.forwarded_stores);
            row.put("incoming_writebacks", s.writeback_probes);
            row.put("ram_reads", t.reads);
            auto ram_accesses = t.reads;
            add(ram_accesses, t.writes);
            row.put("ram_accesses", ram_accesses);
            row.put("ram_writes", t.writes);
            row.put("ram_bytes_read", t.bytes_read);
            row.put("ram_bytes_written", t.bytes_written);
            row.put("cycles", t.cycles);
            row.put("flushes", t.flushes);
            row.put("flush_cycles", t.flush_cycles);
            row.put("amat", ratio(t.cycles - t.flush_cycles, t.requests));
            row.put("repeats", bench ? repeats : 0);
            row.put("jobs", threads);
            row.put("seconds", r.seconds);
            row.put("accesses_per_second", ratio(t.requests, r.seconds));
            row.put("ns_per_access", ratio(r.seconds * 1e9, t.requests));
            row.put("batch_p50_ns", r.p50);
            row.put("batch_p95_ns", r.p95);
            row.put("batch_p99_ns", r.p99);
            row.put("peak_process_bytes", peak_rss_bytes());
            rows.push_back(std::move(row));
        }
    }
    emit(rows, format);
    if (sweep && format == "text")
        for (auto &r : results) {
            auto rate = ratio(r.levels[0].demand_hits, r.total.requests);
            std::cout << jobs[static_cast<std::size_t>(&r - results.data())].configs[0].capacity
                      << " B | " << std::string(static_cast<std::size_t>(20 * rate), '#') << ' '
                      << 100 * rate << "%\n";
        }
} catch (const std::exception &e) {
    std::cerr << "error: " << e.what() << '\n';
    return 1;
}
