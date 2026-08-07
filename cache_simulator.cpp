#include <iostream>
#include <vector>
#include <cstdint>
#include <utility>
#include <set>
#include <iomanip>

enum WritePolicy { WRITE_BACK, WRITE_THROUGH };

struct CacheLine {
    bool valid = false;
    uint32_t tag = 0;
    uint32_t lru_position = 0;
    bool dirty = false; 
};

class CacheSet {
public:
    std::vector<CacheLine> lines;
    uint32_t access_counter = 0;

    CacheSet(int associativity) {
        lines.resize(associativity);
    }
};

class Cache {
private:
    uint32_t cache_size;
    uint32_t line_size;
    uint32_t associativity;
    uint32_t num_sets;
    WritePolicy write_policy;

    uint32_t offset_bits;
    uint32_t index_bits;

    std::vector<CacheSet> sets;

    // Stats
    int hits = 0;
    int compulsory_misses = 0;
    int capacity_misses = 0;
    int conflict_misses = 0;
    int memory_writes = 0; // Total writes to RAM

    // Track blocks accessed during simulation
    std::set<uint32_t> seen_blocks;

    uint32_t log2(uint32_t n) {
        uint32_t bits = 0;
        while (n >>= 1) bits++;
        return bits;
    }

    // Helper to check if the entire cache is full
    bool is_cache_completely_full() {
        for (const auto& set : sets) {
            for (const auto& line : set.lines) {
                if (!line.valid) return false;
            }
        }
        return true;
    }

public:
    Cache(uint32_t c_size, uint32_t l_size, uint32_t assoc, WritePolicy policy) 
        : cache_size(c_size), line_size(l_size), associativity(assoc), write_policy(policy) {
        
        num_sets = cache_size / (line_size * associativity);
        offset_bits = log2(line_size);
        index_bits = log2(num_sets);

        for (uint32_t i = 0; i < num_sets; i++) {
            sets.push_back(CacheSet(associativity));
        }
    }

    bool access(uint32_t address, bool is_write) {
        uint32_t offset_mask = (1 << offset_bits) - 1;
        uint32_t index_mask = (1 << index_bits) - 1;

        uint32_t index = (address >> offset_bits) & index_mask;
        uint32_t tag = address >> (offset_bits + index_bits);
        uint32_t block_addr = address >> offset_bits; // The unique block ID

        CacheSet& set = sets[index];
        set.access_counter++; 

        // 1. Search for Cache Hit
        for (uint32_t i = 0; i < associativity; i++) {
            CacheLine& line = set.lines[i];
            if (line.valid && line.tag == tag) {
                line.lru_position = set.access_counter; 
                hits++;
                if (is_write) {
                    if (write_policy == WRITE_BACK) {
                        line.dirty = true; 
                    } else { // WRITE_THROUGH
                        memory_writes++; // Write immediately to RAM
                    }
                }
                return true; 
            }
        }

        // 2. Cache Miss - Categorization
        if (seen_blocks.find(block_addr) == seen_blocks.end()) {
            compulsory_misses++;
            seen_blocks.insert(block_addr);
        } else if (is_cache_completely_full()) {
            capacity_misses++;
        } else {
            conflict_misses++;
        }

        // For Write-Through policy, if it's a write, we must update RAM on a miss
        if (is_write && write_policy == WRITE_THROUGH) {
            memory_writes++;
        }

        // Find allocation target slot
        int target_index = -1;
        for (uint32_t i = 0; i < associativity; i++) {
            if (!set.lines[i].valid) {
                target_index = i;
                break;
            }
        }

        // Evict LRU block if Set is full
        if (target_index == -1) {
            uint32_t min_lru = set.lines[0].lru_position;
            target_index = 0;
            for (uint32_t i = 1; i < associativity; i++) {
                if (set.lines[i].lru_position < min_lru) {
                    min_lru = set.lines[i].lru_position;
                    target_index = i;
                }
            }

            // Write-Back policy: write dirty data to RAM on eviction
            if (write_policy == WRITE_BACK && set.lines[target_index].dirty) {
                memory_writes++;
            }
        }

        // Load block
        CacheLine& target_line = set.lines[target_index];
        target_line.valid = true;
        target_line.tag = tag;
        target_line.lru_position = set.access_counter;
        target_line.dirty = (write_policy == WRITE_BACK && is_write);

        return false;
    }

    void print_statistics() {
        int total_misses = compulsory_misses + capacity_misses + conflict_misses;
        int total_requests = hits + total_misses;
        double hit_rate = total_requests > 0 ? (double)hits / total_requests * 100.0 : 0.0;

        std::cout << "--- Simulation Results ---\n";
        std::cout << "Write Policy:     " << (write_policy == WRITE_BACK ? "Write-Back" : "Write-Through") << "\n";
        std::cout << "Total Requests:   " << total_requests << "\n";
        std::cout << "Hits:             " << hits << "\n";
        std::cout << "Misses:           " << total_misses << " ("
                  << compulsory_misses << " Compulsory, "
                  << capacity_misses << " Capacity, "
                  << conflict_misses << " Conflict)\n";
        std::cout << "RAM Writes:       " << memory_writes << "\n";
        std::cout << "Hit Rate:         " << std::fixed << std::setprecision(2) << hit_rate << "%\n";
    }

    double get_hit_rate() {
        int total_requests = hits + compulsory_misses + capacity_misses + conflict_misses;
        return total_requests > 0 ? (double)hits / total_requests * 100.0 : 0.0;
    }
};

void run_sweep_benchmark() {
    std::cout << "\n============================================\n";
    std::cout << "   CACHE SIZE SWEEP BENCHMARK & VISUALIZATION  \n";
    std::cout << "============================================\n";

    // Define a longer memory access trace (looping over addresses)
    std::pair<uint32_t, bool> trace[] = {
        {0x000, false}, {0x040, false}, {0x080, false}, {0x0C0, false},
        {0x100, false}, {0x000, false}, {0x040, false}, {0x080, false},
        {0x0C0, false}, {0x100, false}, {0x000, true},  {0x040, true},
        {0x200, false}, {0x240, false}, {0x000, false}, {0x040, false}
    };

    uint32_t sizes[] = {128, 256, 512, 1024};

    for (uint32_t size : sizes) {
        Cache sim(size, 64, 2, WRITE_BACK);
        for (const auto& req : trace) {
            sim.access(req.first, req.second);
        }

        double hr = sim.get_hit_rate();
        std::cout << "Cache Size " << std::setw(4) << size << "B | Hit Rate: " 
                  << std::setw(5) << std::fixed << std::setprecision(1) << hr << "% | ";
        
        // Print basic ASCII Bar Chart
        int bar_width = hr / 5;
        for (int i = 0; i < bar_width; i++) std::cout << "#";
        std::cout << "\n";
    }
}

int main() {
    // 1. Run direct comparison between Write-Back and Write-Through
    std::pair<uint32_t, bool> test_trace[] = {
        {0x0000, false}, {0x0000, true}, {0x0000, true}, {0x0040, false},
        {0x0200, false}, {0x0400, false}, {0x0000, false}
    };

    std::cout << "--- 1. Testing WRITE-BACK Policy ---\n";
    Cache wb_cache(1024, 64, 2, WRITE_BACK);
    for (const auto& req : test_trace) wb_cache.access(req.first, req.second);
    wb_cache.print_statistics();

    std::cout << "\n--- 2. Testing WRITE-THROUGH Policy ---\n";
    Cache wt_cache(1024, 64, 2, WRITE_THROUGH);
    for (const auto& req : test_trace) wt_cache.access(req.first, req.second);
    wt_cache.print_statistics();

    // 2. Run the sweep benchmark
    run_sweep_benchmark();

    return 0;
}