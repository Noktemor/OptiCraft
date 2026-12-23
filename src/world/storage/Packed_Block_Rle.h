#pragma once
#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>
namespace Packed_Block_Rle {
enum class Result { Rle, Raw, Invalid };
// Exact legacy RLE16 payload: native-endian ID, little-endian uint16 run.
// Stop once RLE cannot beat the raw payload. Caller writes actual flat IDs
// if Raw is returned, with the same format decision as the old encoder.
inline Result encode(unsigned bits,std::span<const uint16_t> palette,
                     std::span<const uint64_t> words,size_t count,std::vector<uint8_t>& out){
    out.clear();
    if(palette.empty()||!count||count>SIZE_MAX/2)return Result::Invalid;
    const size_t limit=count*2;
    out.reserve(std::min(limit/8+16,limit));
    uint16_t value=0;size_t pending=0;
    const auto emit=[&](uint16_t id,size_t run){
        while(run){
            if(out.size()+4>=limit){out.clear();return false;}
            const auto n=std::min(run,size_t(65535));
            uint8_t b[2];std::memcpy(b,&id,sizeof(id));
            out.push_back(b[0]);out.push_back(b[1]);
            out.push_back(uint8_t(n));out.push_back(uint8_t(n>>8));run-=n;
        }
        return true;
    };
    const auto append=[&](uint16_t id,size_t run){
        if(pending&&value!=id){
            if(!emit(value,pending))return false;pending=0;
        }
        value=id;pending+=run;return true;
    };
    if(!bits){
        return emit(palette[0],count)?Result::Rle:Result::Raw;
    }
    if(bits!=1&&bits!=2&&bits!=4&&bits!=8&&bits!=16)return Result::Invalid;
    if(words.size()!=(count+(64/bits)-1)/(64/bits))return Result::Invalid;
    const auto runWords=[&]<unsigned Bits>(){
        constexpr unsigned per=64/Bits;
        constexpr uint64_t mask=(uint64_t{1}<<Bits)-1;
        constexpr uint64_t repeated=UINT64_MAX/mask;
        size_t remaining=count;
        for(uint64_t word:words){
            unsigned left=unsigned(std::min(remaining,size_t(per)));
            remaining-=left;
            while(left){
                const uint64_t index=word&mask;
                if(index>=palette.size())return Result::Invalid;
                const uint64_t diff=word^(index*repeated);
                const unsigned run=std::min(left,unsigned(std::countr_zero(diff))/Bits);
                if(!append(palette[index],run))return Result::Raw;
                if(run==left)break;
                word>>=run*Bits;left-=run;
            }
        }
        return emit(value,pending)?Result::Rle:Result::Raw;
    };
    Result result=Result::Invalid;
    switch(bits){
      case 1:result=runWords.template operator()<1>();break;
      case 2:result=runWords.template operator()<2>();break;
      case 4:result=runWords.template operator()<4>();break;
      case 8:result=runWords.template operator()<8>();break;
      case 16:result=runWords.template operator()<16>();break;
    }
    if(result==Result::Invalid)out.clear();
    return result;
}
}
