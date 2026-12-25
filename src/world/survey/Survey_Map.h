#pragma once
#include "world/decoration/Wall_Map_Visual.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <istream>
#include <map>
#include <ostream>
#include <optional>
#include <utility>
#include <limits>
#include <cstdlib>

namespace Survey_Map {
inline constexpr unsigned side=Wall_Map_Visual::side, pixel_count=side*side, max_maps=Wall_Map_Visual::max_slots;
inline constexpr int world_step=4, max_origin=2'500'032;
inline constexpr uint32_t max_id=0x7fff'ffffu;
inline constexpr uint32_t magic=0x3150414du; // little-endian "MAP1"
inline constexpr uint32_t landmark_magic=0x3250414du; // "MAP2"
inline constexpr uint32_t landmark_kinds_magic=0x3350414du; // "MAP3"
inline constexpr uint32_t scaled_magic=0x3450414du; // "MAP4", explicitly stores map scale
inline constexpr unsigned max_zoom=4; // four paper upgrades, 192 -> 3072
enum class Landmark_Kind : uint8_t { Ocean=0, Heathwatch=1 };
inline constexpr unsigned block_span=side*world_step;
static_assert(block_span<=255);
inline constexpr unsigned reveal_radius=6, scan_width=2*reveal_radius+1;
inline constexpr unsigned max_dimension=4095;

inline int floor_div(int v,int by){const int q=v/by,r=v%by;return q-(r<0);}
inline int origin_for_world(int v){return int(side)*floor_div(floor_div(v,world_step),int(side));}

struct Map {
    uint32_t id=0;
    unsigned dimension=0;
    int origin_x=0,origin_z=0;
    std::array<uint32_t,pixel_count> colors{};
    uint32_t landmark=0; // optional local block position: x+1 in low byte, z+1 above
    std::optional<std::pair<int,int>> landmark_world() const noexcept {
        if(!landmark||zoom)return {};
        const unsigned x=landmark&255u,z=landmark>>8u;
        if(dimension!=0||x<1||z<1||x>block_span||z>block_span)return {};
        return std::pair{origin_x*world_step+int(x-1),origin_z*world_step+int(z-1)};
    }
    Landmark_Kind landmark_kind=Landmark_Kind::Ocean;
    unsigned cursor=0; // transient, bounded per active map
    unsigned zoom=0;
    // Transient display cache. Neither field participates in MAP1–4.
    uint8_t wall_slot=0;
    mutable Wall_Map_Visual::Tile_Ptr wall_tile;
    int stride() const noexcept {return world_step*(1<<std::min(zoom,max_zoom));}
    int span() const noexcept {return int(side)*stride();}
    int world_origin_x() const noexcept {return origin_x*stride();}
    int world_origin_z() const noexcept {return origin_z*stride();}
    bool contains(int cell_x,int cell_z)const noexcept{
        return cell_x>=origin_x&&cell_z>=origin_z&&cell_x<origin_x+int(side)&&cell_z<origin_z+int(side);
    }
};
inline bool valid(const Map& m){
    if(m.zoom>max_zoom)return false;
    const auto origin=[&](int v){
        return v%int(side)==0&&(m.zoom?std::abs(int64_t(v))*m.stride()<=int64_t(max_origin)*world_step+m.span():
                                        v>=-max_origin&&v<=max_origin);
    };
    return m.id&&m.id<=max_id&&m.dimension<=max_dimension&&origin(m.origin_x)&&origin(m.origin_z)&&
        (!m.zoom||!m.landmark)&&(!m.landmark||m.landmark_world().has_value())&&
        (m.landmark_kind==Landmark_Kind::Ocean||(m.landmark_kind==Landmark_Kind::Heathwatch&&m.landmark));
}

class Store {
public:
    uint32_t stage_id()const{return maps_.size()<max_maps&&next_<=max_id?next_:0;}
    Map* try_create(unsigned dim,int wx,int wz) {
        const auto id=stage_id();
        Map fresh;
        fresh.id=id;fresh.dimension=dim;fresh.origin_x=origin_for_world(wx);fresh.origin_z=origin_for_world(wz);
        fresh.wall_slot=static_cast<uint8_t>(maps_.size());
        if(!valid(fresh))return nullptr;
        auto [where,ok]=maps_.try_emplace(id,std::move(fresh));
        if(!ok)return nullptr;
        ++next_;return &where->second;
    }
    Map* try_create_landmark(uint32_t expected_id,int wx,int wz,Landmark_Kind kind=Landmark_Kind::Ocean) {
        if(kind!=Landmark_Kind::Ocean&&kind!=Landmark_Kind::Heathwatch)return nullptr;
        if(!expected_id||expected_id!=stage_id())return nullptr;
        auto* map=try_create(0,wx,wz);
        if(!map)return nullptr;
        const auto x=unsigned(wx-map->origin_x*world_step)+1u;
        const auto z=unsigned(wz-map->origin_z*world_step)+1u;
        map->landmark=x|(z<<8u);
        map->landmark_kind=kind;
        return map;
    }
    Map* find(uint32_t id)noexcept{const auto p=maps_.find(id);return p==maps_.end()?nullptr:&p->second;}
    const Map* find(uint32_t id)const noexcept{const auto p=maps_.find(id);return p==maps_.end()?nullptr:&p->second;}
    Wall_Map_Visual::Tile_Ptr wall_pixels(uint32_t id) const {
        const auto* m=find(id);
        if(!m)return {};
        if(!m->wall_tile){
            auto tile=std::make_shared<Wall_Map_Visual::Tile>();
            tile->slot=m->wall_slot;
            std::transform(m->colors.begin(),m->colors.end(),tile->pixels.begin(),
                [](uint32_t c){return c?(c&0xffffffu):Wall_Map_Visual::paper;});
            // An already-known explorer landmark is part of the chart, not
            // exploration. Never paint a player marker or sample the world.
            if(const auto mark=m->landmark_world()){
                const int x=(mark->first-m->world_origin_x())/m->stride();
                const int z=(mark->second-m->world_origin_z())/m->stride();
                const uint32_t ink=m->landmark_kind==Landmark_Kind::Heathwatch?0xc77834:0x47cbd2;
                const auto dot=[&](int dx,int dz,uint32_t color){
                    const int xx=x+dx,zz=z+dz;
                    if(xx>=0&&xx<int(side)&&zz>=0&&zz<int(side))
                        tile->pixels[size_t(zz)*side+size_t(xx)]=color;
                };
                for(int i=-2;i<=2;++i){dot(i,0,0x392c23);dot(0,i,0x392c23);}
                for(int i=-1;i<=1;++i){dot(i,0,ink);dot(0,i,ink);}
            }
            m->wall_tile=std::move(tile);
        }
        return m->wall_tile;
    }
    size_t size()const noexcept{return maps_.size();}
    void clear()noexcept{maps_.clear();next_=1;}
    bool can_enlarge(uint32_t source,unsigned dimension) const noexcept {
        const auto* prior=find(source);
        return stage_id()&&prior&&prior->dimension==dimension&&prior->zoom<max_zoom&&!prior->landmark;
    }

    // Prepare/archive the new ID, then publish payment and delivery together.
    // The caller's commit is transactional; rejection leaves the archive,
    // next ID, source chart, and any extant copies exactly as before.
    template<class Commit>
    bool try_enlarge(uint32_t expected,uint32_t source,unsigned dimension,Commit&& commit) {
        if(!expected||expected!=stage_id()||!can_enlarge(source,dimension))return false;
        const auto& from=*find(source);
        Map out;
        out.id=expected;out.dimension=from.dimension;out.zoom=from.zoom+1;
        out.wall_slot=static_cast<uint8_t>(maps_.size());
        out.origin_x=int(side)*floor_div(from.origin_x,int(side)*2);
        out.origin_z=int(side)*floor_div(from.origin_z,int(side)*2);
        if(!valid(out))return false;
        // Four known cells, or no pixel. A newly enlarged pixel is never
        // painted from a partially fogged quartet. Use the same southeast
        // representative as the live coarse scanner.
        for(unsigned z=0;z<side;z+=2)for(unsigned x=0;x<side;x+=2){
            const size_t i=z*side+x;
            if(!from.colors[i]||!from.colors[i+1]||!from.colors[i+side]||!from.colors[i+side+1])continue;
            const int px=floor_div(from.origin_x+int(x),2)-out.origin_x;
            const int pz=floor_div(from.origin_z+int(z),2)-out.origin_z;
            if(px>=0&&px<int(side)&&pz>=0&&pz<int(side))
                out.colors[size_t(pz)*side+size_t(px)]=from.colors[i+side+1];
        }
        auto [row,inserted]=maps_.try_emplace(expected,std::move(out));
        if(!inserted)return false;
        try{
            if(!commit()){maps_.erase(row);return false;}
        }catch(...){maps_.erase(row);throw;}
        ++next_;
        return true;
    }
    template<class Read>
    static bool survey(Map& m,unsigned dim,int block_x,int block_z,unsigned budget,Read&& read){
        if(m.dimension!=dim)return false;
        const int factor=m.stride()/world_step;
        const int x=floor_div(block_x,m.stride()),z=floor_div(block_z,m.stride());
        const unsigned radius=std::max(1u,reveal_radius/unsigned(factor)), width=2*radius+1, area=width*width;
        bool changed=false;
        for(unsigned i=0;i<std::min(budget,area);++i){
            const auto index=m.cursor++%area;
            if(m.cursor==area)m.cursor=0;
            const int cx=x+int(index%width)-int(radius),cz=z+int(index/width)-int(radius);
            if(!m.contains(cx,cz))continue;
            const auto color=read(cx*factor+factor/2,cz*factor+factor/2);
            if(!color)continue; // no resident, already computed map cell
            auto& prior=m.colors[size_t(cz-m.origin_z)*side+size_t(cx-m.origin_x)];
            if(prior!=color){prior=color;changed=true;}
        }
        if(changed)m.wall_tile.reset();
        return changed;
    }
    bool save(std::ostream& out)const{
        const bool scaled=std::any_of(maps_.begin(),maps_.end(),[](const auto& e){return e.second.zoom!=0;});
        const bool with_landmarks=scaled||std::any_of(maps_.begin(),maps_.end(),[](const auto& e){return e.second.landmark!=0;});
        const bool with_kind=scaled||std::any_of(maps_.begin(),maps_.end(),[](const auto& e){return e.second.landmark_kind!=Landmark_Kind::Ocean;});
        if(!put(out,scaled?scaled_magic:with_kind?landmark_kinds_magic:with_landmarks?landmark_magic:magic)
           ||!put(out,next_)||!put(out,static_cast<uint32_t>(maps_.size())))return false;
        for(const auto& [id,m]:maps_){
            if(!valid(m)||id!=m.id||!put(out,id)||!put(out,m.dimension)||
               !put(out,static_cast<uint32_t>(int64_t(m.origin_x)+max_origin))||
               !put(out,static_cast<uint32_t>(int64_t(m.origin_z)+max_origin)))return false;
            if(with_landmarks&&!put(out,m.landmark))return false;
            if(with_kind&&!put(out,unsigned(m.landmark_kind)))return false;
            if(scaled&&!put(out,m.zoom))return false;
            for(uint32_t c:m.colors)if(!put(out,c))return false;
        }
        return bool(out);
    }
    bool open(std::istream& in){
        uint32_t sig=0,next=0,count=0;
        if(!get(in,sig)||(sig!=magic&&sig!=landmark_magic&&sig!=landmark_kinds_magic&&sig!=scaled_magic)||!get(in,next)||next<1||next>max_id+1u||!get(in,count)||count>max_maps)return false;
        std::map<uint32_t,Map> staged;
        for(uint32_t i=0;i<count;++i){
            Map m;uint32_t dim=0,x=0,z=0;
            if(!get(in,m.id)||m.id>=next||!get(in,dim)||!get(in,x)||!get(in,z)||x>2u*max_origin||z>2u*max_origin)return false;
            m.dimension=dim;m.origin_x=int(x)-max_origin;m.origin_z=int(z)-max_origin;
            if(sig!=magic&&!get(in,m.landmark))return false;
            if(sig==landmark_kinds_magic||sig==scaled_magic){
                uint32_t kind=0;
                if(!get(in,kind)||kind>unsigned(Landmark_Kind::Heathwatch))return false;
                m.landmark_kind=static_cast<Landmark_Kind>(kind);
            }
            if(sig==scaled_magic){uint32_t zoom=0;if(!get(in,zoom)||zoom>max_zoom)return false;m.zoom=zoom;}
            if(!valid(m))return false;
            m.wall_slot=static_cast<uint8_t>(i);
            for(auto& c:m.colors)if(!get(in,c))return false;
            const auto id=m.id;
            if(!staged.emplace(id,std::move(m)).second)return false;
        }
        if(in.peek()!=std::char_traits<char>::eof()||in.bad())return false;
        maps_.swap(staged);next_=next;return true;
    }
private:
    static bool put(std::ostream& out,uint32_t v){
        for(unsigned i=0;i<4;++i)out.put(static_cast<char>((v>>(i*8))&255u));
        return bool(out);
    }
    static bool get(std::istream& in,uint32_t& v){
        v=0;
        for(unsigned i=0;i<4;++i){const int c=in.get();if(c<0)return false;v|=uint32_t(c)<<(i*8);}
        return true;
    }
    std::map<uint32_t,Map> maps_;
    uint32_t next_=1;
};
}
