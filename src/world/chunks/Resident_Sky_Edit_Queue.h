#pragma once
#include "utils/configs/Config_World.h"
#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <unordered_map>
#include <unordered_set>

// Солнечные правки группируются по горизонтальной координате чанка.
// Только резидентные колонки участвуют в выборе следующего задания.
class Resident_Sky_Edit_Queue {
public:
    struct Edit { int world_x=0, world_z=0, min_y=0, max_y=0; };
private:
    using Bucket=std::unordered_map<uint64_t,Edit>;
    std::unordered_map<uint64_t,Bucket> m_columns;
    std::unordered_set<uint64_t> m_active;
    static uint64_t key(int x,int z) noexcept {
        return (uint64_t(uint32_t(x))<<32)|uint32_t(z);
    }
    static int floor_chunk(int v) noexcept {
        return v/Config::chunk_size-(v%Config::chunk_size<0);
    }
public:
    bool empty() const noexcept { return m_columns.empty(); }
    bool active_empty() const noexcept { return m_active.empty(); }
    bool active_contains(int cx,int cz)const noexcept{return m_active.contains(key(cx,cz));}
    bool has_dormant() const noexcept { return m_columns.size()>m_active.size(); }
    void clear() { m_columns.clear(); m_active.clear(); }
    // Вызывается после успешного изменения блока в резидентном чанке.
    void enqueue(int x,int y,int z) {
        const auto column=key(floor_chunk(x),floor_chunk(z));
        auto& bucket=m_columns[column];
        auto [it,inserted]=bucket.try_emplace(key(x,z),Edit{x,z,y,y});
        if (!inserted) {
            it->second.min_y=std::min(it->second.min_y,y);
            it->second.max_y=std::max(it->second.max_y,y);
        }
        m_active.insert(column);
    }
    // Вызывать при регистрации чанка и выгрузке последнего слоя колонки.
    void set_column_resident(int cx,int cz,bool resident) {
        const auto k=key(cx,cz);
        if (!resident) m_active.erase(k);
        else if (m_columns.contains(k)) m_active.insert(k);
    }
    std::optional<Edit> pop_nearest(int player_x,int player_z,bool have_player) {
        if (m_active.empty()) return std::nullopt;
        uint64_t best=0;
        int64_t best_score=std::numeric_limits<int64_t>::max();
        bool found=false;
        for (const auto k:m_active) {
            const int64_t dx=int64_t(int32_t(k>>32))-player_x;
            const int64_t dz=int64_t(int32_t(k))-player_z;
            // Chunk coordinates are world coordinates divided by chunk_size.
            const auto score=have_player?dx*dx+dz*dz:0;
            if (!found || score<best_score || (score==best_score && k<best)) {
                best=k;best_score=score;found=true;
            }
        }
        auto b=m_columns.find(best);
        auto item=b->second.begin();
        const Edit result=item->second;
        b->second.erase(item);
        if (b->second.empty()) {m_active.erase(best);m_columns.erase(b);}
        return result;
    }
};
