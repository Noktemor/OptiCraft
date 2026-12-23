#pragma once
#include "utils/configs/Config_World.h"
#include <array>
#include <istream>
#include <ostream>
#include <set>

namespace Snow_Refuge_Residents {
using Key=std::array<int,3>;
inline constexpr int radius=24, world_limit=10'000'000;
inline constexpr std::size_t capacity=8192;
inline constexpr bool valid(Key key) noexcept {
    return key[0]>=-world_limit&&key[0]<=world_limit&&key[2]>=-world_limit&&key[2]<=world_limit&&
           key[1]>Config::world_min_y&&key[1]<Config::world_max_y;
}
class Ledger {
    // A successful discovery is permanent, even if the resident moves, dies
    // or is cured. This non-actor row is saved in the same file as villagers.
    std::set<Key> used_;
public:
    void clear() noexcept {used_.clear();}
    bool available(Key key) const {return valid(key)&&used_.size()<capacity&&!used_.contains(key);}
    bool remember(Key key) {return available(key)&&used_.insert(key).second;}
    void write(std::ostream& out) const {
        for(const auto& key:used_)out<<"S "<<key[0]<<' '<<key[1]<<' '<<key[2]<<'\n';
    }
    bool read_row(std::istream& row) {
        Key key{};
        if(!(row>>key[0]>>key[1]>>key[2]))return false;
        row>>std::ws;
        return row.eof()&&!row.bad()&&remember(key);
    }
};
}
