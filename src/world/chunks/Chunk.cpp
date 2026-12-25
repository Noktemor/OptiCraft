#include "world/fluids/Waterlogged.h"
//
// Created by noktemor on 11.02.2026.
//

#include "utils/configs/Config_World.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/lighting/Light_Saved_Roofs.h"
#include "world/blocks/Block_Types.h"
#include "world/blocks/Block_Shapes.h"
#include "math/Math_Helpers.h"
#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "rendering/atlas/Texture_Atlas.h"
#include "utils/logging/Logger.h"
#include "utils/profiling/Profiler.h"
#include <atomic>
#include <cmath>
#include <limits>
#include <algorithm>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <array>
#include <map>
#include <mutex>
#include <unordered_map>

namespace {
    std::atomic<uint64_t> g_mesh_version_counter{0};
    // Номера версий геометрии уникальны на весь процесс (не привязаны к чанку): выгрузили и загрузили заново —
    // новый объект получает новый номер, и видеокарта не примет старые квады за актуальные.
    std::atomic<uint64_t> g_geometry_version_counter{0};
    // Номер объекта чанка (см. Chunk::get_instance_id). Начинается с 1: 0 значит «не привязано к объекту».
    std::atomic<uint64_t> g_chunk_instance_counter{0};
    // Счётчик изменений связности (см. current_connectivity_epoch).
    std::atomic<uint64_t> g_connectivity_epoch{0};

    // Меняется ли связность секций при замене мешей: сравниваем всё, что читает обход достижимости.
    bool same_connectivity(const Chunk_Meshes& a, const Chunk_Meshes& b) {
        for (size_t i = 0; i < a.sections.size(); ++i) {
            const Section_Connectivity& x = a.sections[i].conn;
            const Section_Connectivity& y = b.sections[i].conn;
            if (x.kind != y.kind || x.comp_count != y.comp_count || x.face_begin != y.face_begin ||
                x.face_comps != y.face_comps || x.masks != y.masks) {
                return false;
            }
        }
        return true;
    }
}

uint64_t current_connectivity_epoch() {
    return g_connectivity_epoch.load(std::memory_order_relaxed);
}

// ---------------------------------------------------------------------------
//  Chunk_Block_Grid: палитра + упакованные номера (описание формата — в Chunk.h)
// ---------------------------------------------------------------------------
void Chunk_Block_Grid::apply_bits(uint8_t bits) {
    m_bits = bits;
    m_log_bits = bits == 16 ? 4 : bits == 8 ? 3 : bits == 4 ? 2 : bits == 2 ? 1 : 0;
    m_word_shift = static_cast<uint8_t>(6 - m_log_bits);
    m_slot_mask = static_cast<uint8_t>((1u << m_word_shift) - 1u);
    m_value_mask = bits == 0 ? 0u : (1u << bits) - 1u;
}

void Chunk_Block_Grid::repack(uint8_t new_bits, const uint16_t* remap) {
    // Build packed words with the old decoder still intact. A failed allocation
    // leaves both the old encoding and palette valid.
    if (new_bits == 0) {
        std::vector<uint64_t>().swap(m_words);
        m_shared_words.reset();
        m_word_dict=0;
        apply_bits(0);
        return;
    }
    const size_t per_word = 64u / new_bits;
    std::vector<uint64_t> words(voxel_count / per_word);
    for (size_t w = 0; w < words.size(); ++w) {
        uint64_t packed = 0;
        for (size_t k = 0; k < per_word; ++k) {
            const uint16_t old_index = index_at(w * per_word + k);
            const uint16_t next = remap ? remap[old_index] : old_index;
            packed |= static_cast<uint64_t>(next) << (k * new_bits);
        }
        words[w] = packed;
    }
    m_words.swap(words);
    m_shared_words.reset();
    m_word_dict=0;
    apply_bits(new_bits);
}

uint16_t Chunk_Block_Grid::palette_index_for(Block_ID block_id, bool reuse_empty) {
    for (size_t i = 0; i < m_palette.size(); ++i) {
        if (m_palette[i] == block_id) return static_cast<uint16_t>(i);
    }
    // Запись, которую больше никто не использует (блок целиком заменили), можно занять
    // повторно — так палитра не растёт при активной правке чанка.
    for (size_t i = 0; i < m_palette.size(); ++i) {
        if (reuse_empty && m_counts[i] == 0) {
            m_palette[i] = block_id;
            return static_cast<uint16_t>(i);
        }
    }
    // Reserve both arrays before changing the encoding or their logical lengths.
    const size_t required = m_palette.size() + 1;
    if (m_palette.capacity() < required)
        m_palette.reserve(std::max(required, m_palette.capacity() * 2));
    if (m_counts.capacity() < required)
        m_counts.reserve(std::max(required, m_counts.capacity() * 2));
    // Палитра переполнилась для текущей ширины — расширяем её (1 -> 2 -> 4 -> 8 -> 16 бит).
    if (m_palette.size() >= capacity_for_bits(m_bits)) {
        repack(bits_for_palette(m_palette.size() + 1));
    }
    m_palette.push_back(block_id);
    m_counts.push_back(0);
    return static_cast<uint16_t>(m_palette.size() - 1);
}

void Chunk_Block_Grid::assign_flat(const Block_ID* flat) {
    // libc compares words in vectors: completely uniform volumes skip both
    // palette passes (and release unused compressed data).
    if(std::memcmp(flat,flat+1,(voxel_count-1)*sizeof(Block_ID))==0){
        fill(static_cast<Block_Types>(flat[0]));
        return;
    }
    // Reuse thread-local scratch, but do not poison it when allocation fails.
    // All destination capacity is reserved before replacing any live data.
    struct Slot { Block_ID id; uint16_t count; };
    thread_local std::vector<uint32_t> slot_of(k_max_block_types, 0xFFFFFFFFu);
    thread_local std::vector<Slot> slots;
    struct Reset_Slots {
        std::vector<uint32_t>& lookup;
        std::vector<Slot>& used;
        ~Reset_Slots() {
            for (const auto& slot : used) lookup[slot.id] = 0xFFFFFFFFu;
            used.clear();
        }
    } reset{slot_of,slots};
    static const bool bulkRuns=[]{
        const char* v=std::getenv("OPTICRAFT_GRID_ASSIGN_RUNS");return !v||v[0]!='0';
    }();
    const auto countId=[&](Block_ID id,uint16_t count){
        if(slot_of[id]==0xFFFFFFFFu){
            slots.push_back({id,0});
            slot_of[id]=static_cast<uint32_t>(slots.size()-1);
        }
        slots[slot_of[id]].count+=count;
    };
    if(bulkRuns){
        constexpr size_t group=16;static_assert(voxel_count%group==0);
        for(size_t i=0;i<voxel_count;i+=group){
            if(std::memcmp(flat+i,flat+i+1,(group-1)*sizeof(Block_ID))==0)
                countId(flat[i],group);
            else for(size_t k=0;k<group;++k)countId(flat[i+k],1);
        }
    }else for(size_t i=0;i<voxel_count;++i)countId(flat[i],1);
    const uint8_t bits = bits_for_palette(slots.size());
    const size_t word_count = bits ? voxel_count / (64u / bits) : 0;
    m_palette.reserve(slots.size());
    m_counts.reserve(slots.size());
    m_words.reserve(word_count);

    m_initial_sky_cache.reset();
    m_palette.resize(slots.size());
    m_counts.resize(slots.size());
    for (size_t i = 0; i < slots.size(); ++i) {
        m_palette[i] = slots[i].id;
        m_counts[i] = slots[i].count;
    }
    m_words.resize(word_count);
    m_shared_words.reset();
    m_word_dict=0;
    apply_bits(bits);
    m_meta.clear();
    const auto pack=[&]<unsigned Bits>(){
        constexpr size_t per_word=64u/Bits;
        for(size_t w=0;w<word_count;++w){
            uint64_t packed=0;
            const Block_ID* src=flat+w*per_word;
            if(bulkRuns&&std::memcmp(src,src+1,(per_word-1)*sizeof(Block_ID))==0){
                constexpr uint64_t repeated=UINT64_MAX/((uint64_t{1}<<Bits)-1);
                packed=uint64_t(slot_of[src[0]])*repeated;
            }else for(size_t k=0;k<per_word;++k)packed|=uint64_t(slot_of[src[k]])<<(k*Bits);
            m_words[w]=packed;
        }
    };
    switch(bits){
        case 1:pack.template operator()<1>();break;
        case 2:pack.template operator()<2>();break;
        case 4:pack.template operator()<4>();break;
        case 8:pack.template operator()<8>();break;
        case 16:pack.template operator()<16>();break;
    }
}

void Chunk_Block_Grid::unpack(Block_ID* out) const {
    if (m_bits == 0) {
        std::fill_n(out, voxel_count, m_palette[0]);
        return;
    }
    static const bool fast=[]{
        const char* v=std::getenv("OPTICRAFT_GRID_FAST_UNPACK");return !v||v[0]!='0';
    }();
    if(fast){
        const auto decode=[&]<unsigned Bits,bool dense>(){
            constexpr size_t per=64/Bits;
            constexpr uint64_t mask=(uint64_t{1}<<Bits)-1,repeated=UINT64_MAX/mask;
            const Block_ID* palette=m_palette.data();
            for(size_t w=0;w<voxel_count/per;++w){
                uint64_t word;
                if constexpr(dense)word=m_words[w];else word=word_at(w);
                auto* target=out+w*per;
                if constexpr(Bits<=8){
                    const auto code=word&mask;
                    if(word==code*repeated){std::fill_n(target,per,palette[code]);continue;}
                }
                for(size_t k=0;k<per;++k,word>>=Bits)target[k]=palette[word&mask];
            }
        };
        const auto dispatch=[&]<unsigned Bits>(){
            if(m_word_dict)decode.template operator()<Bits,false>();
            else decode.template operator()<Bits,true>();
        };
        switch(m_bits){
          case 1:dispatch.template operator()<1>();return;
          case 2:dispatch.template operator()<2>();return;
          case 4:dispatch.template operator()<4>();return;
          case 8:dispatch.template operator()<8>();return;
          case 16:dispatch.template operator()<16>();return;
        }
    }
    const size_t per_word = static_cast<size_t>(1) << m_word_shift;
    size_t i = 0;
    for(size_t w=0;w<voxel_count/per_word;++w){
        uint64_t word=word_at(w);
        for(size_t k=0;k<per_word;++k){
            out[i++]=m_palette[word&m_value_mask];
            word>>=m_bits;
        }
    }
}

bool Chunk_Block_Grid::project_opaque_tops(std::span<const uint8_t> map,std::span<int8_t> tops,
        const std::array<uint16_t,Config::chunk_height>& counts)const noexcept {
    constexpr size_t cols=Config::chunk_size*Config::chunk_size;
    static_assert(cols==1024&&Config::chunk_height==32);
    if(map.size()<m_palette.size()||tops.size()!=cols)return false;
    std::fill(tops.begin(),tops.end(),int8_t(-1));
    if(!m_bits){if(map[0]&2)std::fill(tops.begin(),tops.end(),int8_t(Config::chunk_height-1));return true;}
    static const bool bitProjection=[]{
        const char* v=std::getenv("OPTICRAFT_GRID_OPAQUE_BIT_PROJECTION");return !v||v[0]!='0';
    }();
    const auto scan=[&]<unsigned Bits,bool dense>(){
        constexpr size_t per=64/Bits;
        constexpr uint64_t codeMask=(uint64_t{1}<<Bits)-1,repeated=UINT64_MAX/codeMask;
        constexpr uint64_t pendingMask=[](){if constexpr(per==64)return UINT64_MAX;else return (uint64_t{1}<<per)-1;}();
        constexpr uint64_t lanes=0x5555555555555555ull;
        std::array<uint64_t,4> opaque{};
        if constexpr(Bits<=2)if(bitProjection){
            for(size_t i=0;i<std::min(m_palette.size(),size_t{1}<<Bits);++i)
                opaque[i]=(map[i]&2)?(Bits==1?UINT64_MAX:lanes):0;
        }
        std::array<uint64_t,3> minority{};
        size_t minorityCount=0;
        bool minorityOpaque=false;
        if constexpr(Bits==4)if(bitProjection){
            size_t solids=0;
            for(size_t i=0;i<m_palette.size();++i)solids+=bool(map[i]&2);
            minorityOpaque=solids<=m_palette.size()-solids;
            for(size_t i=0;i<m_palette.size();++i)if(bool(map[i]&2)==minorityOpaque){
                if(minorityCount<minority.size())minority[minorityCount]=i*repeated;
                ++minorityCount;
            }
        }
        std::array<uint64_t,cols/64> unresolved;unresolved.fill(UINT64_MAX);
        size_t remaining=cols;
        for(int y=Config::chunk_height-1;y>=0&&remaining;--y){
            if(!counts[y])continue;
            const size_t row=size_t(y)*cols/per;
            for(size_t w=0;w<cols/per;++w){
                const size_t base=w*per,index=base>>6,offset=base&63;
                const uint64_t pending=(unresolved[index]>>offset)&pendingMask;
                if(!pending)continue;
                uint64_t word;
                if constexpr(dense)word=m_words[row+w];else word=word_at(row+w);
                const uint64_t code=word&codeMask;
                uint64_t found=0;
                if(word==code*repeated){if(map[code]&2)found=pending;}
                else{
                    const auto scalar=[&]{
                        auto bits=pending;
                        while(bits){const unsigned at=std::countr_zero(bits);bits&=bits-1;
                            if(map[(word>>(at*Bits))&codeMask]&2)found|=uint64_t{1}<<at;}
                    };
                    if constexpr(Bits==1){
                        if(bitProjection)found=((~word&opaque[0])|(word&opaque[1]))&pending;
                        else scalar();
                    }else if constexpr(Bits==2){
                        if(bitProjection){
                            const uint64_t lo=word&lanes,hi=(word>>1)&lanes;
                            uint64_t value=((~lo&~hi&opaque[0])|(lo&~hi&opaque[1])|
                                            (~lo&hi&opaque[2])|(lo&hi&opaque[3]));
                            // Gather the even bit positions into 32 consecutive column bits.
                            value=(value|(value>>1))&0x3333333333333333ull;
                            value=(value|(value>>2))&0x0f0f0f0f0f0f0f0full;
                            value=(value|(value>>4))&0x00ff00ff00ff00ffull;
                            value=(value|(value>>8))&0x0000ffff0000ffffull;
                            value=(value|(value>>16))&0x00000000ffffffffull;
                            found=value&pending;
                        }else scalar();
                    }else if constexpr(Bits==4){
                        if(bitProjection&&minorityCount<=minority.size()){
                            const auto match=[&](uint64_t pattern){
                                const uint64_t v=word^pattern;
                                return ~(v|(v>>1)|(v>>2)|(v>>3))&0x1111111111111111ull;
                            };
                            uint64_t value=0;
                            if(minorityCount>0)value=match(minority[0]);
                            if(minorityCount>1)value|=match(minority[1]);
                            if(minorityCount>2)value|=match(minority[2]);
                            if(!minorityOpaque)value=(~value)&0x1111111111111111ull;
                            value=(value|(value>>3))&0x0303030303030303ull;
                            value=(value|(value>>6))&0x000f000f000f000full;
                            value=(value|(value>>12))&0x000000ff000000ffull;
                            value=(value|(value>>24))&0x000000000000ffffull;
                            found=value&pending;
                        }else scalar();
                    }else scalar();
                }
                if(!found)continue;
                unresolved[index]&=~(found<<offset);remaining-=std::popcount(found);
                if(bitProjection&&found==pendingMask)std::fill_n(tops.data()+base,per,int8_t(y));
                else while(found){const unsigned at=std::countr_zero(found);found&=found-1;tops[base+at]=int8_t(y);}
                if(!remaining)break;
            }
        }
    };
    const auto dispatch=[&]<unsigned Bits>(){if(m_word_dict)scan.template operator()<Bits,false>();else scan.template operator()<Bits,true>();};
    switch(m_bits){
        case 1:dispatch.template operator()<1>();break;case 2:dispatch.template operator()<2>();break;
        case 4:dispatch.template operator()<4>();break;case 8:dispatch.template operator()<8>();break;
        case 16:dispatch.template operator()<16>();break;default:return false;
    }
    return true;
}

bool Chunk_Block_Grid::unpack_palette_bytes(std::span<const uint8_t> map,std::span<uint8_t> out) const noexcept {
    if(map.size()<m_palette.size()||out.size()!=voxel_count)return false;
    if(!m_bits){std::fill_n(out.data(),voxel_count,map[0]);return true;}
    const auto decode=[&]<unsigned Bits,bool dense>(){
        constexpr size_t per=64/Bits;
        constexpr uint64_t mask=(uint64_t{1}<<Bits)-1,repeated=UINT64_MAX/mask;
        const auto* paletteBytes=map.data();
        for(size_t w=0;w<voxel_count/per;++w){
            uint64_t word;
            if constexpr(dense)word=m_words[w];else word=word_at(w);
            auto* target=out.data()+w*per;
            if constexpr(Bits<=8){
                const auto code=word&mask;
                if(word==code*repeated){std::fill_n(target,per,paletteBytes[code]);continue;}
            }
            for(size_t k=0;k<per;++k,word>>=Bits)target[k]=paletteBytes[word&mask];
        }
    };
    const auto dispatch=[&]<unsigned Bits>(){
        if(m_word_dict)decode.template operator()<Bits,false>();else decode.template operator()<Bits,true>();
    };
    switch(m_bits){
      case 1:dispatch.template operator()<1>();break;
      case 2:dispatch.template operator()<2>();break;
      case 4:dispatch.template operator()<4>();break;
      case 8:dispatch.template operator()<8>();break;
      case 16:dispatch.template operator()<16>();break;
      default:return false;
    }
    return true;
}

void Chunk_Block_Grid::copy_palette_words(std::vector<uint64_t>& out) const {
    if(!m_word_dict){out=m_words;return;}
    const auto& encoded=m_shared_words?*m_shared_words:m_words;
    const size_t size=voxel_count/(64u/m_bits);
    out.resize(size);
    const auto decode=[&]<unsigned Bits>(){
        constexpr uint64_t mask=(uint64_t{1}<<Bits)-1;
        constexpr size_t per_word=64/Bits;
        if(m_sparse_word_dict){
            // Последовательная распаковка не вычисляет ранг бита на каждом
            // слове: заполняем группу частым значением и читаем исключения подряд.
            const size_t groups=(size+63)/64;
            const auto* headers=encoded.data()+m_word_dict;
            const auto* stream=headers+2*groups;
            for(size_t g=0;g<groups;++g){
                const uint64_t info=headers[2*g+1];
                auto* target=out.data()+g*64;
                std::fill_n(target,std::min(size-g*64,size_t{64}),encoded[info>>32]);
                size_t i=uint32_t(info);
                for(uint64_t bits=headers[g*2];bits;bits&=bits-1,++i){
                    const auto code=(stream[i/per_word]>>(i%per_word*Bits))&mask;
                    target[std::countr_zero(bits)]=encoded[code];
                }
            }
            return;
        }
        const auto* stream=encoded.data()+m_word_dict;
        size_t i=0;
        for(;i+per_word<=size;i+=per_word){
            uint64_t word=stream[i/per_word];
            for(size_t j=0;j<per_word;++j,word>>=Bits)out[i+j]=encoded[word&mask];
        }
        if(i<size){
            uint64_t word=stream[i/per_word];
            for(;i<size;++i,word>>=Bits)out[i]=encoded[word&mask];
        }
    };
    switch(m_word_dict_bits){
        case 1:decode.template operator()<1>();break;
        case 2:decode.template operator()<2>();break;
        case 4:decode.template operator()<4>();break;
        case 8:decode.template operator()<8>();break;
        case 16:decode.template operator()<16>();break;
        default:for(size_t i=0;i<size;++i)out[i]=word_at(i);break;
    }
}

void Chunk_Block_Grid::ensure_dense_words(){
    if(!m_word_dict)return;
    std::vector<uint64_t> dense;
    copy_palette_words(dense);
    m_words.swap(dense);
    m_shared_words.reset();
    m_word_dict=0;
}

void Chunk_Block_Grid::compress_readmostly(){
    if(m_word_dict || m_words.empty())return;
    // Fixed bounded candidate dictionary; no allocations per entry. Reject
    // high-entropy chunks early and preserve the existing representation.
    struct Scratch {
        std::array<uint64_t,512> dictionary;
        std::array<uint16_t,1024> slot;
        std::array<uint16_t,voxel_count/4> index;
    };
    static thread_local Scratch work;
    work.slot.fill(UINT16_MAX);
    size_t count=0;
    static const bool groupShortcut=[]{const char* v=std::getenv("OPTICRAFT_GRID_COMPRESS_GROUPS");return !v||v[0]!='0';}();
    const size_t groups=(m_words.size()+63)/64;
    // A few cheap endpoint probes avoid adding the group scan to dense,
    // high-entropy chunks. An unproven group always follows the old path.
    const bool uniformGroups=groupShortcut&&m_words.size()>=128&&
        (m_words.front()==m_words[63]||m_words.back()==m_words[m_words.size()-64]||
         m_words[m_words.size()/2]==m_words[m_words.size()/2+63]);
    std::array<uint16_t,voxel_count/4/64> commonGroups;
    if(uniformGroups)commonGroups.fill(UINT16_MAX);
    const auto lookup=[&](uint64_t word)->uint16_t{
        uint64_t key=word;key^=key>>33;key*=0xff51afd7ed558ccdull;key^=key>>33;
        size_t j=key&(work.slot.size()-1);
        while(work.slot[j]!=UINT16_MAX && work.dictionary[work.slot[j]]!=word)
            j=(j+1)&(work.slot.size()-1);
        if(work.slot[j]==UINT16_MAX){
            if(count==work.dictionary.size())return UINT16_MAX;
            work.dictionary[count]=word;
            work.slot[j]=uint16_t(count++);
        }
        return work.slot[j];
    };
    if(uniformGroups){
        for(size_t g=0;g<groups;++g){
            const size_t first=g*64,last=std::min(first+64,m_words.size());
            const auto* words=m_words.data()+first;
            if(last-first==1||std::memcmp(words,words+1,(last-first-1)*sizeof(uint64_t))==0){
                const auto code=lookup(*words);if(code==UINT16_MAX)return;
                std::fill_n(work.index.data()+first,last-first,code);
                commonGroups[g]=code;
            }else for(size_t i=first;i<last;++i){
                const auto code=lookup(m_words[i]);if(code==UINT16_MAX)return;
                work.index[i]=code;
            }
        }
    }else for(size_t i=0;i<m_words.size();++i){
        // Keep the original tight hash loop for high-entropy inputs.
        const uint64_t word=m_words[i];
        uint64_t key=word;key^=key>>33;key*=0xff51afd7ed558ccdull;key^=key>>33;
        size_t j=key&(work.slot.size()-1);
        while(work.slot[j]!=UINT16_MAX && work.dictionary[work.slot[j]]!=word)
            j=(j+1)&(work.slot.size()-1);
        if(work.slot[j]==UINT16_MAX){
            if(count==work.dictionary.size())return;
            work.dictionary[count]=word;
            work.slot[j]=uint16_t(count++);
        }
        work.index[i]=work.slot[j];
    }
    const unsigned bits=count<=2?1u:count<=4?2u:count<=16?4u:count<=256?8u:16u;
    const size_t dense_words=count+(m_words.size()*bits+63)/64;
    std::array<uint64_t,(voxel_count/4/64)*2> masks;
    size_t exceptions=0;
    for(size_t g=0;g<groups;++g){
        const size_t first=g*64,last=std::min(first+64,m_words.size());
        if(uniformGroups&&commonGroups[g]!=UINT16_MAX){
            masks[g*2]=0;
            masks[g*2+1]=(uint64_t(commonGroups[g])<<32)|exceptions;
            continue;
        }
        // Per-group common value (majority candidate). A sparse exception
        // stream keeps random access through a bitmap and a prefix rank.
        uint16_t common=work.index[first];
        int votes=0;
        for(size_t i=first;i<last;++i){
            if(!votes){common=work.index[i];votes=1;}
            else votes+=work.index[i]==common?1:-1;
        }
        uint64_t mask=0;
        for(size_t i=first;i<last;++i)if(work.index[i]!=common)mask|=uint64_t{1}<<(i-first);
        masks[g*2]=mask;
        masks[g*2+1]=(uint64_t(common)<<32)|exceptions;
        exceptions+=std::popcount(mask);
    }
    const size_t sparse_words=count+groups*2+(exceptions*bits+63)/64;
    // Prefer direct decode at similar sizes. Hot edits expand once.
    const bool sparse=sparse_words*8<dense_words*7;
    const size_t words=sparse?sparse_words:dense_words;
    if(words*4>m_words.size()*3)return;
    std::vector<uint64_t> packed(words,0);
    std::copy_n(work.dictionary.data(),count,packed.data());
    if(sparse){
        std::copy_n(masks.data(),groups*2,packed.data()+count);
        const size_t base=count+groups*2;
        size_t i=0;
        for(size_t g=0;g<groups;++g){
            for(uint64_t mask=masks[g*2];mask;mask&=mask-1){
                const auto index=work.index[g*64+std::countr_zero(mask)];
                const size_t pos=(i++)*bits;
                packed[base+(pos>>6)]|=uint64_t(index)<<(pos&63);
            }
        }
    }else for(size_t i=0;i<m_words.size();++i){
        const size_t pos=i*bits;
        packed[count+(pos>>6)]|=uint64_t(work.index[i])<<(pos&63);
    }
    m_words.swap(packed);
    m_word_dict=uint16_t(count);
    m_word_dict_bits=uint8_t(bits);
    m_sparse_word_dict=sparse;
    if(m_words.size()>=16 && m_words.size()<=256){
        // Share repeated *encoded index* payloads across chunks. Palettes
        // and metadata remain per chunk; matching requires exact words even
        // on a hash collision. Weak bounded shards cannot pin unloaded data.
        struct Shard {
            std::mutex mutex;
            std::unordered_map<uint64_t,std::weak_ptr<const std::vector<uint64_t>>> cache;
        };
        static std::array<Shard,16> shards;
        uint64_t hash=0xcbf29ce484222325ull;
        for(uint64_t w:m_words)hash=(hash^w)*1099511628211ull;
        auto& shard=shards[(hash^(hash>>32))&15u];
        std::lock_guard lock(shard.mutex);
        const auto it=shard.cache.find(hash);
        if(it!=shard.cache.end()){
            if(auto same=it->second.lock();same && *same==m_words){
                m_shared_words=std::move(same);
                std::vector<uint64_t>().swap(m_words);
                return;
            }
        }
        m_shared_words=std::make_shared<const std::vector<uint64_t>>(std::move(m_words));
        if(shard.cache.size()>=256)shard.cache.clear();
        shard.cache.insert_or_assign(hash,m_shared_words);
    }
}

void Chunk_Block_Grid::unpack_meta(uint8_t* out) const {
    std::memset(out, 0, voxel_count);
    for(const auto word:m_meta)out[Chunk_MetaWord::index(word)]=Chunk_MetaWord::value(word);
}

void Chunk_Block_Grid::compact() {
    size_t live = 0;
    for (const uint16_t c : m_counts) {
        if (c > 0) ++live;
    }
    if (live == m_palette.size() && bits_for_palette(live) == m_bits) return;

    std::vector<uint16_t> remap(m_palette.size(), 0);
    std::vector<Block_ID> new_palette;
    std::vector<uint16_t> new_counts;
    for (size_t i = 0; i < m_palette.size(); ++i) {
        if (m_counts[i] == 0) continue;
        remap[i] = static_cast<uint16_t>(new_palette.size());
        new_palette.push_back(m_palette[i]);
        new_counts.push_back(m_counts[i]);
    }
    repack(bits_for_palette(new_palette.size()), remap.data());
    m_palette = std::move(new_palette);
    m_counts = std::move(new_counts);
}


Chunk::Chunk(int chunk_x, int chunk_y, int chunk_z, const World_Generator& generator)
    : m_chunk_x(chunk_x)
    , m_chunk_y(chunk_y)
    , m_chunk_z(chunk_z)
    , m_world_generator(&generator)
{
    // Сетка блоков создаётся целиком из воздуха (палитра из одной записи) — заполнять нечем.
    // Номер объекта нужен потому, что позиция в мире не отличает объект от его замены: выгрузили
    // и загрузили заново — позиция та же, а результат задачи, снятой для старого объекта, применять нельзя.
    m_instance_id = ++g_chunk_instance_counter;
    m_dimension = generator.get_dimension_id();
    m_column_top_opaque.fill(-1);
}

namespace {
// Scan only layers that can contain an opaque block. Collect in byte scratch
// before packing, and stop once every column has found its top.
void pack_opaque_tops(Chunk_Height_Map& out,const Block_ID* flat,const bool* transparent,
                      const std::array<uint16_t,Config::chunk_height>& counts){
    constexpr size_t cols=Chunk_Height_Map::count;
    std::array<int8_t,cols> top;
    top.fill(-1);
    size_t remaining=cols;
    for(int y=Config::chunk_height-1;y>=0 && remaining;--y){
        if(!counts[y])continue;
        const auto* row=flat+size_t(y)*cols;
        for(size_t i=0;i<cols;++i)if(top[i]<0 && !transparent[row[i]]){
            top[i]=int8_t(y);--remaining;
        }
    }
    out.assign(top);
}
bool grid_direct_heightmap_enabled()noexcept{
    static const bool enabled=[]{const char* v=std::getenv("OPTICRAFT_GRID_DIRECT_HEIGHTMAP");return !v||v[0]!='0';}();
    return enabled;
}
// Stable per-palette byte projection: bit0 is occupancy, bit1 opaque.
// Common palettes fit in stack scratch, unknown IDs retain legacy path.
std::array<uint8_t,Chunk_Block_Grid::voxel_count>& grid_heightmap_scratch()noexcept{
    static thread_local std::array<uint8_t,Chunk_Block_Grid::voxel_count> scratch;
    return scratch;
}
bool grid_heightmap_palette(const Chunk_Block_Grid& grid,std::array<uint8_t,256>& bytes){
    if(!grid_direct_heightmap_enabled()||grid.palette().size()>256)return false;
    const auto& r=Block_Registry::get_instance();
    const auto* transparent=r.sky_transparent_table();
    const auto air=static_cast<Block_ID>(Block_Types::Air);
    for(size_t i=0;i<grid.palette().size();++i){
        const auto id=grid.palette()[i];
        if(size_t(id)>=r.id_capacity())return false;
        bytes[i]=uint8_t((id!=air?1:0)|(!transparent[id]?2:0));
    }
    return true;
}
bool grid_heightmap_bytes(const Chunk_Block_Grid& grid,std::span<uint8_t> out){
    std::array<uint8_t,256> bytes{};
    return grid_heightmap_palette(grid,bytes)&&grid.unpack_palette_bytes(bytes,out);
}
void pack_opaque_tops_bytes(Chunk_Height_Map& out,const uint8_t* flags,
                            const std::array<uint16_t,Config::chunk_height>& counts){
    constexpr size_t cols=Chunk_Height_Map::count;
    std::array<int8_t,cols> top;top.fill(-1);
    size_t remaining=cols;
    for(int y=Config::chunk_height-1;y>=0&&remaining;--y){
        if(!counts[y])continue;
        const auto* row=flags+size_t(y)*cols;
        for(size_t i=0;i<cols;++i)if(top[i]<0&&(row[i]&2)){
            top[i]=int8_t(y);--remaining;
        }
    }
    out.assign(top);
}
}

void Chunk::recalculate_metadata() {
    m_layer_block_count.fill(0);
    if (m_blocks.is_uniform()) {
        const Block_ID id = static_cast<Block_ID>(m_blocks.uniform_block());
        if (id != static_cast<Block_ID>(Block_Types::Air)) {
            m_layer_block_count.fill(Config::chunk_size * Config::chunk_size);
        }
        m_column_top_opaque.fill(Block_Registry::get_instance().sky_transparent_table()[id]
            ? -1 : Config::chunk_height - 1);
        return;
    }

    auto& heightFlags=grid_heightmap_scratch();
    if(grid_heightmap_bytes(m_blocks,heightFlags)){
        constexpr int layer=Config::chunk_size*Config::chunk_size;
        for(int y=0;y<Config::chunk_height;++y){
            const auto* row=heightFlags.data()+size_t(y)*layer;int count=0;
            for(int i=0;i<layer;++i)count+=row[i]&1;
            m_layer_block_count[y]=uint16_t(count);
        }
        pack_opaque_tops_bytes(m_column_top_opaque,heightFlags.data(),m_layer_block_count);
        return;
    }
    static thread_local std::array<Block_ID, Chunk_Block_Grid::voxel_count> flat;
    m_blocks.unpack(flat.data());
    const bool* sky_transparent = Block_Registry::get_instance().sky_transparent_table();
    constexpr int layer = Config::chunk_size * Config::chunk_size;
    const Block_ID air = static_cast<Block_ID>(Block_Types::Air);
    for (int y = 0; y < Config::chunk_height; ++y) {
        const Block_ID* row = flat.data() + static_cast<size_t>(y) * layer;
        int count = 0;
        for (int i = 0; i < layer; ++i) count += (row[i] != air);
        m_layer_block_count[y] = count;
    }
    pack_opaque_tops(m_column_top_opaque,flat.data(),sky_transparent,m_layer_block_count);
}

// Строит карту высот одним последовательным проходом по распакованной сетке. В отличие
// от поиска неба для каждого вокселя, это делается один раз при генерации/загрузке чанка.
void Chunk::recalculate_column_heightmap() {
    if (m_blocks.is_uniform()) {
        const Block_ID id = static_cast<Block_ID>(m_blocks.uniform_block());
        m_column_top_opaque.fill(Block_Registry::get_instance().sky_transparent_table()[id]
            ? -1 : Config::chunk_height - 1);
        return;
    }

    std::array<uint8_t,256> paletteFlags{};
    std::array<int8_t,Chunk_Height_Map::count> tops;
    if(grid_heightmap_palette(m_blocks,paletteFlags)&&m_blocks.project_opaque_tops(paletteFlags,tops,m_layer_block_count)){
        m_column_top_opaque.assign(tops);
        return;
    }
    static thread_local std::array<Block_ID, Chunk_Block_Grid::voxel_count> flat;
    m_blocks.unpack(flat.data());
    const bool* sky_transparent = Block_Registry::get_instance().sky_transparent_table();
    pack_opaque_tops(m_column_top_opaque,flat.data(),sky_transparent,m_layer_block_count);
}

void Chunk::generate_blocks() {
    if (!m_world_generator) {
        LOG_ERROR("Chunk::generate_blocks: World_Generator is nullptr!");
        return;
    }

    if (m_world_generator->chunk_is_definitely_air(m_chunk_x, m_chunk_y, m_chunk_z)) {
        finish_generation(true);
        return;
    }

    // Генерация базового террейна. При пакетной загрузке этот вызов выполняется
    // для нескольких вертикальных чанков сразу через World_Generator::generate_chunk_column.
    m_world_generator->generate_chunk(m_blocks, m_chunk_x, m_chunk_y, m_chunk_z);
    finish_generation(false);
}

void Chunk::finish_generation(bool already_known_air, bool layer_metadata_precomputed,
                              const std::array<uint32_t,32>* dry_cave_columns) {
    invalidate_optical_proof();
    if (!m_world_generator) return;

    if (already_known_air) {
        m_blocks.fill(Block_Types::Air);
        m_layer_block_count.fill(0);
        m_column_top_opaque.fill(-1);
        clear_modified();
        return;
    }

    static thread_local std::vector<uint32_t> overlay_words;
    Generation_Overlay overlay(m_chunk_x, m_chunk_y, m_chunk_z, overlay_words);
    overlay.bind_dry_cave_columns(dry_cave_columns);
    collect_generation_overlay(*m_world_generator, overlay);

    // This is a private, unpublished chunk. Defer heightmap and dirty work to
    // the existing finalization scan; preserve per-write ID/meta semantics.
    bool changed = false;
    // Dense overlays (large buildings, cleared interiors) can repeatedly grow
    // the palette and search sparse metadata. Replay once into flat scratch and
    // rebuild the palette once. Small overlays retain the cheap sparse path.
    constexpr size_t dense_overlay_threshold = 4096;
    if (overlay.words().size() >= dense_overlay_threshold) {
        static thread_local Generation_Overlay_Packet packet;
        if (packet.compile(overlay.words())) {
            static thread_local std::array<Block_ID, Chunk_Block_Grid::voxel_count> ids;
            static thread_local std::array<uint8_t, Chunk_Block_Grid::voxel_count> meta;
            m_blocks.unpack(ids.data());
            m_blocks.unpack_meta(meta.data());
            uint64_t edits = 0;
            for (const auto& task : packet.tasks) {
                const size_t p = size_t(task.group) * 4;
                uint32_t a = uint32_t(ids[p]) | (uint32_t(ids[p+1]) << 16u);
                uint32_t b = uint32_t(ids[p+2]) | (uint32_t(ids[p+3]) << 16u);
                uint32_t m = uint32_t(meta[p]) | (uint32_t(meta[p+1]) << 8u) |
                    (uint32_t(meta[p+2]) << 16u) | (uint32_t(meta[p+3]) << 24u);
                edits += Generation_Overlay_Packet::apply(
                    std::span<const uint32_t>(packet.commands).subspan(task.begin, task.end-task.begin), a,b,m);
                ids[p] = Block_ID(a); ids[p+1] = Block_ID(a >> 16u);
                ids[p+2] = Block_ID(b); ids[p+3] = Block_ID(b >> 16u);
                for (unsigned i=0; i<4; ++i) meta[p+i] = uint8_t(m >> (i*8u));
            }
            if (edits) {
                m_blocks.assign_flat(ids.data());
                for (uint32_t i=0; i<meta.size(); ++i)
                    if (meta[i]) m_blocks.set_meta_by_index(i, meta[i]);
                m_blocks_version += edits;
                mark_mesh_dirty();
            }
            m_blocks.compact();
            recalculate_metadata();
            try {m_blocks.compress_readmostly();}catch(const std::bad_alloc&){}
            clear_modified();
            return;
        }
    }
    overlay.replay(
        [&](int x, int y, int z, Block_Types type) {
            const Block_Types old = m_blocks.get(x, y, z);
            if (old == type) return; // Chunk::set_block keeps meta on same-ID writes.
            if (layer_metadata_precomputed) {
                m_layer_block_count[y] += int(type != Block_Types::Air) - int(old != Block_Types::Air);
            }
            m_blocks.set(x, y, z, type);
            ++m_blocks_version;
            changed = true;
        },
        [&](int x, int y, int z, uint8_t meta) {
            if (m_blocks.get_meta(x, y, z) == meta) return;
            m_blocks.set_meta(x, y, z, meta);
            ++m_blocks_version;
            changed = true;
        });
    if (changed) mark_mesh_dirty();

    // Декорации меняют сетку через set() — выкидываем ставшие ненужными записи палитры.
    m_blocks.compact();
    if (!layer_metadata_precomputed) recalculate_metadata();
    else recalculate_column_heightmap();
    try {m_blocks.compress_readmostly();}catch(const std::bad_alloc&){}
    clear_modified();
}

// Called only for a private chunk after full GPU overlay parity verification.
void Chunk::adopt_generation_overlay(const std::vector<uint32_t>& words, uint64_t edits) {
    invalidate_optical_proof();
    static thread_local std::array<Block_ID, Chunk_Block_Grid::voxel_count> ids;
    for (size_t i=0;i<ids.size();++i) ids[i]=Block_ID(words[i/2] >> ((i&1u)*16u));
    m_blocks.assign_flat(ids.data());
    for (size_t i=0;i<ids.size();++i) {
        const auto meta=uint8_t(words[ids.size()/2+i/4] >> ((i&3u)*8u));
        if (meta) m_blocks.set_meta_by_index(static_cast<uint32_t>(i),meta);
    }
    m_blocks_version += edits;
    if (edits) mark_mesh_dirty();
    m_blocks.compact();
    recalculate_metadata();
    clear_modified();
}

std::unique_ptr<Chunk> Chunk::from_resident_words(int x,int y,int z,Dimension_Id dimension,
        const World_Generator& generator,std::span<const uint32_t> blocks,
        std::span<const uint32_t> meta,std::span<const uint32_t> light) {
    constexpr size_t n=Chunk_Block_Grid::voxel_count;
    const auto valid=[](auto words,size_t count){return words.size()==1||words.size()==count;};
    if (generator.get_dimension_id()!=dimension || !valid(blocks,n/2) ||
        !valid(meta,n/4) || !valid(light,n/4)) return {};
    // World coordinates must remain representable, including a one-voxel halo.
    const auto coord=[](int v,int extent){const int64_t base=int64_t(v)*extent;
        return base>std::numeric_limits<int>::min() && base+extent<=std::numeric_limits<int>::max();};
    if (!coord(x,Config::chunk_size)||!coord(y,Config::chunk_height)||!coord(z,Config::chunk_size)) return {};
    auto chunk=std::make_unique<Chunk>(x,y,z,generator);
    if (blocks.size()==1 && uint16_t(blocks[0])==uint16_t(blocks[0]>>16u)) {
        chunk->m_blocks.fill(Block_Types(uint16_t(blocks[0])));
    } else {
        static thread_local std::array<Block_ID,n> ids;
        for (size_t i=0;i<n;++i) ids[i]=Block_ID(blocks[blocks.size()==1?0:i/2]>>((i&1u)*16u));
        chunk->m_blocks.assign_flat(ids.data());
    }
    // Unknown IDs must not be silently replaced by air. The caller must
    // supply finalized voxels. Validate once per distinct material, not per voxel.
    const auto& registry=Block_Registry::get_instance();
    for (const auto id:chunk->m_blocks.palette())
        if (id!=Block_ID(Block_Types::Air) && !registry.is_known(id)) return {};
    if (!(meta.size()==1 && meta[0]==0)) {
        for (size_t i=0;i<n;++i) {
            const auto value=uint8_t(meta[meta.size()==1?0:i/4]>>((i&3u)*8u));
            if (value) chunk->m_blocks.set_meta_by_index(uint32_t(i),value);
        }
    }
    if (!chunk->m_block_light.assign_resident_words(light)) return {};
    chunk->recalculate_metadata();
    // Fresh CPU instance/version domain. Never import renderer instance IDs or
    // mesh versions; mark the GPU mesh dirty so it is regenerated from these blocks.
    chunk->mark_mesh_dirty();
    chunk->mark_modified(); // promoted GPU data must be eligible for saving
    return chunk;
}

// ---------------------------------------------------------------------------
//  Подготовка меша чанка для GPU
// ---------------------------------------------------------------------------
// Геометрию чанка (грани, AO, свет, высоты воды) строят компьют-шейдеры: mesh_greedy.comp — жадные
// квады непрозрачных кубов, mesh_misc.comp — блоки формы, флора и жидкость. Здесь, на CPU, остаётся
// только то, что не геометрия: связность секций для отсечения укрытий (compute_section_connectivity),
// маски видов геометрии по секциям и упаковка блоков, метаданных и света в палитровые каналы.
namespace {
    constexpr int kN = Config::chunk_size;
    constexpr int kH = Config::chunk_height;
    static_assert(kN == kH, "mesher assumes cubic chunks");
    constexpr size_t kLayer = static_cast<size_t>(kN) * kN;
    constexpr size_t kVoxels = kLayer * kH;

    // Свойства блока по id: реестр неизменен после загрузки blocks.json, а Block_Properties —
    // тяжёлая структура, поэтому в горячем цикле держим только указатели.
    const std::vector<const Block_Properties*>& props_table() {
        static const std::vector<const Block_Properties*> table = [] {
            std::vector<const Block_Properties*> t(k_max_block_types, nullptr);
            for (size_t i = 0; i < t.size(); ++i) {
                t[i] = &get_block_props(static_cast<Block_ID>(i));
            }
            return t;
        }();
        return table;
    }

    // Биты флагов блока для GPU (читают mesh_greedy.comp и mesh_misc.comp; менять вместе с ними).
    constexpr uint32_t kFlagGreedy = 1u, kFlagTransparent = 2u, kFlagUsesMeta = 4u, kFlagCullSame = 8u,
                       kFlagOccludes = 16u, kFlagFlora = 32u, kFlagLiquid = 64u, kFlagShaped = 128u,
                       kFlagShapeCulls = 256u, kFlagLiquidState = 512u;
    constexpr uint32_t kFlagShapeShift = 10u;
    // Виды геометрии (биты маски вида секции и чанка): 0 — непрозрачные кубы, 1 — блоки формы, 2 — флора, 3 — жидкость.
    constexpr uint8_t kKindSolid = 1, kKindShaped = 2, kKindFlora = 4, kKindLiquid = 8;

    // Плоские таблицы "id -> нужный бит" (целиком в L1): цикл по клеткам проверяет их, а не Block_Properties.
    struct Mesh_Tables {
        std::vector<uint8_t> greedy = std::vector<uint8_t>(k_max_block_types, 0);      // твёрдый блок, сливается жадным мешером
        std::vector<uint8_t> transparent = std::vector<uint8_t>(k_max_block_types, 0); // грань к такому соседу видна
        std::vector<uint8_t> uses_meta = std::vector<uint8_t>(k_max_block_types, 0);
        // Полупрозрачный кубический блок (листва, стекло, лёд, слизь): грань к такому же блоку
        // не рисуется (внутри кроны/глыбы граней нет).
        std::vector<uint8_t> cull_same = std::vector<uint8_t>(k_max_block_types, 0);
        // Непрозрачный полный куб (жадно-мешаемый и не прозрачный): закрывает AO соседних углов и обзор.
        std::vector<uint8_t> occludes = std::vector<uint8_t>(k_max_block_types, 0);
        std::vector<uint8_t> kinds = std::vector<uint8_t>(k_max_block_types, 0);       // kKind* блока
        std::vector<uint32_t> flags = std::vector<uint32_t>(k_max_block_types, 0);     // kFlag* для GPU
        // Упакованный свет (sky<<4 | block): точные значения, без огрубления.
        std::array<uint8_t, 256> light_coarse{};
    };
    const Mesh_Tables& mesh_tables() {
        static const Mesh_Tables tables = [] {
            Mesh_Tables m;
            for (size_t i = 0; i < k_max_block_types; ++i) {
                const Block_Properties& p = *props_table()[i];
                const bool shaped = p.shape != Block_Shape::None;
                const bool flora = !shaped && p.mesh_style == Block_Mesh_Style::XStyle;
                const bool liquid_state = p.state == Block_State::Liquid;
                const bool liquid = !shaped && !flora && liquid_state;
                m.greedy[i] = (i != 0 && !liquid_state && !flora && !shaped) ? 1 : 0;
                m.transparent[i] = p.is_transparent ? 1 : 0;
                m.uses_meta[i] = p.uses_meta ? 1 : 0;
                m.cull_same[i] = (m.greedy[i] && p.is_transparent) ? 1 : 0;
                m.occludes[i] = (m.greedy[i] && !p.is_transparent) ? 1 : 0;
                if (i != 0) {
                    m.kinds[i] = static_cast<uint8_t>((m.greedy[i] ? kKindSolid : 0) | (shaped ? kKindShaped : 0) |
                                                      (flora ? kKindFlora : 0) | ((liquid || Waterlogged::aquatic(static_cast<Block_Types>(i))) ? kKindLiquid : 0));
                }
                m.flags[i] = (m.greedy[i] ? kFlagGreedy : 0u) | (p.is_transparent ? kFlagTransparent : 0u) |
                             (p.uses_meta ? kFlagUsesMeta : 0u) | (m.cull_same[i] ? kFlagCullSame : 0u) |
                             (m.occludes[i] ? kFlagOccludes : 0u) | (flora ? kFlagFlora : 0u) |
                             (liquid ? kFlagLiquid : 0u) | (shaped ? kFlagShaped : 0u) |
                             ((i != 0 && !shaped && !liquid_state && !p.is_transparent) ? kFlagShapeCulls : 0u) |
                             (liquid_state ? kFlagLiquidState : 0u) |
                             (static_cast<uint32_t>(p.shape) << kFlagShapeShift);
            }
            for (int packed = 0; packed < 256; ++packed) {
                m.light_coarse[static_cast<size_t>(packed)] = static_cast<uint8_t>(packed);
            }
            return m;
        }();
        return tables;
    }

    // Рабочие буферы подготовки — свои у каждого потока (мешинг идёт в воркерах), чтобы не
    // аллоцировать ~100 КБ на каждую задачу.
    // Полное octree занятости для 32^3 клеток: 1 + 8 + 64 + 512 + 4096
    // внутренних узлов и 32768 листьев. Индексы каждого уровня лежат подряд.
    // Значение узла — OR занятости всех его потомков, поэтому занятая область
    // никогда не может ошибочно превратиться в Air при построении coarse LOD.
    constexpr size_t kLodOctreeNodeCount = 37449;
    constexpr size_t lod_octree_level_offset(int size) {
        return size == 32 ? 0u : size == 16 ? 1u : size == 8 ? 9u :
               size == 4 ? 73u : size == 2 ? 585u : 4681u;
    }
    size_t lod_octree_index(int x, int y, int z, int size) {
        const int nodes_per_axis = kN / size;
        return lod_octree_level_offset(size) +
               (static_cast<size_t>(y / size) * nodes_per_axis + (z / size)) * nodes_per_axis +
               (x / size);
    }

    bool lod_octree_intersects(const std::array<uint8_t, kLodOctreeNodeCount>& tree,
                               int node_x, int node_y, int node_z, int node_size,
                               int query_min_x, int query_min_y, int query_min_z,
                               int query_max_x, int query_max_y, int query_max_z) {
        if (node_x >= query_max_x || node_y >= query_max_y || node_z >= query_max_z ||
            node_x + node_size <= query_min_x || node_y + node_size <= query_min_y ||
            node_z + node_size <= query_min_z) return false;
        if (!tree[lod_octree_index(node_x, node_y, node_z, node_size)]) return false;
        if ((query_min_x <= node_x && node_x + node_size <= query_max_x) &&
            (query_min_y <= node_y && node_y + node_size <= query_max_y) &&
            (query_min_z <= node_z && node_z + node_size <= query_max_z)) return true;
        if (node_size == 1) return true;

        const int child_size = node_size / 2;
        for (int dy = 0; dy < 2; ++dy)
            for (int dz = 0; dz < 2; ++dz)
                for (int dx = 0; dx < 2; ++dx)
                    if (lod_octree_intersects(tree,
                            node_x + dx * child_size, node_y + dy * child_size,
                            node_z + dz * child_size, child_size,
                            query_min_x, query_min_y, query_min_z,
                            query_max_x, query_max_y, query_max_z)) return true;
        return false;
    }

    void build_lod_occupancy_octree(const Block_ID* blocks, const Mesh_Tables& tab,
                                    std::array<uint8_t, kLodOctreeNodeCount>& tree) {
        constexpr size_t kLeafOffset = 4681u;
        const Block_ID air = static_cast<Block_ID>(Block_Types::Air);
        for (size_t i = 0; i < kVoxels; ++i) {
            const Block_ID id = blocks[i];
            tree[kLeafOffset + i] = static_cast<uint8_t>(id != air && (tab.flags[id] & kFlagGreedy) != 0u);
        }
        for (int size = 2; size <= kN; size *= 2) {
            const int child_size = size / 2;
            for (int y = 0; y < kH; y += size)
                for (int z = 0; z < kN; z += size)
                    for (int x = 0; x < kN; x += size) {
                        uint8_t occupied = 0;
                        for (int dy = 0; dy < 2; ++dy)
                            for (int dz = 0; dz < 2; ++dz)
                                for (int dx = 0; dx < 2; ++dx)
                                    occupied = static_cast<uint8_t>(occupied | tree[lod_octree_index(
                                        x + dx * child_size, y + dy * child_size,
                                        z + dz * child_size, child_size)]);
                        tree[lod_octree_index(x, y, z, size)] = occupied;
                    }
        }
    }

    struct Mesh_Scratch {
        std::array<Block_ID, kVoxels> blocks;      // id блоков чанка, плоско (y, z, x)
        std::array<Block_ID, kVoxels> lod_blocks;  // coarse-копия только для greedy-мешера
        std::array<uint8_t, kVoxels> lod_meta;   // метаданные выбранного представителя coarse-группы
        std::array<uint8_t, kLodOctreeNodeCount> lod_occupancy_octree{};
        std::array<uint8_t, kVoxels> light;        // упакованный свет, плоско
        std::array<uint8_t, kVoxels> meta;         // метаданные блоков, плоско
        // Грани соседей за границей чанка: блоки, метаданные и свет, ячейка (a,b) -> b*32+a.
        std::array<Block_ID, 6 * kLayer> border_block;
        std::array<uint8_t, 6 * kLayer> border_meta;
        std::array<uint8_t, 6 * kLayer> border_light;
        // Кольцо рёбер и углов за границей (для AO и высот жидкости).
        std::array<Block_ID, Chunk_Ring::kSize> ring_block;
        std::array<uint8_t, Chunk_Ring::kSize> ring_meta;
        // Обход компонент прозрачных клеток одной секции (см. compute_section_connectivity).
        std::array<uint8_t, kLayer * Config::chunk_section_height> section_seen;
        std::array<uint16_t, kLayer * Config::chunk_section_height> section_stack;
        std::array<uint16_t, kLayer * Config::chunk_section_height> section_comp;   // компонента клетки
        std::array<uint16_t, kLayer * Config::chunk_section_height> section_final;  // компонента -> номер граничной
        std::array<uint8_t, Section_Boundary::kCount> boundary_label;             // номер граничной компоненты по позиции
        std::array<uint64_t, Section_Boundary::kMaxComps * 16> face_bits;         // маски одной грани: компонента * слова
    };

    Mesh_Scratch& mesh_scratch() {
        thread_local std::unique_ptr<Mesh_Scratch> scratch = std::make_unique<Mesh_Scratch>();
        return *scratch;
    }

    // ---------------------------------------------------------------------------
    //  Упаковка каналов GPU (быстрый путь)
    // ---------------------------------------------------------------------------
    // Старый pack_channel шёл по значениям ДВА раза (сбор палитры, затем биты) и
    // аллоцировал вектор палитры на каждый вызов. На 26 каналах в каждом чанке
    // это была самая дорогая часть CPU-подготовки. Новый подход:
    //   * 8-битные значения (meta, light, ring_meta, border_meta, border_light):
    //     прямая таблица 256 ячеек ("значение -> номер в палитре"), палитра в
    //     порядке первого появления, биты пишутся на лету из той же таблицы;
    //   * 16-битные значения (блоки): палитра = уникальные id чанка (обычно мало,
    //     максимум ~65536). Собирается в prepare_block_palette() ОДИН раз на чанк;
    //     номер значения = index16[id] - 1 (0-based).
    // Все рабочие буферы — в Mesh_Work (thread_local, выделены один раз на поток).
    // Формат на выходе тот же: палитра, смещение слов, битность. Декодеры не меняются.

    struct Mesh_Work {
        std::array<int, 256> index8{};           // 8-бит: значение -> номер в палитре (-1 = нет)
        std::array<uint32_t, 256> palette8{};    // 8-бит: палитра (уникальных <= 256 для света)
        std::vector<uint16_t> palette16;         // 16-бит: отсортированные уникальные id чанка
        std::vector<uint16_t> index16;           // 16-бит: id -> номер в palette16 + 1 (0 = нет)
    };

    Mesh_Work& mesh_work() {
        thread_local std::unique_ptr<Mesh_Work> work = [] {
            auto w = std::make_unique<Mesh_Work>();
            std::fill(w->index8.begin(), w->index8.end(), -1);
            w->palette16.reserve(256);
            w->index16.assign(k_max_block_types, 0);
            return w;
        }();
        return *work;
    }

    // Один источник значений для общей палитры 16-битных каналов.
    struct Palette_Source {
        const Block_ID* values;
        size_t count;
    };

    // Собирает палитру 16-битных значений (блоки): unique id + номер.
    // Вызывается РАЗ на чанк перед pack_channel_16.
    //
    // Палитра = все уникальные id из ВСЕХ 16-битных каналов чанка: собственные блоки (канал 0),
    // грани соседей (3-8), кольцо рёбер и углов (15) и LOD-прокси (23). Раньше палитра строилась
    // только по собственным блокам, в расчёте на то, что остальные каналы — «подмножество». Это
    // неверно: сосед может содержать блок, которого нет в самом чанке (песок у берега, гравий,
    // водоросли), а LOD-прокси заполняется Air там, где в чанке была вода или флора, — и если Air
    // нет среди собственных блоков (чанк морского дна: вода + песок + камень), индекс был
    // `0 - 1 = 0xFFFFFFFF`. Такое значение через `|=` забивало единицами остаток битового потока:
    // у чанка получались случайные блоки в LOD-прокси и мусорные границы (дыры, плиты, швы).
    void prepare_block_palette(const Palette_Source* sources, size_t source_count, Mesh_Work& W) {
        std::fill(W.index16.begin(), W.index16.end(), 0);
        W.palette16.clear();
        for (size_t s = 0; s < source_count; ++s) {
            const Block_ID* values = sources[s].values;
            const size_t count = sources[s].count;
            for (size_t i = 0; i < count; ++i) {
                const uint16_t id = values[i];
                if (W.index16[id] == 0) {
                    W.index16[id] = static_cast<uint16_t>(W.palette16.size() + 1);  // 1-based
                    W.palette16.push_back(id);
                }
            }
        }
        std::sort(W.palette16.begin(), W.palette16.end());
        std::fill(W.index16.begin(), W.index16.end(), 0);
        for (size_t i = 0; i < W.palette16.size(); ++i)
            W.index16[W.palette16[i]] = static_cast<uint16_t>(i + 1);
    }

    // 8-битный путь: прямая таблица, палитра 256, один проход.
    void pack_channel_8(const uint8_t* values, size_t count,
                        Mesh_Work& W,
                        std::vector<uint32_t>& out,
                        std::array<uint32_t, 3>& header) {
        header[0] = static_cast<uint32_t>(out.size());
        if (count == 0) { header[1] = static_cast<uint32_t>(out.size()); header[2] = 0; return; }

        int* table = W.index8.data();
        uint32_t* pal = W.palette8.data();
        uint32_t unique = 0;
        for (size_t i = 0; i < count; ++i) {
            int& cell = table[values[i]];
            if (cell < 0) {
                cell = static_cast<int>(unique);
                if (unique < 256) pal[unique] = static_cast<uint32_t>(values[i]);
                ++unique;
            }
        }

        uint32_t bits = 0;
        if (unique > 1) {
            bits = 1;
            while ((static_cast<size_t>(1) << bits) < unique && bits < 16) ++bits;
        }
        // Block ids are 16-bit; clamp to 16 bits max.

        if (bits == 0) {
            out.push_back(static_cast<uint32_t>(values[0]));
            header[1] = static_cast<uint32_t>(out.size());
            header[2] = 0;
            for (size_t i = 0; i < count; ++i) table[values[i]] = -1;
            return;
        }

        const size_t base = out.size();
        const size_t words_start = base + unique;
        const size_t word_count = (count * bits + 31) / 32;
        out.resize(words_start + word_count, 0u);
        for (uint32_t i = 0; i < unique; ++i) out[base + i] = pal[i];
        header[1] = static_cast<uint32_t>(words_start);
        header[2] = bits;

        for (size_t i = 0; i < count; ++i) {
            const uint32_t idx = static_cast<uint32_t>(table[values[i]]);
            const size_t bit = i * bits;
            const size_t w = words_start + (bit >> 5);
            const unsigned s = static_cast<unsigned>(bit & 31);
            out[w] |= idx << s;
            if (s + bits > 32) out[w + 1] |= idx >> (32 - s);
        }
        for (size_t i = 0; i < count; ++i) table[values[i]] = -1;
    }

    // 16-битный путь: палитра из W (prepare_block_palette дозвана), номер = index16[id] - 1.
    // Палитра собрана по всем 16-битным каналам чанка (см. prepare_block_palette), поэтому
    // любое значение здесь в ней есть. Страховка на случай ошибки вызывающего: id вне палитры
    // получает индекс 0, а не 0xFFFFFFFF, который через `|=` испортил бы соседние значения.
    void pack_channel_16(const Block_ID* values, size_t count,
                         const Mesh_Work& W,
                         std::vector<uint32_t>& out,
                         std::array<uint32_t, 3>& header) {
        header[0] = static_cast<uint32_t>(out.size());
        if (count == 0) { header[1] = static_cast<uint32_t>(out.size()); header[2] = 0; return; }

        const uint32_t unique = static_cast<uint32_t>(W.palette16.size());
        uint32_t bits = 0;
        if (unique > 1) {
            bits = 1;
            while ((static_cast<size_t>(1) << bits) < unique && bits < 16) ++bits;
        }

        if (bits == 0) {
            out.push_back(static_cast<uint32_t>(count != 0 ? values[0] : 0));
            header[1] = static_cast<uint32_t>(out.size());
            header[2] = 0;
            return;
        }

        const size_t base = out.size();
        const size_t words_start = base + unique;
        const size_t word_count = (count * bits + 31) / 32;
        out.resize(words_start + word_count, 0u);
        for (size_t i = 0; i < unique; ++i) out[base + i] = static_cast<uint32_t>(W.palette16[i]);
        header[1] = static_cast<uint32_t>(words_start);
        header[2] = bits;

        const uint16_t* idx_tab = W.index16.data();
        for (size_t i = 0; i < count; ++i) {
            const uint32_t slot = idx_tab[values[i]];
            const uint32_t idx = slot != 0u ? slot - 1u : 0u;
            const size_t bit = i * bits;
            const size_t w = words_start + (bit >> 5);
            const unsigned s = static_cast<unsigned>(bit & 31);
            out[w] |= idx << s;
            if (s + bits > 32) out[w + 1] |= idx >> (32 - s);
        }
    }

    // Связность граничных клеток секции (см. Section_Connectivity). Клетка проводит обзор, если она не
    // полный непрозрачный куб (Mesh_Tables::occludes): воздух, вода, стекло, листва, флора.
    // Проход 1: компоненты всех прозрачных клеток секции (номер — порядок обнаружения).
    // Проход 2: граничные позиции получают номера компонент, которые касаются границы; внутренние — нет.
    // Проход 3: для каждой грани — маски позиций её компонент (бит — локальная позиция грани, см. kBase).
    // Блоки секции лежат в S.blocks с y_begin, порядок — как в prepare_chunk_gpu_input (y, z, x).
    Section_Connectivity compute_section_connectivity(Mesh_Scratch& S, int y_begin) {
        constexpr int kSecH = Config::chunk_section_height;
        constexpr int kLayerCells = kN * kN;
        constexpr int kCells = kSecH * kLayerCells;
        const size_t base = static_cast<size_t>(y_begin) * kLayerCells;
        const Mesh_Tables& tab = mesh_tables();
        const auto passable = [&](int local) {
            return tab.occludes[S.blocks[base + static_cast<size_t>(local)]] == 0;
        };

        static_assert(kN==32);
        static constexpr auto boundary=[] {
            std::array<int,Section_Boundary::kCount> out{};
            for(int f=0;f<6;++f)
                for(int q=0;q<Section_Boundary::kFaceWords[f]*64;++q){
                    int x=0,y=0,z=0;
                    if(f<2){x=f==0?kN-1:0; z=q/kSecH;y=q%kSecH;}
                    else if(f<4){y=f==2?kSecH-1:0;z=q/kN;x=q%kN;}
                    else{z=f==4?kN-1:0;x=q/kSecH;y=q%kSecH;}
                    out[Section_Boundary::kBase[f]+q]=(y*kN+z)*kN+x;
                }
            return out;
        }();
        Section_Connectivity out;
        int passable_boundary=0;
        for(const int li:boundary)passable_boundary+=passable(li);
        if(passable_boundary==0){out.kind=Section_Connectivity::Kind::Closed;return out;}
        // An entirely passable cuboid shell is a single connected component.
        // Interior cavities cannot change the boundary result.
        if(passable_boundary==Section_Boundary::kCount){out.kind=Section_Connectivity::Kind::Open;return out;}
        std::array<uint32_t,kSecH*kN> todo{};
        for(int r=0;r<kSecH*kN;++r){
            uint32_t mask=0;
            for(int x=0;x<kN;++x)mask |= uint32_t(passable(r*kN+x))<<x;
            todo[r]=mask;
        }
        struct Run {uint32_t mask;int row;};
        // Store one run, not individual voxels. Each voxel is marked only once.
        static thread_local std::array<Run,kCells> stack;
        constexpr uint16_t unseen=0xffffu;
        std::fill_n(S.section_comp.data(),kCells,unseen);
        int comp_count=0;
        for(int p=0;p<Section_Boundary::kCount;++p){
            const int li=boundary[p];
            if(!passable(li)){S.boundary_label[p]=Section_Boundary::kNoComp;continue;}
            if(S.section_comp[li]==unseen){
                if(comp_count==Section_Boundary::kMaxComps){out.kind=Section_Connectivity::Kind::Open;return out;}
                const auto id=static_cast<uint16_t>(comp_count++);
                size_t top=0;
                const auto prefix=[](int n){return n==32?~0u:(1u<<n)-1u;};
                const auto add=[&](int r,uint32_t incoming){
                    while(const auto overlap=todo[r]&incoming){
                        const auto seed=uint32_t{1}<<std::countr_zero(overlap);
                        const uint32_t blocked=~todo[r];
                        const int first=32-std::countl_zero(blocked&(seed-1u));
                        const int last=std::countr_zero(blocked&~(seed-1u));
                        const uint32_t run=prefix(last)&~prefix(first);
                        todo[r]&=~run;
                        std::fill(S.section_comp.begin()+r*kN+first,S.section_comp.begin()+r*kN+last,id);
                        stack[top++]={run,r};
                    }
                };
                add(li/kN,1u<<(li%kN));
                while(top){
                    const auto [mask,row]=stack[--top];
                    const int z=row%kN,y=row/kN;
                    if(z>0)add(row-1,mask);
                    if(z+1<kN)add(row+1,mask);
                    if(y>0)add(row-kN,mask);
                    if(y+1<kSecH)add(row+kN,mask);
                }
            }
            S.boundary_label[p]=static_cast<uint8_t>(S.section_comp[li]);
        }

        // Маски по граням: компонента грани — запись с номером и смещением маски; маски идут в порядке записей.
        out.kind = Section_Connectivity::Kind::Mixed;
        out.comp_count = static_cast<uint16_t>(comp_count);
        for (int f = 0; f < 6; ++f) {
            out.face_begin[f] = static_cast<uint16_t>(out.face_comps.size());
            const int words = Section_Boundary::kFaceWords[f];
            const int face_size = words * 64;
            const int first = Section_Boundary::kBase[f];
            std::fill(S.face_bits.begin(), S.face_bits.begin() + static_cast<size_t>(comp_count) * words, uint64_t{0});
            std::array<bool, Section_Boundary::kMaxComps> touched{};
            for (int i = 0; i < face_size; ++i) {
                const uint8_t l = S.boundary_label[first + i];
                if (l == Section_Boundary::kNoComp) continue;
                S.face_bits[static_cast<size_t>(l) * words + static_cast<size_t>(i >> 6)] |= uint64_t{1} << (i & 63);
                touched[l] = true;
            }
            for (int l = 0; l < comp_count; ++l) {
                if (!touched[l]) continue;
                const size_t at = static_cast<size_t>(l) * words;
                out.face_comps.push_back({static_cast<uint8_t>(l), static_cast<uint32_t>(out.masks.size())});
                out.masks.insert(out.masks.end(), S.face_bits.begin() + static_cast<std::ptrdiff_t>(at),
                                 S.face_bits.begin() + static_cast<std::ptrdiff_t>(at) + words);
            }
        }
        out.face_begin[6] = static_cast<uint16_t>(out.face_comps.size());
        return out;
    }
}

Chunk_Meshes prepare_chunk_gpu_input(const Chunk_Block_Grid& blocks,
                                  const Chunk_Light_Grid& light,
                                  const Chunk_Block_Faces& neighbor_blocks,
                                  const Chunk_Light_Faces& neighbor_light,
                                  int chunk_x, int chunk_y, int chunk_z,
                                  const Chunk_Neighbor_Lookup& neighbor_lookup,
                                  const Chunk_Light_Lookup& light_lookup,
                                  const Chunk_Meta_Lookup& meta_lookup,
                                  bool only_positive_faces,
                                  int lod_stride) {
    OC_ZONE("MeshWorker::prepare GPU input");
    Chunk_Meshes meshes;
    meshes.positive_faces_only = only_positive_faces;
    lod_stride = (lod_stride >= 4) ? 4 : (lod_stride >= 2 ? 2 : 1);
    meshes.lod_stride = static_cast<uint8_t>(lod_stride);

    const int base_x = chunk_x * kN;
    const int base_y = chunk_y * kH;
    const int base_z = chunk_z * kN;
    for (int s = 0; s < Config::chunk_section_count; ++s) {
        Chunk_Section_Range& range = meshes.sections[s];
        range.min_y = static_cast<float>(base_y + s * Config::chunk_section_height);
        range.max_y = range.min_y;
    }

    // Чанк целиком из воздуха ничего не рисует (грани на границе рисуют соседи).
    const bool all_air = blocks.is_uniform() && blocks.uniform_block() == Block_Types::Air;
    if (all_air) return meshes;

    Mesh_Scratch& S = mesh_scratch();
    const Mesh_Tables& tab = mesh_tables();
    blocks.unpack(S.blocks.data());


    // Виды геометрии по секциям и связность для отсечения укрытий.
    std::array<uint8_t, Config::chunk_section_count> section_kinds{};
    std::array<bool,Config::chunk_section_count> tall_shape{};
    std::array<bool,Config::chunk_section_count> low_crop{};
    const auto roots_below=[](Block_ID id) noexcept {
        return (id>=62u&&id<=69u)||(id>=617u&&id<=620u)||
               (id>=949u&&id<=956u)||(id>=1060u&&id<=1063u);
    };
    for (size_t i = 0; i < kVoxels; ++i) {
        const size_t section=i/(kLayer*Config::chunk_section_height);
        const auto id=S.blocks[i];
        section_kinds[section] |= tab.kinds[id];
        if((i/kLayer)%Config::chunk_section_height==0&&roots_below(id))low_crop[section]=true;
        if(i/kLayer%Config::chunk_section_height==Config::chunk_section_height-1&&
           ((tab.flags[id]>>kFlagShapeShift)&63u)==uint32_t(Block_Shape::Door))tall_shape[section]=true;
    }
    for(const auto word:blocks.packed_meta_entries()){
        if((Chunk_MetaWord::value(word)&Waterlogged::bit)==0)continue;
        const auto i=Chunk_MetaWord::index(word);
        if(Waterlogged::supports(props_table()[S.blocks[i]]->shape))
            section_kinds[i/(kLayer*Config::chunk_section_height)] |= kKindLiquid;
    }
    for (int s = 0; s < Config::chunk_section_count; ++s) {
        Chunk_Section_Range& range = meshes.sections[s];
        const int y_begin = s * Config::chunk_section_height;
        range.conn = compute_section_connectivity(S, y_begin);
        range.kinds = section_kinds[s];
        range.has_geometry = range.kinds != 0;
        if (range.has_geometry) {
            // Квады лежат внутри Y-диапазона секции (волна воды и покачивание флоры — доли блока).
            range.min_y = static_cast<float>(base_y + y_begin)-(low_crop[s]?0.0625f:0.f);
            range.max_y = static_cast<float>(base_y + y_begin + Config::chunk_section_height + int(tall_shape[s]));
        }
        meshes.gpu_kinds = static_cast<uint8_t>(meshes.gpu_kinds | range.kinds);
    }
    if (meshes.gpu_kinds == 0) return meshes;

    // Грань соседа нужна, только если на СВОЕЙ границе с этой стороны есть блок, которому нужны соседи
    // (кубы с AO и светом, блоки формы, жидкость). Порядок граней как в Chunk_Manager: 0 -X, 1 +X, 2 -Y, 3 +Y, 4 -Z, 5 +Z.
    constexpr uint8_t kNeedsNeighbors = kKindSolid | kKindShaped | kKindLiquid;
    std::array<bool, 6> face_needed{};
    for (int face = 0; face < 6; ++face) {
        const int axis = face >> 1;
        const int coord = (face & 1) ? kN - 1 : 0;
        bool needed = false;
        for (int a = 0; a < kN && !needed; ++a) {
            for (int b = 0; b < kN && !needed; ++b) {
                int x = coord, y = b, z = a;
                if (axis == 1) { x = a; y = coord; z = b; }
                else if (axis == 2) { x = a; y = b; z = coord; }
                const auto id=S.blocks[(static_cast<size_t>(y)*kN+z)*kN+x];
                needed=(tab.kinds[id]&kNeedsNeighbors)!=0||(face==2&&roots_below(id));
            }
        }
        face_needed[face] = needed;
    }

    light.unpack(S.light.data());
    blocks.unpack_meta(S.meta.data());

    // Дальний LOD уменьшает только горизонтальную детализацию X/Z и сохраняет
    // вертикальное разрешение Y. Представитель выбирается отдельно для каждого
    // Y-слоя по X/Z-группе, а octree проверяет, что занятая область не стала Air.
    // Внешняя полоса по X/Z остаётся точной — переход к соседнему чанку не зависит
    // от LOD соседа. Канава/пещера по вертикали не заполняется искусственно.
    if (lod_stride > 1 && (meshes.gpu_kinds & kKindSolid) != 0u) {
        S.lod_blocks.fill(static_cast<Block_ID>(Block_Types::Air));
        S.lod_meta.fill(0);
        build_lod_occupancy_octree(S.blocks.data(), tab, S.lod_occupancy_octree);

        for (int y = 0; y < kH; ++y) {
            for (int z = 0; z < kN; ++z) {
                for (int x = 0; x < kN; ++x) {
                    if (x < lod_stride || x >= kN - lod_stride ||
                        z < lod_stride || z >= kN - lod_stride) {
                        const size_t index = (static_cast<size_t>(y) * kN + z) * kN + x;
                        S.lod_blocks[index] = S.blocks[index];
                        S.lod_meta[index] = S.meta[index];
                    }
                }
            }
        }

        // Keep a coarse material vote for each X/Z cell. Material is selected by vote,
        // but occupancy is decided independently by the octree: even one terrain voxel
        // in the represented column slice prevents that LOD cell from becoming Air.
        constexpr size_t kLodCellCount = static_cast<size_t>(kN * kN);
        std::array<Block_ID, kLodCellCount> representatives{};
        std::array<uint8_t, kLodCellCount> representative_metas{};
        const Block_ID air = static_cast<Block_ID>(Block_Types::Air);
        for (int y = 0; y < kH; ++y) {
            representatives.fill(air);
            representative_metas.fill(0);

            for (int z = lod_stride; z < kN - lod_stride; z += lod_stride) {
                for (int x = lod_stride; x < kN - lod_stride; x += lod_stride) {
                    std::array<Block_ID, 16> ids{};
                    std::array<uint8_t, 16> metas{};
                    std::array<uint8_t, 16> counts{};
                    ids.fill(air);
                    int unique_count = 0;

                    // Air participates in the vote. Non-terrain blocks (water, flora,
                    // shaped blocks) count as empty for this solid-only LOD proxy.
                    for (int dz = 0; dz < lod_stride; ++dz) {
                        for (int dx = 0; dx < lod_stride; ++dx) {
                            const size_t index = (static_cast<size_t>(y) * kN + (z + dz)) * kN + (x + dx);
                            const Block_ID source_id = S.blocks[index];
                            const bool terrain_block = source_id != air &&
                                (tab.flags[source_id] & kFlagGreedy) != 0u;
                            const Block_ID id = terrain_block ? source_id : air;
                            const uint8_t meta = terrain_block ? S.meta[index] : 0u;

                            int candidate = 0;
                            while (candidate < unique_count &&
                                   (ids[candidate] != id || metas[candidate] != meta)) ++candidate;
                            if (candidate == unique_count) {
                                ids[unique_count] = id;
                                metas[unique_count] = meta;
                                ++unique_count;
                            }
                            ++counts[candidate];
                        }
                    }

                    int best = 0;
                    int best_terrain = -1;
                    for (int i = 1; i < unique_count; ++i) {
                        const bool candidate_is_air = ids[i] == air;
                        const bool best_is_air = ids[best] == air;
                        if (counts[i] > counts[best] ||
                            (counts[i] == counts[best] && candidate_is_air && !best_is_air)) best = i;
                    }
                    for (int i = 0; i < unique_count; ++i) {
                        if (ids[i] == air) continue;
                        if (best_terrain < 0 || counts[i] > counts[best_terrain]) best_terrain = i;
                    }

                    const size_t cell = static_cast<size_t>(z) * kN + x;
                    Block_ID representative = unique_count != 0 ? ids[best] : air;
                    uint8_t representative_meta = unique_count != 0 ? metas[best] : 0u;
                    // The octree is authoritative for occupancy. In addition to the
                    // represented coarse cell, query a one-voxel X/Z halo around it.
                    // A very thin ridge/wall sitting just across a sampling boundary must
                    // not turn its neighbouring LOD sample into Air: that creates isolated
                    // pinholes when the GPU greedy mesher expands the coarse cell.
                    const int query_min_x = std::max(0, x - 1);
                    const int query_min_z = std::max(0, z - 1);
                    const int query_max_x = std::min(kN, x + lod_stride + 1);
                    const int query_max_z = std::min(kN, z + lod_stride + 1);
                    const bool occupied = lod_octree_intersects(S.lod_occupancy_octree,
                        0, 0, 0, kN, query_min_x, y, query_min_z,
                        query_max_x, y + 1, query_max_z);
                    if (occupied && representative == air) {
                        if (best_terrain >= 0) {
                            representative = ids[best_terrain];
                            representative_meta = metas[best_terrain];
                        } else {
                            // The current coarse cell is empty, but its halo is occupied.
                            // Borrow the nearest real terrain material at this Y layer.
                            // Only one horizontal voxel of halo is used, so this closes
                            // tiny LOD gaps without filling vertical caves or broad valleys.
                            int nearest_distance = std::numeric_limits<int>::max();
                            for (int nz = query_min_z; nz < query_max_z; ++nz) {
                                for (int nx = query_min_x; nx < query_max_x; ++nx) {
                                    const size_t source_index =
                                        (static_cast<size_t>(y) * kN + nz) * kN + nx;
                                    const Block_ID source_id = S.blocks[source_index];
                                    if (source_id == air ||
                                        (tab.flags[source_id] & kFlagGreedy) == 0u) continue;
                                    const int distance = std::abs(nx - (x + lod_stride / 2)) +
                                                         std::abs(nz - (z + lod_stride / 2));
                                    if (distance < nearest_distance) {
                                        nearest_distance = distance;
                                        representative = source_id;
                                        representative_meta = S.meta[source_index];
                                    }
                                }
                            }
                        }
                    }
                    representatives[cell] = representative;
                    representative_metas[cell] = representative_meta;
                }
            }

            // Occupancy preservation no longer depends on a material continuing into a
            // neighbouring coarse cell. The octree OR above guarantees that even a thin
            // wall or ridge cannot turn into an air hole at an LOD boundary.
            // Expand only X/Z; Y remains exactly one block high.
            for (int z = lod_stride; z < kN - lod_stride; z += lod_stride) {
                for (int x = lod_stride; x < kN - lod_stride; x += lod_stride) {
                    const size_t cell = static_cast<size_t>(z) * kN + x;
                    for (int dz = 0; dz < lod_stride; ++dz) {
                        for (int dx = 0; dx < lod_stride; ++dx) {
                            const size_t index = (static_cast<size_t>(y) * kN + (z + dz)) * kN + (x + dx);
                            S.lod_blocks[index] = representatives[cell];
                            S.lod_meta[index] = representative_metas[cell];
                        }
                    }
                }
            }
        }
    }

    // Грани соседей: блоки, метаданные и свет, ячейка (a,b) -> b*32+a.
    for (int face = 0; face < 6; ++face) {
        Block_ID* dst_blocks = S.border_block.data() + static_cast<size_t>(face) * kLayer;
        uint8_t* dst_meta = S.border_meta.data() + static_cast<size_t>(face) * kLayer;
        uint8_t* dst_light = S.border_light.data() + static_cast<size_t>(face) * kLayer;
        if (!face_needed[face]) {
            std::fill(dst_blocks, dst_blocks + kLayer, static_cast<Block_ID>(0));
            std::fill(dst_meta, dst_meta + kLayer, static_cast<uint8_t>(0));
            std::fill(dst_light, dst_light + kLayer, static_cast<uint8_t>(0));
            continue;
        }
        const bool have_blocks = neighbor_blocks[face].has_value();
        const bool have_light = neighbor_light[face].has_value();
        if (have_blocks) {
            std::memcpy(dst_blocks, neighbor_blocks[face]->data.data(), kLayer * sizeof(Block_ID));
            std::memcpy(dst_meta, neighbor_blocks[face]->meta.data(), kLayer);
        }
        if (have_light) std::memcpy(dst_light, neighbor_light[face]->data.data(), kLayer);
        if (have_blocks && have_light) continue;

        // Соседнего чанка нет в снимке: значения берутся лукапами (генератор / область захвата).
        for (int b = 0; b < kN; ++b) {
            for (int a = 0; a < kN; ++a) {
                int wx = base_x, wy = base_y, wz = base_z;
                switch (face) {
                    case 0: wx = base_x - 1;  wy = base_y + b; wz = base_z + a; break;
                    case 1: wx = base_x + kN; wy = base_y + b; wz = base_z + a; break;
                    case 2: wx = base_x + a;  wy = base_y - 1; wz = base_z + b; break;
                    case 3: wx = base_x + a;  wy = base_y + kH; wz = base_z + b; break;
                    case 4: wx = base_x + a;  wy = base_y + b; wz = base_z - 1; break;
                    default: wx = base_x + a; wy = base_y + b; wz = base_z + kN; break;
                }
                const size_t i = static_cast<size_t>(b) * kN + a;
                if (!have_blocks) {
                    dst_blocks[i] = neighbor_lookup
                        ? static_cast<Block_ID>(neighbor_lookup(wx, wy, wz))
                        : static_cast<Block_ID>(0);
                    dst_meta[i] = meta_lookup ? meta_lookup(wx, wy, wz) : static_cast<uint8_t>(0);
                }
                if (!have_light) {
                    dst_light[i] = light_lookup ? light_lookup(wx, wy, wz) : static_cast<uint8_t>(0);
                }
            }
        }
    }

    // Кольцо рёбер и углов (каналы 15 и 22). Значения берёт тот же лукап соседей, поэтому пустые
    // соседи и область захвата обрабатываются одинаково с гранями.
    for (int idx = 0; idx < Chunk_Ring::kSize; ++idx) {
        int x = 0, y = 0, z = 0;
        chunk_ring_coords(idx, x, y, z);
        S.ring_block[idx] = neighbor_lookup
            ? static_cast<Block_ID>(neighbor_lookup(base_x + x, base_y + y, base_z + z))
            : static_cast<Block_ID>(0);
        S.ring_meta[idx] = meta_lookup ? meta_lookup(base_x + x, base_y + y, base_z + z) : static_cast<uint8_t>(0);
    }

    // ---------------------------------------------------------------------------
    //  Быстрая упаковка каналов (один проход на канал, без аллокаций)
    // ---------------------------------------------------------------------------
    // Палитра 16-битных значений собирается ОДИН раз на чанк по ВСЕМ 16-битным каналам
    // (собственные блоки, грани соседей, кольцо, LOD-прокси): id соседа или Air из LOD-прокси
    // может отсутствовать среди собственных блоков (см. prepare_block_palette).
    Mesh_Work& W = mesh_work();
    const bool has_lod_proxy = lod_stride > 1 && (meshes.gpu_kinds & kKindSolid) != 0u;
    {
        const Palette_Source sources[4] = {
            {S.blocks.data(), kVoxels},
            {S.border_block.data(), S.border_block.size()},
            {S.ring_block.data(), S.ring_block.size()},
            {S.lod_blocks.data(), kVoxels},
        };
        prepare_block_palette(sources, has_lod_proxy ? 4u : 3u, W);
    }

    meshes.gpu_words.clear();

    // Канал 0: собственные блоки (16-битный).
    pack_channel_16(S.blocks.data(), kVoxels, W, meshes.gpu_words, meshes.gpu_channels[0]);

    // Канал 1: метаданные (8-битные).
    pack_channel_8(S.meta.data(), kVoxels, W, meshes.gpu_words, meshes.gpu_channels[1]);

    // Канал 2: свет (8-битные).
    pack_channel_8(S.light.data(), kVoxels, W, meshes.gpu_words, meshes.gpu_channels[2]);

    // Каналы 3-8: блоки на границах соседей (16-битные).
    for (int face = 0; face < 6; ++face) {
        pack_channel_16(S.border_block.data() + static_cast<size_t>(face) * kLayer, kLayer,
                        W, meshes.gpu_words, meshes.gpu_channels[3 + face]);
    }

    // Канал 15: кольцо блоков (16-битные, Chunk_Ring::kSize элементов).
    pack_channel_16(S.ring_block.data(), Chunk_Ring::kSize, W, meshes.gpu_words, meshes.gpu_channels[15]);

    // Каналы 9-14: свет на границах (8-битные).
    for (int face = 0; face < 6; ++face) {
        pack_channel_8(S.border_light.data() + static_cast<size_t>(face) * kLayer, kLayer,
                       W, meshes.gpu_words, meshes.gpu_channels[9 + face]);
    }

    // Каналы 16-21: метаданные на границах (8-битные).
    for (int face = 0; face < 6; ++face) {
        pack_channel_8(S.border_meta.data() + static_cast<size_t>(face) * kLayer, kLayer,
                       W, meshes.gpu_words, meshes.gpu_channels[16 + face]);
    }

    // Канал 22: метаданные кольца (8-битные).
    pack_channel_8(S.ring_meta.data(), Chunk_Ring::kSize, W, meshes.gpu_words, meshes.gpu_channels[22]);

    // Каналы 23-24: LOD (если lod_stride > 1 и есть solid).
    if (has_lod_proxy) {
        pack_channel_16(S.lod_blocks.data(), kVoxels, W, meshes.gpu_words, meshes.gpu_channels[23]);
        pack_channel_8(S.lod_meta.data(), kVoxels, W, meshes.gpu_words, meshes.gpu_channels[24]);
    } else {
        // Заглушка: канал не читается (lod_stride == 1), но заголовок должен быть корректным.
        // Однородный канал (0 бит) хранит значение прямо в первом слове и не зависит от палитры.
        meshes.gpu_channels[23] = {static_cast<uint32_t>(meshes.gpu_words.size()),
                                   static_cast<uint32_t>(meshes.gpu_words.size()) + 1u, 0u};
        meshes.gpu_words.push_back(static_cast<uint32_t>(Block_Types::Air));
        const uint8_t zero = 0;
        pack_channel_8(&zero, 1, W, meshes.gpu_words, meshes.gpu_channels[24]);
    }

    meshes.gpu_upload_pending = true;
    return meshes;
}

Gpu_Mesh_Tables gpu_mesh_tables() {
    const Mesh_Tables& tab = mesh_tables();
    Gpu_Mesh_Tables out;
    const size_t capacity = Block_Registry::get_instance().id_capacity();
    out.flags.assign(capacity, 0u);
    for (size_t i = 0; i < capacity && i < tab.flags.size(); ++i) out.flags[i] = tab.flags[i];
    for (size_t i = 0; i < out.light_coarse.size(); ++i) {
        out.light_coarse[i] = tab.light_coarse[i];
    }
    // Боксы блоков формы (единица — 1/64 клетки): индекс [форма * 256 + метаданные] -> (число, смещение).
    out.shape_index.assign(static_cast<size_t>(Block_Shape::Count) * 256 * 2, 0u);
    for (uint32_t shape = 1; shape < static_cast<uint32_t>(Block_Shape::Count); ++shape) {
        for (uint32_t meta = 0; meta < 256; ++meta) {
            Shape_Box boxes[16];
            const int count = shape_render_boxes(static_cast<Block_Shape>(shape), static_cast<uint8_t>(meta), boxes);
            const size_t at = (static_cast<size_t>(shape) * 256 + meta) * 2;
            out.shape_index[at] = static_cast<uint32_t>(count);
            out.shape_index[at + 1] = static_cast<uint32_t>(out.shape_boxes.size() / 2);
            for (int b = 0; b < count; ++b) {
                const auto q = [](float v) { return static_cast<uint32_t>(std::lround(v * 64.0f)); };
                const Shape_Box& box = boxes[b];
                out.shape_boxes.push_back(q(box.lo.x) | (q(box.lo.y) << 7) | (q(box.lo.z) << 14) | (q(box.hi.x) << 21));
                out.shape_boxes.push_back(q(box.hi.y) | (q(box.hi.z) << 7));
            }
        }
    }
    if (out.shape_boxes.empty()) out.shape_boxes.assign(2, 0u);   // пустой SSBO не создаём
    return out;
}

bool block_occludes_view(Block_Types type) {
    const size_t id = static_cast<size_t>(static_cast<Block_ID>(type));
    return id < static_cast<size_t>(k_max_block_types) && mesh_tables().occludes[id] != 0;
}

uint64_t Chunk::allocate_geometry_version() {
    return ++g_geometry_version_counter;
}

bool Chunk::apply_mesh(Chunk_Meshes meshes) {
    // Allocate before changing the version or connectivity. On allocation
    // failure retain the previous complete mesh and schedule a full retry.
    std::shared_ptr<const Chunk_Meshes> next;
    try {
        next = std::make_shared<const Chunk_Meshes>(std::move(meshes));
    } catch (const std::bad_alloc&) {
        mark_mesh_dirty();
        return false;
    }
    if (!same_connectivity(get_meshes(), *next)) g_connectivity_epoch.fetch_add(1, std::memory_order_relaxed);
    m_meshes = std::move(next);
    m_dirty_section_mask = 0u;
    m_is_mesh_dirty = false;
    m_geometry_dirty = false;
    m_mesh_version = ++g_mesh_version_counter;
    return true;
}

void Chunk::touch_mesh_version() {
    m_mesh_version = ++g_mesh_version_counter;
}

bool Chunk::is_empty() const {
    return get_meshes().gpu_kinds == 0;
}

Block_Types Chunk::get_block(int x, int y, int z) const {
    if (x < 0 || x >= Config::chunk_size ||
        y < 0 || y >= Config::chunk_height ||
        z < 0 || z >= Config::chunk_size) {
        return Block_Types::Air;
    }
    return m_blocks.get(x, y, z);
}

uint8_t Chunk::get_meta(int x, int y, int z) const {
    if (x < 0 || x >= Config::chunk_size ||
        y < 0 || y >= Config::chunk_height ||
        z < 0 || z >= Config::chunk_size) {
        return 0;
    }
    return m_blocks.get_meta(x, y, z);
}

void Chunk::set_meta(int x, int y, int z, uint8_t value) {
    if (x < 0 || x >= Config::chunk_size ||
        y < 0 || y >= Config::chunk_height ||
        z < 0 || z >= Config::chunk_size) {
        return;
    }
    if (m_blocks.get_meta(x, y, z) == value) return;
    m_blocks.set_meta(x, y, z, value);
    ++m_blocks_version;
    mark_section_mesh_dirty(y);
    // Метаданные (например, направление печи или состояние блока) тоже являются
    // частью сохранения чанка: не сбрасываем этот флаг до записи в Region_File.
    const bool newSnapshot=!needs_work_snapshot();
    mark_modified();
    if(newSnapshot&&m_chunk_manager)m_chunk_manager->note_work_snapshot_dirty(*this);
}

bool Chunk::set_block(int x, int y, int z, Block_Types type) {
    if (x < 0 || x >= Config::chunk_size ||
        y < 0 || y >= Config::chunk_height ||
        z < 0 || z >= Config::chunk_size) {
        return false;
    }

    const Block_Types slot = m_blocks.get(x, y, z);
    if (slot == type) return false;

    // A change between two full opaque cubes is invisible when all six adjacent cells
    // are also full opaque cubes. Keep the block/palette/save state up to date, but do
    // not schedule a mesh job: no face can become exposed to air and the section's GPU
    // streams remain byte-for-byte valid. At a chunk border we conservatively remesh;
    // Chunk_Manager owns neighbour snapshots and can then update the adjacent chunk too.
    const auto is_full_opaque_cube = [](Block_Types block) {
        const Block_Properties& props = get_block_props(block);
        return props.is_opaque && props.mesh_type == Block_Mesh_Type::Solid &&
               props.mesh_style == Block_Mesh_Style::Block &&
               props.shape == Block_Shape::None && props.state == Block_State::Solid;
    };
    bool fully_hidden_replacement = is_full_opaque_cube(slot) && is_full_opaque_cube(type);
    if (fully_hidden_replacement) {
        static constexpr int kDirs[6][3] = {
            {-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}
        };
        for (const auto& d : kDirs) {
            const int nx = x + d[0], ny = y + d[1], nz = z + d[2];
            // Outside this chunk is treated as potentially visible; never guess about an
            // unloaded neighbour or skip a border update.
            if (nx < 0 || nx >= Config::chunk_size || ny < 0 || ny >= Config::chunk_height ||
                nz < 0 || nz >= Config::chunk_size ||
                !block_occludes_view(m_blocks.get(nx, ny, nz))) {
                fully_hidden_replacement = false;
                break;
            }
        }
    }

    const bool* sky_transparent = Block_Registry::get_instance().sky_transparent_table();
    const bool was_opaque = !sky_transparent[static_cast<Block_ID>(slot)];
    const bool now_opaque = !sky_transparent[static_cast<Block_ID>(type)];
    const size_t column = static_cast<size_t>(z) * Config::chunk_size + x;
    const int column_top=m_column_top_opaque[column];
    if ((!was_opaque && now_opaque && y>column_top) ||
        (was_opaque && !now_opaque && y==column_top)) {
        m_column_top_opaque.prepare_write();
    }

    // Потенциально бросающие операции должны закончиться до изменения
    // счётчиков и высот. После записи блока карта уже не выделяет память.
    m_blocks.set(x, y, z, type);
    if(was_opaque!=now_opaque||get_block_props(slot).light_emission!=get_block_props(type).light_emission){
        m_worker_local_light_ready=false;
        invalidate_optical_proof();
    }
    const bool was_air = (slot == Block_Types::Air);
    const bool now_air = (type == Block_Types::Air);
    if (was_air && !now_air) ++m_layer_block_count[y];
    else if (!was_air && now_air) --m_layer_block_count[y];

    if (!was_opaque && now_opaque) {
        if (y > column_top) m_column_top_opaque.set(column,y);
    } else if (was_opaque && !now_opaque && y == column_top) {
        // The removed block was the top: search only inside this section.
        int next=-1;
        for (int scan_y=y-1;scan_y>=0;--scan_y) {
            if (!sky_transparent[static_cast<Block_ID>(m_blocks.get(x,scan_y,z))]) {
                next=scan_y;
                break;
            }
        }
        m_column_top_opaque.set(column,next);
    }

    ++m_blocks_version;
    if (!fully_hidden_replacement) mark_section_mesh_dirty(y);
    // Любая игровая правка блока делает чанк кандидатом на сохранение при выгрузке,
    // Chunk_Manager::save_all() или очистке/смене мира.
    const bool newSnapshot=!needs_work_snapshot();
    mark_modified();
    if(newSnapshot&&m_chunk_manager)m_chunk_manager->note_work_snapshot_dirty(*this);
    return !fully_hidden_replacement;
}

uint8_t Chunk::get_light(int x, int y, int z) const {
    if (x < 0 || x >= Config::chunk_size ||
        y < 0 || y >= Config::chunk_height ||
        z < 0 || z >= Config::chunk_size) {
        return 0;
    }
    return m_block_light.get_block(x, y, z);
}

void Chunk::set_light(int x, int y, int z, uint8_t level) {
    if (x < 0 || x >= Config::chunk_size ||
        y < 0 || y >= Config::chunk_height ||
        z < 0 || z >= Config::chunk_size) {
        return;
    }
    // Не трогаем m_is_mesh_dirty здесь: Chunk_Manager::propagate_light правит свет пачкой
    // (много клеток за раз, часто в нескольких чанках) и сам решает, когда и какие чанки
    // пометить на пересборку меша — иначе один вызов set_light пометил бы чанк грязным
    // посреди ещё не завершённого BFS-прохода, что бессмысленно.
    m_block_light.set_block(x, y, z, level);
}

glm::vec3 Chunk::get_world_position(int local_x, int local_y, int local_z) const {
    return glm::vec3(
        static_cast<float>(m_chunk_x * Config::chunk_size + local_x),
        static_cast<float>(m_chunk_y * Config::chunk_height + local_y),
        static_cast<float>(m_chunk_z * Config::chunk_size + local_z)
    );
}



Chunk_Residency::ResidentMemory Chunk::resident_memory()const noexcept{
    using namespace Chunk_Residency;
    ResidentMemory p;
    p.owned[size_t(HeapKind::Blocks)]=m_blocks.owned_capacity_bytes();
    p.owned[size_t(HeapKind::Light)]=m_block_light.heap_capacity_bytes();
    p.owned[size_t(HeapKind::Height)]=m_column_top_opaque.heap_bytes();
    if(m_resolved_light_candidate)p.owned[size_t(HeapKind::Proof)]+=sizeof(*m_resolved_light_candidate);
    if(m_resolved_sky_candidate)p.owned[size_t(HeapKind::Proof)]+=sizeof(*m_resolved_sky_candidate)+
        m_resolved_sky_candidate->stamp.optics.capacity()*sizeof(Resolved_Sky_Proof::Digest);
    p.shared[0]=m_blocks.shared_word_capacity();
    p.shared[1]=m_blocks.initial_sky_capacity();
    if(m_meshes){
        size_t bytes=sizeof(*m_meshes)+m_meshes->gpu_words.capacity()*sizeof(uint32_t);
        for(const auto& section:m_meshes->sections)
            bytes+=section.conn.face_comps.capacity()*sizeof(Section_Connectivity::Face_Comp)+
                   section.conn.masks.capacity()*sizeof(uint64_t);
        p.shared[2]={m_meshes.get(),bytes,HeapKind::Mesh};
    }
    if(m_worker_roofs){
        size_t bytes=sizeof(*m_worker_roofs)+m_worker_roofs->layers.capacity()*sizeof(m_worker_roofs->layers[0]);
        for(const auto& layer:m_worker_roofs->layers)bytes+=layer.tops.heap_bytes();
        p.shared[3]={m_worker_roofs.get(),bytes,HeapKind::Proof};
    }
    return p;
}
