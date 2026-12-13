// Offline-only packer: captures the existing Tree_Generator results into one
// versioned, indexed binary file. Runtime never runs this program.
// Usage: ./treepack [assets/trees/trees.tree]
#include "world/generation/Tree_Generator.h"
#include "world/generation/Tree_Pack.h"
#include "Tree_Silhouette.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
    struct Block {
        int x, y, z;
        Block_Types id;
    };
    constexpr std::array<const char*, Tree_Pack::k_species_count> names{
        "Oak", "Palm", "Acacia", "Birch", "Spruce", "Jungle", "Slimewood", "Beech",
        "Redwood", "Mangrove", "Willow", "Skywood", "Glowwood", "Baobab", "Cherry", "Aspen"
    };

    void write16(std::ostream& s, uint16_t v) {
        s.put(static_cast<char>(v & 0xffu));
        s.put(static_cast<char>((v >> 8) & 0xffu));
    }
    void write32(std::ostream& s, uint32_t v) {
        write16(s, static_cast<uint16_t>(v));
        write16(s, static_cast<uint16_t>(v >> 16));
    }
    uint64_t mix(uint64_t v) {
        v ^= v >> 30;
        v *= 0xBF58476D1CE4E5B9ull;
        v ^= v >> 27;
        v *= 0x94D049BB133111EBull;
        return v ^ (v >> 31);
    }

    std::vector<Block> make_variant(Tree_Type species, uint64_t seed) {
        std::vector<Block> result;
        std::unordered_map<uint64_t, std::size_t> locations;
        Fast_Rng rng(seed);
        const auto put = [&](int x, int y, int z, Block_Types id) {
            // Encode signed coordinates into the key without collisions. Last write wins.
            const uint64_t key = (static_cast<uint64_t>(static_cast<uint16_t>(x)) << 32) |
                                 (static_cast<uint64_t>(static_cast<uint16_t>(y)) << 16) |
                                 static_cast<uint16_t>(z);
            auto [it, added] = locations.try_emplace(key, result.size());
            if (added) result.push_back({x, y, z, id});
            else result[it->second].id = id;
        };
        Tree_Silhouette::build(species, put, rng);
        return result;
    }
}

int main(int argc, char** argv) {
    const std::filesystem::path output = argc > 1 ? argv[1] : "assets/trees/trees.tree";
    std::filesystem::create_directories(output.parent_path());
    std::ofstream out(output, std::ios::binary | std::ios::trunc);
    if (!out) { std::cerr << "Cannot open " << output << '\n'; return 1; }
    const uint16_t count = Tree_Pack::k_species_count * Tree_Pack::k_variants_per_species;
    constexpr uint32_t index_begin = 16;
    const uint32_t payload_begin = index_begin + static_cast<uint32_t>(count) * 32u;
    out.write("TREE", 4);
    write16(out, 1); // version
    write16(out, count);
    write32(out, index_begin);
    write32(out, payload_begin);

    struct Index {
        std::string name;
        uint16_t species, variation;
        uint32_t offset, count;
    };
    std::vector<Index> index;
    std::vector<std::vector<Block>> templates;
    index.reserve(count); templates.reserve(count);
    uint64_t cursor = payload_begin;
    std::size_t total_blocks = 0;
    for (int species = 0; species < Tree_Pack::k_species_count; ++species) {
        for (int variant = 0; variant < Tree_Pack::k_variants_per_species; ++variant) {
            const uint64_t seed = mix(0x545245455041434Bull ^
                (static_cast<uint64_t>(species) << 40) ^ static_cast<uint64_t>(variant + 1));
            auto blocks = make_variant(static_cast<Tree_Type>(species), seed);
            if (blocks.empty() || blocks.size() > 20000u ||
                cursor + blocks.size() * 8u > std::numeric_limits<uint32_t>::max()) {
                std::cerr << "Invalid size for " << names[species] << variant + 1 << '\n'; return 2;
            }
            for (const auto& b : blocks) {
                if (b.x < -32768 || b.x > 32767 || b.y < -32768 || b.y > 32767 ||
                    b.z < -32768 || b.z > 32767) {
                    std::cerr << "Out-of-range tree coordinate\n"; return 3;
                }
            }
            index.push_back({std::string(names[species]) + std::to_string(variant + 1),
                             static_cast<uint16_t>(species), static_cast<uint16_t>(variant),
                             static_cast<uint32_t>(cursor), static_cast<uint32_t>(blocks.size())});
            cursor += blocks.size() * 8u;
            total_blocks += blocks.size();
            templates.push_back(std::move(blocks));
        }
    }
    for (const Index& entry : index) {
        std::array<char, 16> name{};
        if (entry.name.size() >= name.size()) return 4;
        entry.name.copy(name.data(), entry.name.size());
        out.write(name.data(), name.size());
        write16(out, entry.species);
        write16(out, entry.variation);
        write32(out, entry.offset);
        write32(out, entry.count);
        write32(out, 0); // reserved
    }
    for (const auto& blocks : templates) for (const Block& b : blocks) {
        write16(out, static_cast<uint16_t>(static_cast<int16_t>(b.x)));
        write16(out, static_cast<uint16_t>(static_cast<int16_t>(b.y)));
        write16(out, static_cast<uint16_t>(static_cast<int16_t>(b.z)));
        write16(out, static_cast<uint16_t>(b.id));
    }
    if (!out.good()) { std::cerr << "Failed to write pack\n"; return 5; }
    std::cout << "TREE v1: " << count << " variants, " << total_blocks
              << " blocks, " << cursor << " bytes -> " << output << '\n';
    return 0;
}
