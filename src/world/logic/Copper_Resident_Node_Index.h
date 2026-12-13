#ifndef OPTICRAFT_COPPER_RESIDENT_NODE_INDEX_H
#define OPTICRAFT_COPPER_RESIDENT_NODE_INDEX_H

// Производный пространственный индекс для узлов Copper Logic.
// Не меняет порядок исполнения: gather() возвращает координаты в том же
// лексикографическом порядке, что и std::set<Copper_Logic_Key>.
// Данные сохранения остаются в m_nodes; индекс пересоздаётся при load().

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <set>
#include <vector>

class Copper_Resident_Node_Index {
public:
    using Key = std::array<int, 3>;
    static constexpr int k_chunk_edge = 32;

    static constexpr int floor_chunk(int coordinate) noexcept {
        const int q = coordinate / k_chunk_edge;
        return q - (coordinate % k_chunk_edge < 0 ? 1 : 0);
    }
    static constexpr Key chunk_of(const Key& position) noexcept {
        return {floor_chunk(position[0]), floor_chunk(position[1]), floor_chunk(position[2])};
    }

    bool insert(const Key& position) {
        return m_chunks[chunk_of(position)].insert(position).second;
    }
    bool erase(const Key& position) {
        auto it=m_chunks.find(chunk_of(position));
        if(it==m_chunks.end())return false;
        const bool erased=it->second.erase(position)!=0;
        if(it->second.empty())m_chunks.erase(it);
        return erased;
    }
    void clear() { m_chunks.clear(); }
    void rebuild(const std::set<Key>& nodes) {
        clear();
        for(const Key& position:nodes)insert(position);
    }

    // Only enumerated chunk positions are scanned. World.loaded is still
    // checked per node: test worlds may have finer residency than a chunk.
    // Sorting restores the exact std::set order, regardless of hash-table
    // traversal order or repeated chunk keys supplied by the caller.
    template<class EnumerateChunks,class IsLoaded>
    void gather(EnumerateChunks&& enumerate,IsLoaded&& loaded,std::vector<Key>& out) const {
        out.clear();
        enumerate([&](const Key& chunk) {
            const auto it=m_chunks.find(chunk);
            if(it==m_chunks.end())return;
            for(const Key& position:it->second)
                if(loaded(position))out.push_back(position);
        });
        std::sort(out.begin(),out.end());
        out.erase(std::unique(out.begin(),out.end()),out.end());
    }
    size_t indexed_chunk_count() const noexcept { return m_chunks.size(); }

private:
    std::map<Key,std::set<Key>> m_chunks;
};

#endif
