#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <cstddef>
#include <span>
namespace Arrival_Source_Masks {
constexpr size_t volume=32768, words=volume/64;
struct Prepared{
    std::array<uint64_t,words> emit{},torch{};
    uint32_t emitterCount=0,torchCount=0;
    template<class ID,class Emitter,class Torch>
    static Prepared make(std::span<const ID> flat,Emitter emitting,Torch flame){
        Prepared out;if(flat.size()!=volume)return out;
        for(size_t r=0;r<words;++r){
            uint64_t e=0,t=0;
            for(size_t b=0;b<64;++b){
                const auto id=flat[r*64+b];
                e|=uint64_t(emitting(id))<<b;t|=uint64_t(flame(id))<<b;
            }
            out.emit[r]=e;out.torch[r]=t;out.emitterCount+=std::popcount(e);out.torchCount+=std::popcount(t);
        }
        return out;
    }
    template<class Visitor>
    static void visit(const std::array<uint64_t,words>& masks,Visitor visitor){
        for(size_t r=0;r<words;++r){
            uint64_t bits=masks[r];
            while(bits){const auto b=std::countr_zero(bits);bits&=bits-1;visitor(uint16_t(r*64+b));}
        }
    }
};
}
