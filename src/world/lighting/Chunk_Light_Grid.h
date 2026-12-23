#pragma once
#include "utils/configs/Config_World.h"
#include "world/generation/Generation_Light_Propagation.h"
#include "world/lighting/Light_DOD_Kernels.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

// Each voxel stores BOTH Minecraft-style block light and sky light in one byte:
// low nibble = block light (0..15), high nibble = sky light (0..15).
//
// Полностью однородный чанк хранит байт; с однородными горизонтальными
// слоями — байт на слой. Разреженные правки при необходимости разворачивают
// полный массив; compact() сжимает его обратно без потери значений.

class Chunk_Light_Grid {
public:
    static constexpr size_t voxel_count = size_t(Config::chunk_size)*Config::chunk_size*Config::chunk_height;
    static constexpr size_t byte_count = voxel_count;

private:
    uint8_t m_uniform = 0;
    bool m_coldSky=false; // in half-volume mode, true = packed sky, low nibble constant
    // Empty: one byte for the chunk. H bytes: one uniform value per Y
    // layer. One byte per X/Z column is a direct-sky cutoff with a
    // constant block-light nibble. Otherwise dense. Wire layouts are unchanged.
    std::vector<uint8_t> m_data;
    static constexpr size_t layer_bytes=Config::chunk_size*Config::chunk_size;
    static constexpr size_t layers=Config::chunk_height;
    static constexpr size_t cold_bytes=byte_count/2;
    static_assert(layers<layer_bytes && layers<=255);
    bool layered() const noexcept {return m_data.size()==layers;}
    bool direct_sky() const noexcept {return m_data.size()==layer_bytes;}
    bool cold_packed()const noexcept{return m_data.size()==cold_bytes;}
    uint8_t value_at(size_t i) const noexcept {
        const auto size=m_data.size();
        if(size==0)return m_uniform;
        if(size==byte_count)return m_data[i];
        if(size==layers)return m_data[i/layer_bytes];
        if(size==cold_bytes){
            const uint8_t nibble=(m_data[i>>1]>>((i&1)*4))&15u;
            return uint8_t(m_uniform|(m_coldSky?nibble<<4:nibble));
        }
        return uint8_t(m_uniform | (i/layer_bytes>=m_data[i%layer_bytes]?0xf0u:0u));
    }
    void unpack_direct_sky(uint8_t* out) const noexcept {
        const auto* heights=m_data.data();
        for(size_t y=0;y<layers;++y)
            Light_DOD::unpack_sky_plane(out+y*layer_bytes,heights,m_uniform,uint8_t(y),layer_bytes);
    }
    void unpack_cold(uint8_t* out)const noexcept{
        for(size_t i=0;i<cold_bytes;++i){
            const uint8_t p=m_data[i],a=p&15u,b=p>>4;
            out[i*2]=uint8_t(m_uniform|(m_coldSky?a<<4:a));
            out[i*2+1]=uint8_t(m_uniform|(m_coldSky?b<<4:b));
        }
    }
    void ensure_dense() {
        if(m_data.empty())m_data.assign(byte_count,m_uniform);
        else if(layered()){
            std::vector<uint8_t> dense(byte_count);
            for(size_t y=0;y<layers;++y)
                std::memset(dense.data()+y*layer_bytes,m_data[y],layer_bytes);
            m_data.swap(dense);
        }else if(direct_sky()){
            std::vector<uint8_t> dense(byte_count);
            unpack_direct_sky(dense.data());
            m_data.swap(dense);
        }else if(cold_packed()){
            std::vector<uint8_t> dense(byte_count);
            unpack_cold(dense.data());
            m_data.swap(dense);
        }
    }

    bool commit_sky_plane(size_t y,const uint8_t* next,std::array<bool,6>* faces) {
        auto* old=m_data.data()+y*layer_bytes;
        if(std::memcmp(old,next,layer_bytes)==0)return false;
        constexpr size_t side=Config::chunk_size;
        if(faces){
            if(y==0)(*faces)[2]=true;
            if(y+1==layers)(*faces)[3]=true;
            if(!(*faces)[4]&&std::memcmp(old,next,side)!=0)(*faces)[4]=true;
            if(!(*faces)[5]&&std::memcmp(old+layer_bytes-side,next+layer_bytes-side,side)!=0)(*faces)[5]=true;
        }
        for(size_t z=0;z<side;++z){
            const size_t i=z*side;
            if(std::memcmp(old+i,next+i,side)==0)continue;
            if(faces){
                (*faces)[0]|=old[i]!=next[i];
                (*faces)[1]|=old[i+side-1]!=next[i+side-1];
            }
            std::memcpy(old+i,next+i,side);
        }
        return true;
    }

    static constexpr size_t index(int x, int y, int z) {
        return (static_cast<size_t>(y) * Config::chunk_size + static_cast<size_t>(z)) *
               Config::chunk_size + static_cast<size_t>(x);
    }

    void write(size_t i, uint8_t value) {
        if (m_data.size()!=byte_count) {
            if (value == value_at(i)) return;
            ensure_dense();
        }
        m_data[i] = value;
    }

public:
    // Full packed byte for this voxel: low nibble = block light, high nibble = sky light.
    uint8_t get(int x, int y, int z) const {
        return value_at(index(x, y, z));
    }

    uint8_t get_block(int x, int y, int z) const {
        return static_cast<uint8_t>(get(x, y, z) & 0x0Fu);
    }

    // A constant block channel can coexist with nonuniform direct skylight.
    // -1 means the representation cannot cheaply certify a constant value.
    int constant_block_level() const noexcept {
        return m_data.empty()||direct_sky()||(cold_packed()&&m_coldSky) ? int(m_uniform&15u) : -1;
    }
    void read_block_row(int y,int z,uint8_t* out) const noexcept {
        constexpr size_t n=Config::chunk_size;
        if(m_data.size()==byte_count)
            Light_DOD::read_block_levels(out,m_data.data()+index(0,y,z),n);
        else if(cold_packed()&&!m_coldSky){
            const auto i=index(0,y,z);for(size_t x=0;x<n;++x)out[x]=value_at(i+x)&15u;
        }else std::fill_n(out,n,uint8_t((layered()?m_data[y]:m_uniform)&15u));
    }

    uint8_t get_sky(int x, int y, int z) const {
        return static_cast<uint8_t>(get(x, y, z) >> 4);
    }

    void set_block(int x, int y, int z, uint8_t level) {
        const uint8_t packed = get(x, y, z);
        write(index(x, y, z), static_cast<uint8_t>((packed & 0xF0u) | (level & 0x0Fu)));
    }

    bool set_sky(int x, int y, int z, uint8_t level) {
        const size_t i=index(x,y,z);
        const uint8_t packed=value_at(i);
        const uint8_t next=static_cast<uint8_t>((packed & 0x0Fu) | ((level & 0x0Fu) << 4));
        if(next==packed)return false;
        ensure_dense();
        m_data[i]=next;
        return true;
    }

    // Private generation-only path: set direct sky in y,z,x order, preserving
    // existing light in unlit cells and the block-light nibble everywhere.
    void set_initial_direct_sky(std::span<const uint32_t> cutoffs, int base_y) {
        if(cutoffs.size()!=layer_bytes)return;
        if(m_data.empty() && (m_uniform&0xf0u)==0xf0u)return;
        // Clamp using wide coordinates before converting to a local index.
        const uint32_t first=uint32_t(std::clamp(
            int64_t(Config::world_min_y)-base_y,int64_t(0),int64_t(layers)));
        const uint32_t end=uint32_t(std::clamp(
            int64_t(Config::world_max_y)-base_y+1,int64_t(0),int64_t(layers)));
        if(first>=end)return;
        const auto [lo,hi]=std::minmax_element(cutoffs.begin(),cutoffs.end());
        const uint32_t begin=std::max(first,*lo);
        if(begin>=end)return;
        if(begin==0 && end==layers && *hi==0){fill_sky(15);return;}
        if(*lo==*hi && (m_data.empty()||layered())) {
            // Straight sky cutoff: each whole Y plane has one value.
            if(m_data.empty())m_data.assign(layers,m_uniform);
            for(uint32_t y=begin;y<end;++y)m_data[y]|=0xf0u;
            compact();
            return;
        }
        if(m_data.empty() && !(m_uniform&0xf0u) && first==0 && end==layers){
            m_data.resize(layer_bytes);
            for(size_t i=0;i<layer_bytes;++i)
                m_data[i]=uint8_t(std::min(uint32_t(layers),cutoffs[i]));
            return;
        }
        ensure_dense();
        for(uint32_t y=begin;y<end;++y){
            auto* dst=m_data.data()+size_t(y)*layer_bytes;
            if(y>=*hi){
                for(size_t c=0;c<layer_bytes;++c)dst[c]|=0xf0u;
            }else{
                Light_DOD::add_direct_sky(dst,cutoffs.data(),y,layer_bytes);
            }
        }
    }

    // Authoritative direct-sky replacement (not additive generation seeds).
    // Full valid chunks can retain the compact cutoff layout without allocating
    // a dense light field. Partial world-top chunks preserve out-of-world cells.
    bool replace_direct_sky(std::span<const int16_t> tops,int base_y,std::array<bool,6>& faces) {
        faces.fill(false);
        if(tops.size()!=layer_bytes)return false;
        const size_t first=size_t(std::clamp(int64_t(Config::world_min_y)-base_y,int64_t(0),int64_t(layers)));
        const size_t end=size_t(std::clamp(int64_t(Config::world_max_y)-base_y+1,int64_t(0),int64_t(layers)));
        if(first>=end)return false;
        std::array<uint8_t,layer_bytes> cutoffs{};
        for(size_t i=0;i<layer_bytes;++i)
            cutoffs[i]=uint8_t(std::clamp(int64_t(tops[i])-base_y+1,int64_t(0),int64_t(layers)));
        if(first==0&&end==layers&&(direct_sky()||(m_data.empty()&&((m_uniform>>4)==0||(m_uniform>>4)==15)))){
            bool changed=false;
            constexpr size_t side=Config::chunk_size;
            const uint8_t uniform_cutoff=(m_uniform&240u)?0:uint8_t(layers);
            for(size_t i=0;i<layer_bytes;++i){
                const uint8_t old=direct_sky()?m_data[i]:uniform_cutoff,now=cutoffs[i];
                if(old==now)continue;
                changed=true;
                faces[0]|=i%side==0;faces[1]|=i%side==side-1;
                faces[2]|=std::min(old,now)==0;
                faces[3]|=std::max(old,now)==layers;
                faces[4]|=i<side;faces[5]|=i>=layer_bytes-side;
            }
            if(!changed)return false;
            if(std::all_of(cutoffs.begin(),cutoffs.end(),[](uint8_t c){return c==0;})){
                m_uniform=uint8_t((m_uniform&15u)|240u);std::vector<uint8_t>().swap(m_data);
            }else if(std::all_of(cutoffs.begin(),cutoffs.end(),[](uint8_t c){return c==layers;})){
                m_uniform&=15u;std::vector<uint8_t>().swap(m_data);
            }else {m_data.assign(cutoffs.begin(),cutoffs.end());m_uniform&=15u;}
            return true;
        }
        if(cold_packed())ensure_dense(); // promotion to the hot dense edit path
        // Decode compact representations once, but do not materialize them if
        // the computed valid planes are identical to the stored light.
        std::array<uint8_t,layer_bytes> old_plane{},next{};
        bool changed=false;
        for(size_t y=first;y<end;++y){
            const uint8_t* old=nullptr;
            if(m_data.empty()){old_plane.fill(m_uniform);old=old_plane.data();}
            else if(layered()){old_plane.fill(m_data[y]);old=old_plane.data();}
            else if(direct_sky()){
                Light_DOD::unpack_sky_plane(old_plane.data(),m_data.data(),m_uniform,uint8_t(y),layer_bytes);
                old=old_plane.data();
            }else old=m_data.data()+y*layer_bytes;
            Light_DOD::sky_plane(next.data(),old,cutoffs.data(),uint8_t(y),layer_bytes);
            if(std::memcmp(old,next.data(),layer_bytes)==0)continue;
            ensure_dense();
            changed|=commit_sky_plane(y,next.data(),&faces);
        }
        return changed;
    }

    // Generation only: validate every packed light byte against the authoritative
    // direct sky and finalized block IDs before changing the grid. This is an
    // initial seed field, not propagated light. On failure the grid is unchanged.
    bool adopt_initial_seeds(std::span<const uint32_t> words,
                             std::span<const uint32_t> blocks, const uint8_t* emission) {
        if (words.size()!=voxel_count/4 || blocks.size()!=voxel_count/2 || !emission) return false;
        const uint8_t first=static_cast<uint8_t>(words.front());
        bool uniform=true;
        bool keep_cutoffs=direct_sky();
        for (size_t w=0; w<words.size(); ++w) {
            for (unsigned lane=0; lane<4; ++lane) {
                const size_t i=w*4+lane;
                const uint16_t id=static_cast<uint16_t>(blocks[i/2] >> ((i&1u)*16u));
                const uint8_t old=value_at(i);
                // Only a private, unpropagated grid can adopt this seed field.
                if ((old&15u)!=0u || emission[id]>15u) return false;
                const uint8_t value=static_cast<uint8_t>(words[w]>>(lane*8u));
                if (value!=static_cast<uint8_t>((old&0xf0u)|emission[id])) return false;
                uniform &= value==first;
                keep_cutoffs &= (value&0xfu)==0;
            }
        }
        if(keep_cutoffs)return true;
        if (uniform) { m_uniform=first; m_data.clear(); m_data.shrink_to_fit(); }
        else {
            m_data.resize(voxel_count);
            for (size_t w=0; w<words.size(); ++w)
                for (unsigned lane=0; lane<4; ++lane)
                    m_data[w*4+lane]=static_cast<uint8_t>(words[w]>>(lane*8u));
        }
        return true;
    }

    // Called only after authoritative seed adoption, before the chunk is shared.
    // Validate the isolated block solution and unchanged sky seed nibble.
    // The world-column skylight pass is authoritative for the high nibble.
    bool adopt_local_block_light(std::span<const uint32_t> seeds,
                                 std::span<const uint32_t> result,
                                 std::span<const uint32_t> blocks, const bool* transparent) {
        using namespace Generation_Light_Propagation;
        if (!matches<true>(seeds,result,blocks,transparent)) return false;
        for(size_t i=0;i<voxel_count;++i)
            if (value_at(i)!=byte_at(seeds,i)) return false;
        const uint8_t first=static_cast<uint8_t>((byte_at(seeds,0)&240u)|(byte_at(result,0)&15u));
        bool uniform=true;
        bool keep_cutoffs=direct_sky();
        for(size_t i=0;i<voxel_count;++i) {
            const uint8_t value=static_cast<uint8_t>((byte_at(seeds,i)&240u)|(byte_at(result,i)&15u));
            uniform &= value==first;
            keep_cutoffs &= (value&0xfu)==0;
        }
        if(keep_cutoffs)return true;
        if(uniform) { m_uniform=first; m_data.clear(); m_data.shrink_to_fit(); }
        else {
            m_data.resize(voxel_count);
            for(size_t i=0;i<voxel_count;++i)
                m_data[i]=static_cast<uint8_t>((byte_at(seeds,i)&240u)|(byte_at(result,i)&15u));
        }
        return true;
    }

    // Resident snapshot: one repeated word or the complete packed byte volume.
    // Unlike seed adoption, preserve both already-propagated nibbles verbatim.
    bool assign_resident_words(std::span<const uint32_t> words) {
        if (words.size()!=1 && words.size()!=voxel_count/4) return false;
        const uint8_t first=uint8_t(words.front());
        const uint32_t repeated=uint32_t(first)*0x01010101u;
        if (std::all_of(words.begin(),words.end(),[&](uint32_t w){return w==repeated;})) {
            m_uniform=first;
            std::vector<uint8_t>().swap(m_data);
        } else {
            m_data.resize(voxel_count);
            for (size_t i=0;i<voxel_count;++i)
                m_data[i]=uint8_t(words[words.size()==1?0:i/4]>>((i&3u)*8u));
        }
        return true;
    }

    // Worker-only exact local contribution, retaining direct sky.
    void assign_local_block_levels(std::span<const uint8_t,voxel_count> levels) {
        if(std::all_of(levels.begin(),levels.end(),[&](uint8_t v){return v==levels.front();})) {
            const auto value=levels.front();
            if(m_data.empty()||direct_sky()||(cold_packed()&&m_coldSky)){m_uniform=uint8_t((m_uniform&240u)|value);return;}
            if(cold_packed()){
                m_uniform=uint8_t((m_uniform&240u)|value);std::vector<uint8_t>().swap(m_data);return;
            }
            for(auto& b:m_data)b=uint8_t((b&240u)|value);
        } else {
            ensure_dense();
            Light_DOD::merge_block_levels(m_data.data(),levels.data(),voxel_count);
        }
        compact();
    }

    void assign_resolved_sky_levels(std::span<const uint8_t,voxel_count> levels) {
        if(std::all_of(levels.begin(),levels.end(),[&](uint8_t v){return v==levels.front();})) {
            fill_sky(levels.front());
        } else {
            ensure_dense();
            Light_DOD::merge_sky_levels(m_data.data(),levels.data(),voxel_count);
        }
        compact();
    }

    void clear_block() {
        if(cold_packed()){
            m_uniform&=0xf0u;
            if(!m_coldSky)std::vector<uint8_t>().swap(m_data);
            return;
        }
        if (m_data.empty() || direct_sky()) { m_uniform &= 0xF0u; return; }
        for (auto& b : m_data) b &= 0xF0u;
    }

    void clear_sky() {
        if(cold_packed()){
            m_uniform&=15u;
            if(m_coldSky)std::vector<uint8_t>().swap(m_data);
            return;
        }
        if (m_data.empty() || direct_sky()) {
            m_uniform &= 0x0Fu;
            std::vector<uint8_t>().swap(m_data);
            return;
        }
        for (auto& b : m_data) b &= 0x0Fu;
    }

    // Устанавливает прямой небесный свет сразу для всего чанка, не трогая нижний
    // полубайт блочного света. Возвращает true только если хотя бы один воксель изменился.
    bool fill_sky(uint8_t level, std::array<bool, 6>* changed_faces = nullptr) {
        level &= 0x0Fu;
        const uint8_t sky_bits = static_cast<uint8_t>(level << 4);
        if (m_data.empty()) {
            const uint8_t next = static_cast<uint8_t>((m_uniform & 0x0Fu) | sky_bits);
            if (next == m_uniform) return false;
            m_uniform = next;
            if (changed_faces) changed_faces->fill(true);
            return true;
        }
        if(cold_packed()){
            if(!m_coldSky){
                if((m_uniform&240u)==sky_bits)return false;
                m_uniform=sky_bits;if(changed_faces)changed_faces->fill(true);return true;
            }
            ensure_dense();
        }
        bool changed = false;
        if(layered()){
            for(size_t y=0;y<layers;++y){
                auto& value=m_data[y];
                const uint8_t next=static_cast<uint8_t>((value&0x0fu)|sky_bits);
                if(next==value)continue;
                value=next;changed=true;
                if(changed_faces){
                    auto& faces=*changed_faces;
                    faces[0]=faces[1]=faces[4]=faces[5]=true;
                    if(y==0)faces[2]=true;
                    if(y+1==layers)faces[3]=true;
                }
            }
            return changed;
        }
        if(direct_sky()){
            constexpr size_t side=Config::chunk_size;
            for(size_t i=0;i<layer_bytes;++i){
                const auto cutoff=m_data[i];
                const bool changed_below=cutoff>0 && level!=0;
                const bool changed_above=cutoff<layers && level!=15;
                if(!changed_below && !changed_above)continue;
                changed=true;
                if(changed_faces){
                    auto& faces=*changed_faces;
                    const auto x=i%side,z=i/side;
                    if(x==0)faces[0]=true;
                    if(x+1==side)faces[1]=true;
                    if(changed_below || (cutoff==0 && changed_above))faces[2]=true;
                    if(changed_above || (cutoff==layers && changed_below))faces[3]=true;
                    if(z==0)faces[4]=true;
                    if(z+1==side)faces[5]=true;
                }
            }
            if(!changed)return false;
            m_uniform=uint8_t((m_uniform&0x0fu)|sky_bits);
            std::vector<uint8_t>().swap(m_data);
            return changed;
        }
        std::array<uint8_t,layer_bytes> next{};
        for(size_t y=0;y<layers;++y){
            Light_DOD::uniform_sky_plane(next.data(),m_data.data()+y*layer_bytes,sky_bits,layer_bytes);
            changed|=commit_sky_plane(y,next.data(),changed_faces);
        }
        return changed;
    }

    void fill(uint8_t level) {
        level &= 0x0Fu;
        m_uniform = static_cast<uint8_t>(level | (level << 4));
        m_data.clear();
        m_data.shrink_to_fit();
    }

    // Compact only lossless shapes. Most non-layered grids fail on the
    // first non-uniform plane and keep their original fast dense lookup.
    void compact() {
        if (m_data.empty() || direct_sky() || cold_packed()) return;
        const uint8_t first=m_data[0];
        if(layered()){
            if(!std::all_of(m_data.begin(),m_data.end(),[&](uint8_t b){return b==first;}))return;
            m_uniform=first;
            std::vector<uint8_t>().swap(m_data);
            return;
        }
        std::array<uint8_t,layers> planes{};
        for(size_t y=0;y<layers;++y){
            auto* start=m_data.data()+y*layer_bytes;
            const auto value=*start;
            if(!std::all_of(start,start+layer_bytes,[&](uint8_t b){return b==value;}))return;
            planes[y]=value;
        }
        if(std::all_of(planes.begin(),planes.end(),[&](uint8_t b){return b==first;})){
            m_uniform=first;
            std::vector<uint8_t>().swap(m_data);
        }else{
            std::vector<uint8_t> packed(planes.begin(),planes.end());
            m_data.swap(packed);
        }
    }

    // Opportunistic compression of a cold exact field. Hot writes retain the
    // existing dense path: the first real mutation can materialize the grid.
    // Wire payloads and GPU words are still the exact original packed bytes.
    size_t compact_cold() {
        if(m_data.size()!=byte_count)return 0;
        const size_t before=m_data.capacity();
        const uint8_t block=m_data[0]&15u,sky=m_data[0]&240u;
        bool uniformBlock=true,uniformSky=true;
        for(uint8_t v:m_data){
            uniformBlock&=(v&15u)==block;uniformSky&=(v&240u)==sky;
            if(!uniformBlock&&!uniformSky)return 0;
        }
        if(uniformBlock&&uniformSky){
            m_uniform=uint8_t(block|sky);std::vector<uint8_t>().swap(m_data);return before;
        }
        if(uniformBlock){
            std::array<uint8_t,layer_bytes> cutoffs;cutoffs.fill(uint8_t(layers));
            bool exact=true;
            for(size_t y=0;y<layers&&exact;++y)for(size_t c=0;c<layer_bytes;++c){
                const uint8_t v=m_data[y*layer_bytes+c]&240u;
                if(v==240u){if(cutoffs[c]==layers)cutoffs[c]=uint8_t(y);}
                else if(v!=0||cutoffs[c]!=layers){exact=false;break;}
            }
            if(exact){
                std::vector<uint8_t> packed(cutoffs.begin(),cutoffs.end());
                m_uniform=block;m_data.swap(packed);return before-m_data.capacity();
            }
        }
        std::vector<uint8_t> packed(cold_bytes);
        for(size_t i=0;i<cold_bytes;++i){
            const uint8_t a=m_data[i*2],b=m_data[i*2+1];
            packed[i]=uniformBlock?uint8_t((a>>4)|(b&240u)):uint8_t((a&15u)|((b&15u)<<4));
        }
        m_uniform=uniformBlock?block:sky;m_coldSky=uniformBlock;m_data.swap(packed);
        return before-m_data.capacity();
    }

    // Flat y,z,x bytes for shader uploads and cross-owner snapshots.
    void unpack(uint8_t* out) const {
        if (m_data.empty()) std::memset(out,m_uniform,byte_count);
        else if(layered()){
            for(size_t y=0;y<layers;++y)std::memset(out+y*layer_bytes,m_data[y],layer_bytes);
        }else if(direct_sky())unpack_direct_sky(out);
        else if(cold_packed())unpack_cold(out);
        else std::memcpy(out,m_data.data(),byte_count);
    }

    // Prepared CPU snapshots may retain compact planes; the graphics
    // admission path expands only when a GPU upload actually needs bytes.
    void pack_capture_words(std::vector<uint32_t>& out) const {
        if(m_data.empty()){out.assign(1,uint32_t(m_uniform)*0x01010101u);return;}
        if(layered()){
            out.resize(layers);
            for(size_t y=0;y<layers;++y)out[y]=uint32_t(m_data[y])*0x01010101u;
            return;
        }
        static_assert(byte_count%4==0);
        out.resize(byte_count/4);
        if constexpr(std::endian::native==std::endian::little) {
            unpack(reinterpret_cast<uint8_t*>(out.data()));
        }else{
            for(size_t j=0;j<byte_count;j+=4)
                out[j/4]=uint32_t(value_at(j))|(uint32_t(value_at(j+1))<<8u)|
                    (uint32_t(value_at(j+2))<<16u)|(uint32_t(value_at(j+3))<<24u);
        }
    }

    // Versioned light payload, independent of host endianness. Storage must
    // bind this to the block snapshot and its lighting dependencies, and CRC
    // the whole record before trusting it. These bytes alone are NOT a cache
    // validity proof. Compact grids never need to expand for serialization.
    void encode_light_payload(std::vector<uint8_t>& out) const {
        enum : uint8_t { Uniform, Layers, Cutoffs, Dense, Runs };
        if(cold_packed()){
            // Use the original disk codec without allocating a dense temporary
            // or changing the authoritative compact resident representation.
            out.clear();out.reserve(3+byte_count);out.push_back(1);out.push_back(Dense);out.push_back(0);
            size_t i=0;
            while(i<byte_count){
                const uint8_t value=value_at(i);size_t j=i+1;
                while(j<byte_count&&j-i<65535&&value_at(j)==value)++j;
                const size_t len=j-i;
                if(out.size()+3>=3+byte_count){out.resize(3);break;}
                out.push_back(value);out.push_back(uint8_t(len));out.push_back(uint8_t(len>>8));i=j;
            }
            if(i==byte_count){out[1]=Runs;return;}
            out.resize(3+byte_count);unpack_cold(out.data()+3);return;
        }
        const uint8_t kind=m_data.empty()?Uniform:layered()?Layers:direct_sky()?Cutoffs:Dense;
        out.clear();out.reserve(3+m_data.size());
        out.push_back(1);out.push_back(kind);
        out.push_back(kind==Uniform?m_uniform:kind==Cutoffs?uint8_t(m_uniform&15u):0);
        if(kind==Dense){
            // Count only runs that could beat the raw payload. No temporary
            // dense copy, no unbounded compression work on noisy light.
            size_t i=0;
            while(i<m_data.size()){
                size_t j=i+1;
                while(j<m_data.size()&&j-i<65535&&m_data[j]==m_data[i])++j;
                const size_t len=j-i;
                if(out.size()+3>=3+m_data.size()){out.resize(3);break;}
                out.push_back(m_data[i]);out.push_back(uint8_t(len));out.push_back(uint8_t(len>>8));i=j;
            }
            if(i==m_data.size()){out[1]=Runs;return;}
        }
        out.insert(out.end(),m_data.begin(),m_data.end());
    }
    // Strong failure guarantee: malformed payload leaves the live grid intact.
    bool decode_light_payload(std::span<const uint8_t> bytes) {
        if(bytes.size()<3||bytes[0]!=1)return false;
        const uint8_t kind=bytes[1],uniform=bytes[2];
        const auto body=bytes.subspan(3);
        size_t expected=0;
        switch(kind){
        case 0: if(!body.empty())return false;break;
        case 1: expected=layers;break;
        case 2: expected=layer_bytes;if(uniform>15)return false;break;
        case 3: expected=byte_count;break;
        case 4: {
            if(uniform||body.empty()||body.size()%3||body.size()>=byte_count)return false;
            size_t total=0;
            for(size_t i=0;i<body.size();i+=3){
                const size_t n=size_t(body[i+1])|(size_t(body[i+2])<<8);
                if(!n||n>byte_count-total)return false;
                total+=n;
            }
            if(total!=byte_count)return false;
            std::vector<uint8_t> next(byte_count);size_t at=0;
            for(size_t i=0;i<body.size();i+=3){
                const size_t n=size_t(body[i+1])|(size_t(body[i+2])<<8);
                std::memset(next.data()+at,body[i],n);at+=n;
            }
            m_data.swap(next);m_uniform=0;return true;
        }
        default:return false;
        }
        if(body.size()!=expected||((kind==1||kind==3)&&uniform))return false;
        if(kind==2&&std::any_of(body.begin(),body.end(),[](uint8_t n){return n>layers;}))return false;
        std::vector<uint8_t> next(body.begin(),body.end());
        m_data.swap(next);m_uniform=uniform;return true;
    }

    bool is_uniform() const { return m_data.empty(); }
    size_t heap_capacity_bytes()const noexcept{return m_data.capacity()*sizeof(uint8_t);}
    size_t memory_bytes() const { return m_data.size() + 1; }
    constexpr size_t size_bytes() const { return byte_count; }
};
