#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <vector>

// Дескриптор снимка OPCR. Заголовок уже зафиксирован; Region_File не
// переиспользует сектора внутри сохранённой границы, пока жив этот дескриптор.
struct Checkpoint_Region_Source {
    static constexpr size_t header_sector_size = 512;
    std::ifstream stream;
    std::array<char, header_sector_size> header{};
    uint64_t size = 0;
    std::shared_ptr<const uint32_t> sector_limit;

    bool copy_to(const std::filesystem::path& destination, std::vector<char>& buffer) {
        if (buffer.empty()) return false;
        std::ofstream out(destination, std::ios::binary | std::ios::trunc);
        const auto prefix_size = std::min<uint64_t>(size, header.size());
        if (!out.write(header.data(), static_cast<std::streamsize>(prefix_size))) return false;
        // stream уже стоит после заголовка. Новые записи за size не читаем.
        for (uint64_t left = size - prefix_size; left != 0;) {
            const auto n = static_cast<std::streamsize>(std::min<uint64_t>(left, buffer.size()));
            if (!stream.read(buffer.data(), n) || !out.write(buffer.data(), n)) return false;
            left -= static_cast<uint64_t>(n);
        }
        out.close();
        return bool(out);
    }
};

using Checkpoint_Region_Sources = std::map<std::filesystem::path, Checkpoint_Region_Source>;
