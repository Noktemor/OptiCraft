#include "world/structures/Dungeon_Layout.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace {
// Собственный генератор с фиксированной последовательностью на всех стандартных библиотеках.
uint32_t next(uint32_t& state) {
    state ^= state << 13u;
    state ^= state >> 17u;
    state ^= state << 5u;
    return state;
}
int roll(uint32_t& state,int n) { return int(next(state)%uint32_t(n)); }
constexpr int kGrid=3,kPitch=15,kStart=8,kSide=55,kHeight=6;
constexpr uint8_t kWall=1,kOpen=2;

struct Plan {
    std::array<uint8_t,kSide*kSide> mask{};
    uint8_t& at(int x,int z) { return mask[std::size_t(z)*kSide+std::size_t(x)]; }
    void wall(int x,int z) {
        if(x>=0&&z>=0&&x<kSide&&z<kSide&&at(x,z)!=kOpen)at(x,z)=kWall;
    }
    void open(int x,int z) {
        if(x>=0&&z>=0&&x<kSide&&z<kSide)at(x,z)=kOpen;
    }
    void room(Dungeon_Room r) {
        for(int z=r.z-r.radius_z-1;z<=r.z+r.radius_z+1;++z)
            for(int x=r.x-r.radius_x-1;x<=r.x+r.radius_x+1;++x)wall(x,z);
        for(int z=r.z-r.radius_z;z<=r.z+r.radius_z;++z)
            for(int x=r.x-r.radius_x;x<=r.x+r.radius_x;++x)open(x,z);
    }
    void passage(int x,int z) {
        for(int dz=-2;dz<=2;++dz)for(int dx=-2;dx<=2;++dx)wall(x+dx,z+dz);
        for(int dz=-1;dz<=1;++dz)for(int dx=-1;dx<=1;++dx)open(x+dx,z+dz);
    }
    void connect(Dungeon_Room a,Dungeon_Room b) {
        int x=a.x,z=a.z;
        while(x!=b.x){x+=(b.x>x?1:-1);passage(x,z);}
        while(z!=b.z){z+=(b.z>z?1:-1);passage(x,z);}
    }
};

uint32_t block_hash(uint32_t seed,int x,int z) {
    uint32_t h=seed^uint32_t(x)*0x9e3779b9u^uint32_t(z)*0x85ebca6bu;
    h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;return h^(h>>16);
}
}

Dungeon_Layout make_dungeon_layout(std::uint32_t seed) {
    uint32_t rng=seed?seed:0xa7934f61u;
    Dungeon_Layout out;
    out.size_x=kSide;out.size_y=kHeight;out.size_z=kSide;
    Plan map;
    // Строим связное дерево комнат: каждая следующая присоединяется к существующей.
    std::array<int,9> room_at{};room_at.fill(-1);
    const int first=4;
    auto add_room=[&](int cell) {
        const int gx=cell%kGrid,gz=cell/kGrid;
        const int x=kStart+kPitch*gx,z=kStart+kPitch*gz;
        out.rooms.push_back({x,z,3+roll(rng,2),3+roll(rng,2)});
        room_at[cell]=int(out.rooms.size())-1;
    };
    add_room(first);
    const int target=5+roll(rng,4);
    while(int(out.rooms.size())<target){
        std::array<std::pair<int,int>,24> frontier{};
        int count=0;
        for(int cell=0;cell<9;++cell)if(room_at[cell]>=0){
            const int gx=cell%3,gz=cell/3;
            for(auto [dx,dz]:{std::pair{1,0},std::pair{-1,0},std::pair{0,1},std::pair{0,-1}}){
                const int x=gx+dx,z=gz+dz;
                if(x<0||x>=3||z<0||z>=3||room_at[z*3+x]>=0)continue;
                frontier[count++]={cell,z*3+x};
            }
        }
        if(!count)break;
        const auto [parent,child]=frontier[roll(rng,count)];
        const int old=room_at[parent];
        add_room(child);
        out.connections.emplace_back(old,room_at[child]);
    }
    // Сначала внешние оболочки, затем помещения, затем проходы: стенка не закроет дверь.
    for(const auto& r:out.rooms)map.room(r);
    for(const auto& [a,b]:out.connections)map.connect(out.rooms[a],out.rooms[b]);
    out.blocks.reserve(15000);
    for(int z=0;z<kSide;++z)for(int x=0;x<kSide;++x){
        const uint8_t m=map.at(x,z);
        if(!m)continue; // Вокруг сооружения исходные природные блоки не затрагиваем.
        const uint32_t h=block_hash(seed,x,z);
        for(int y=0;y<kHeight;++y){
            const bool clear=m==kOpen&&y>=1&&y<kHeight-1;
            const Block_Types t=clear?Block_Types::Air:
                (h%7==0?Block_Types::Mossy_Stone:(h%11==0?Block_Types::Deep_Stone:Block_Types::Stone));
            out.blocks.push_back({x,y,z,t});
        }
    }
    // Independent hash domain: do not consume layout RNG or touch existing room blocks.
    // Keep the lowest-ranked 2 or 3 accessible stone wall cells in the first two rooms.
    if(const uint32_t nest_seed=seed^0xf52efc1bu; block_hash(nest_seed,4,9)%3u==0u){
        std::array<uint32_t,3> ranks{};
        const unsigned limit=2u+block_hash(nest_seed,5,9)%2u;
        for(std::size_t i=0;i<2;++i){
            const auto& r=out.rooms[i];
            for(int z=r.z-r.radius_z-1;z<=r.z+r.radius_z+1;++z)
                for(int x=r.x-r.radius_x-1;x<=r.x+r.radius_x+1;++x){
                    const uint32_t material=block_hash(seed,x,z);
                    if(map.at(x,z)!=kWall||material%7u==0u||material%11u==0u) continue;
                    bool accessible=false;
                    for(auto [dx,dz]:{std::pair{1,0},std::pair{-1,0},std::pair{0,1},std::pair{0,-1}})
                        if(std::abs(x+dx-r.x)<=r.radius_x&&std::abs(z+dz-r.z)<=r.radius_z&&
                           map.at(x+dx,z+dz)==kOpen) accessible=true;
                    if(!accessible) continue;
                    const uint32_t rank=block_hash(nest_seed,x,z);
                    unsigned pos=0;
                    while(pos<out.stone_borer_nest_count&&ranks[pos]<=rank) ++pos;
                    if(pos>=limit) continue;
                    if(out.stone_borer_nest_count<limit) ++out.stone_borer_nest_count;
                    for(unsigned slot=out.stone_borer_nest_count-1;slot>pos;--slot){
                        ranks[slot]=ranks[slot-1];
                        out.stone_borer_nests[slot]=out.stone_borer_nests[slot-1];
                    }
                    ranks[pos]=rank;
                    out.stone_borer_nests[pos]={x,1,z,Block_Types::Infested_Stone};
                }
        }
        if(out.stone_borer_nest_count<2) out.stone_borer_nest_count=0;
    }

    // Сигнальные залы узнаются по мозаике. Само гнездо над центральной
    // плитой пустое; рисунок не занимает проход и не касается соседнего чанка
    // особым способом: он проходит через тот же overlay, что и весь пол.
    const std::array<std::size_t,3> stations{0,out.rooms.size()/2,out.rooms.size()-2};
    for(std::size_t i=0;i<stations.size();++i){
        const auto& room=out.rooms[stations[i]];
        out.signal_stations[i]={room.x,1,room.z,Block_Types::Air};
        for(int dz=-2;dz<=2;++dz)for(int dx=-2;dx<=2;++dx){
            const int ax=std::abs(dx),az=std::abs(dz);
            const bool rim=(ax==2&&az<=1)||(az==2&&ax<=1);
            const bool mark=i==0?(ax+az==1):i==1?(ax==1&&az==1):(ax+az<=1);
            if(rim||mark||(!ax&&!az))
                out.blocks.push_back({room.x+dx,0,room.z+dz,
                    (!ax&&!az)?Block_Types::Obsidian:mark?Block_Types::Mossy_Stone:Block_Types::Deep_Stone});
        }
    }
    // Сундуки и спавнер имеют устойчивые координаты, независимые от порядка генерации чанков.
    const int treasure_count=std::min(3,int(out.rooms.size())/2);
    for(int i=0;i<treasure_count;++i){
        const auto& r=out.rooms[(i*3+1)%out.rooms.size()];
        const Dungeon_Block chest{r.x+2,1,r.z+2,Block_Types::Chest};
        out.chests.push_back(chest);
        out.blocks.push_back(chest);
    }
    const auto& guardian=out.rooms.back();
    out.spawner={guardian.x-2,1,guardian.z+2,Block_Types::Dungeon_Spawner};
    out.blocks.push_back(out.spawner);
    return out;
}
