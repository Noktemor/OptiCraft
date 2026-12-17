#pragma once
#include "world/storage/Region_File.h"
#include "world/lighting/Light_Optical_Digest.h"
#include "world/chunks/Chunk_Height_Map.h"

// Worker-only roof recovery. A missing final sky cache must not make a
// persisted roof invisible when its whole column has left the render window.
struct Light_Saved_Roofs {
    using Position=Resolved_Sky_Proof::Position;
    using Digest=Resolved_Sky_Proof::Digest;
    struct Layer {Position position;Digest optics;Chunk_Height_Map tops;};
    std::vector<Layer> layers;

    static bool decode(Region_File& region,Position p,Digest optical,
                       std::span<const bool> transparent,std::span<const uint8_t> emission,
                       Chunk_Height_Map& roof){
        constexpr int n=Config::chunk_size;
        const int h=std::min(Config::chunk_height,Config::world_max_y-p[1]*Config::chunk_height+1);
        if(optical==Light_Optical_Digest::uniform(16)){roof.fill(-1);return true;}
        if(optical==Light_Optical_Digest::opaque_zero()){roof.fill(h-1);return true;}
        // The optical digest already binds all rows. Reuse mixed roofs across
        // adjacent Y loads, with a separate key for the clipped top layer.
        struct Cached {Digest digest{};int height=0;Chunk_Height_Map tops;};
        static thread_local std::array<Cached,64> cache;
        auto& item=cache[optical[0]%cache.size()];
        if(item.height==h&&item.digest==optical){roof=item.tops;return true;}
        Chunk_Block_Grid grid;Digest verified;
        if(!region.read({p[0],p[1],p[2]},grid)||
           !Light_Optical_Digest::fingerprint(grid,transparent,emission,verified)||verified!=optical)return false;
        std::array<int8_t,n*n> top;top.fill(-1);
        std::array<Block_ID,n> row;
        for(int y=0;y<h;++y)for(int z=0;z<n;++z){
            grid.unpack_row(y,z,row.data());
            for(int x=0;x<n;++x)if(!transparent[row[x]])top[z*n+x]=int8_t(y);
        }
        roof.assign(top);item=Cached{optical,h,roof};return true;
    }

    static std::shared_ptr<const Light_Saved_Roofs> read(Region_File& region,Position center,
            std::span<const bool> transparent,std::span<const uint8_t> emission){
        if(!Resolved_Sky_Proof::valid(center)||center[1]>=Config::world_max_chunk_y)return {};
        std::array<Position,Config::world_height_chunks> keys;
        std::array<Digest,Config::world_height_chunks> values;
        size_t count=0;
        for(int cy=center[1]+1;cy<=Config::world_max_chunk_y;++cy)keys[count++]={center[0],cy,center[2]};
        if(!region.try_light_optics({keys.data(),count},{values.data(),count}))return {};
        std::shared_ptr<Light_Saved_Roofs> result;
        for(size_t i=0;i<count;++i){
            if(values[i]==Resolved_Light_Proof::no_record)continue;
            Chunk_Height_Map roof;
            if(!decode(region,keys[i],values[i],transparent,emission,roof))continue;
            if(!result)result=std::make_shared<Light_Saved_Roofs>();
            result->layers.push_back({keys[i],values[i],std::move(roof)});
        }
        return result;
    }
};
