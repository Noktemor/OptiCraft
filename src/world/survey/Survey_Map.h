#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <istream>
#include <map>
#include <ostream>
#include <utility>
#include <limits>

namespace Survey_Map {
inline constexpr unsigned side=48, pixel_count=side*side, max_maps=256;
inline constexpr int world_step=4, max_origin=2'500'032;
inline constexpr uint32_t max_id=0x7fff'ffffu;
inline constexpr uint32_t magic=0x3150414du; // little-endian "MAP1"
inline constexpr unsigned reveal_radius=6, scan_width=2*reveal_radius+1;
inline constexpr unsigned max_dimension=4095;

inline int floor_div(int v,int by){const int q=v/by,r=v%by;return q-(r<0);}
inline int origin_for_world(int v){return int(side)*floor_div(floor_div(v,world_step),int(side));}

struct Map {
    uint32_t id=0;
    unsigned dimension=0;
    int origin_x=0,origin_z=0;
    std::array<uint32_t,pixel_count> colors{};
    unsigned cursor=0; // transient, bounded per active map
    bool contains(int cell_x,int cell_z)const noexcept{
        return cell_x>=origin_x&&cell_z>=origin_z&&cell_x<origin_x+int(side)&&cell_z<origin_z+int(side);
    }
};
inline bool valid(const Map& m){
    const auto origin=[](int v){return v>=-max_origin&&v<=max_origin&&v%int(side)==0;};
    return m.id&&m.id<=max_id&&m.dimension<=max_dimension&&origin(m.origin_x)&&origin(m.origin_z);
}

class Store {
public:
    uint32_t stage_id()const{return maps_.size()<max_maps&&next_<=max_id?next_:0;}
    Map* try_create(unsigned dim,int wx,int wz) {
        const auto id=stage_id();
        Map fresh;
        fresh.id=id;fresh.dimension=dim;fresh.origin_x=origin_for_world(wx);fresh.origin_z=origin_for_world(wz);
        if(!valid(fresh))return nullptr;
        auto [where,ok]=maps_.try_emplace(id,std::move(fresh));
        if(!ok)return nullptr;
        ++next_;return &where->second;
    }
    Map* find(uint32_t id)noexcept{const auto p=maps_.find(id);return p==maps_.end()?nullptr:&p->second;}
    const Map* find(uint32_t id)const noexcept{const auto p=maps_.find(id);return p==maps_.end()?nullptr:&p->second;}
    size_t size()const noexcept{return maps_.size();}
    void clear()noexcept{maps_.clear();next_=1;}
    template<class Read>
    static bool survey(Map& m,unsigned dim,int block_x,int block_z,unsigned budget,Read&& read){
        if(m.dimension!=dim)return false;
        const int x=floor_div(block_x,world_step),z=floor_div(block_z,world_step);
        bool changed=false;
        for(unsigned i=0;i<std::min(budget,scan_width*scan_width);++i){
            const auto index=m.cursor++%(scan_width*scan_width);
            if(m.cursor==scan_width*scan_width)m.cursor=0;
            const int cx=x+int(index%scan_width)-int(reveal_radius),cz=z+int(index/scan_width)-int(reveal_radius);
            if(!m.contains(cx,cz))continue;
            const auto color=read(cx,cz);
            if(!color)continue; // no resident, already computed map cell
            auto& prior=m.colors[size_t(cz-m.origin_z)*side+size_t(cx-m.origin_x)];
            if(prior!=color){prior=color;changed=true;}
        }
        return changed;
    }
    bool save(std::ostream& out)const{
        if(!put(out,magic)||!put(out,next_)||!put(out,static_cast<uint32_t>(maps_.size())))return false;
        for(const auto& [id,m]:maps_){
            if(!valid(m)||id!=m.id||!put(out,id)||!put(out,m.dimension)||
               !put(out,static_cast<uint32_t>(int64_t(m.origin_x)+max_origin))||
               !put(out,static_cast<uint32_t>(int64_t(m.origin_z)+max_origin)))return false;
            for(uint32_t c:m.colors)if(!put(out,c))return false;
        }
        return bool(out);
    }
    bool open(std::istream& in){
        uint32_t sig=0,next=0,count=0;
        if(!get(in,sig)||sig!=magic||!get(in,next)||next<1||next>max_id+1u||!get(in,count)||count>max_maps)return false;
        std::map<uint32_t,Map> staged;
        for(uint32_t i=0;i<count;++i){
            Map m;uint32_t dim=0,x=0,z=0;
            if(!get(in,m.id)||m.id>=next||!get(in,dim)||!get(in,x)||!get(in,z)||x>2u*max_origin||z>2u*max_origin)return false;
            m.dimension=dim;m.origin_x=int(x)-max_origin;m.origin_z=int(z)-max_origin;
            if(!valid(m))return false;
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
