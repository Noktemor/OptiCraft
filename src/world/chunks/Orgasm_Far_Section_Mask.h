#pragma once
#include "world/chunks/Orgasm_Far_Horizon.h"
#include <bit>
#include <cassert>
namespace Chunk_Residency {
// Current renderer publications, not persisted proof. Separate from the
// X/Z permission mask so one subterranean section cannot erase a surface.
struct Far_Section_Mask {
    static constexpr uint32_t magic=0x4f434653u;
    static constexpr int minY=Config::world_min_chunk_y,maxY=Config::world_max_chunk_y;
    static_assert(maxY-minY<64);
    int x=0,z=0,side=0;
    std::vector<uint64_t> ready; // reference path
    std::vector<uint32_t>* encoded=nullptr;
    size_t readyStart=0,cells=0;
    explicit Far_Section_Mask(const Far_Horizon_Window& window,bool enabled=true,std::vector<uint32_t>* direct=nullptr)
        :x(window.x),z(window.z),side(enabled?window.side:0){
        if(side>0){
            cells=size_t(side)*side;
            if(direct){
                encoded=direct;readyStart=5+window.bits.size();
                // The same owner-local buffer can be reused next frame. Each
                // current word is reset, even when its old capacity is larger.
                encoded->assign(readyStart+cells*2,0u);
            }else ready.resize(cells);
        }
    }
    bool any_ready(size_t i)const noexcept{
        if(i>=cells)return false;
        return encoded?((*encoded)[readyStart+2*i]|(*encoded)[readyStart+2*i+1])!=0:ready[i]!=0;
    }
    bool set(int cx,int cy,int cz)noexcept{
        if(cx<x||cz<z||int64_t(cx)>=int64_t(x)+side||int64_t(cz)>=int64_t(z)+side||cy<minY||cy>maxY)return false;
        const size_t i=size_t(cz-z)*side+cx-x;const unsigned y=unsigned(cy-minY);
        if(encoded){
            auto& w=(*encoded)[readyStart+2*i+(y>>5)];const auto bit=uint32_t{1}<<(y&31);
            const bool fresh=!(w&bit);w|=bit;return fresh;
        }
        auto& w=ready[i];const auto bit=uint64_t{1}<<y;
        const bool fresh=!(w&bit);w|=bit;return fresh;
    }
    bool contains(int cx,int cy,int cz)const noexcept{
        if(cx<x||cz<z||int64_t(cx)>=int64_t(x)+side||int64_t(cz)>=int64_t(z)+side||cy<minY||cy>maxY)return false;
        const size_t i=size_t(cz-z)*side+cx-x;const unsigned y=unsigned(cy-minY);
        return encoded?((*encoded)[readyStart+2*i+(y>>5)]&(uint32_t{1}<<(y&31)))!=0:
            (ready[i]&(uint64_t{1}<<y))!=0;
    }
    // Only section-aware paths may turn a below-only bit into column
    // permission. Keep higher sections excluded even if they have no mesh.
    size_t enable_below(Far_Horizon_Window& w)const noexcept{
        if(side<=0||w.side!=side||w.belowBits.empty())return 0;
        size_t count=0;
        for(size_t q=0;q<w.belowBits.size();++q){
            uint32_t pending=w.belowBits[q];
            while(pending){const auto b=std::countr_zero(pending);pending&=pending-1;
                const size_t i=q*32+b;if(i>=cells)continue;
                if((w.bits[q]&(uint32_t{1}<<b))==0){w.bits[q]|=uint32_t{1}<<b;++count;}
            }
        }
        return count;
    }
    void exclude_above_below(const Far_Horizon_Window& w)noexcept{
        if(side<=0||w.side!=side||w.belowBits.empty())return;
        const int start=std::clamp(w.belowExclusive-minY,0,64);
        const uint64_t blocked=start==64?0:UINT64_MAX<<start;
        for(size_t q=0;q<w.belowBits.size();++q){
            uint32_t pending=w.belowBits[q];
            while(pending){const auto b=std::countr_zero(pending);pending&=pending-1;
                const size_t i=q*32+b;if(i>=cells)continue;
                if(encoded){(*encoded)[readyStart+2*i]|=uint32_t(blocked);(*encoded)[readyStart+2*i+1]|=uint32_t(blocked>>32);}
                else ready[i]|=blocked;
            }
        }
    }
    void finalize_encoded(const Far_Horizon_Window& permitted){
        if(!encoded)return;
        assert(permitted.bits.size()+5==readyStart);
        auto& out=*encoded;out[0]=magic;out[1]=uint32_t(x);out[2]=uint32_t(z);out[3]=uint32_t(side);out[4]=uint32_t(minY);
        std::copy(permitted.bits.begin(),permitted.bits.end(),out.begin()+5);
    }
    std::vector<uint32_t> encode(const Far_Horizon_Window& permitted)const{
        if(encoded){
            auto out=*encoded;out[0]=magic;out[1]=uint32_t(x);out[2]=uint32_t(z);out[3]=uint32_t(side);out[4]=uint32_t(minY);
            std::copy(permitted.bits.begin(),permitted.bits.end(),out.begin()+5);return out;
        }
        std::vector<uint32_t> out;out.reserve(5+permitted.bits.size()+ready.size()*2);
        out.insert(out.end(),{magic,uint32_t(x),uint32_t(z),uint32_t(side),uint32_t(minY)});
        out.insert(out.end(),permitted.bits.begin(),permitted.bits.end());
        for(uint64_t w:ready){out.push_back(uint32_t(w));out.push_back(uint32_t(w>>32));}
        return out;
    }
};
}
