#include "world/lighting/Chunk_Light_Grid.h"
#include <array>
#include <cassert>
#include <iostream>
#include <random>
int main(){
    constexpr size_t count=Chunk_Light_Grid::voxel_count;
    std::array<uint8_t,count> flat{},out{};
    std::vector<uint32_t> words(count/4);
    auto fill=[&](auto pattern){
        for(size_t i=0;i<count;++i)flat[i]=pattern(i);
        for(size_t j=0;j<words.size();++j)words[j]=uint32_t(flat[j*4])|(uint32_t(flat[j*4+1])<<8)|
            (uint32_t(flat[j*4+2])<<16)|(uint32_t(flat[j*4+3])<<24);
    };
    auto verify=[&](Chunk_Light_Grid& g){
        g.unpack(out.data());assert(out==flat);
        std::vector<uint8_t> wire;g.encode_light_payload(wire);
        Chunk_Light_Grid decoded;assert(decoded.decode_light_payload(wire));
        decoded.unpack(out.data());assert(out==flat);
        std::vector<uint32_t> capture;g.pack_capture_words(capture);assert(capture==words);
    };
    Chunk_Light_Grid g;
    fill([](size_t i){return uint8_t(((i/7+i/1024)%16)<<4|3);});
    assert(g.assign_resident_words(words)&&g.compact_cold()==count/2&&g.heap_capacity_bytes()==count/2);
    assert(g.constant_block_level()==3);verify(g);
    g.set_sky(1,2,3,13);const auto idx=size_t(2)*1024+3*32+1;flat[idx]=uint8_t(13<<4|3);
    g.unpack(out.data());assert(out==flat&&g.heap_capacity_bytes()>=count);
    fill([](size_t i){return uint8_t(0xd0|(i%16));});
    assert(g.assign_resident_words(words)&&g.compact_cold()==count/2);verify(g);
    std::array<uint8_t,32> row{};g.read_block_row(3,4,row.data());
    for(size_t x=0;x<32;++x)assert(row[x]==(flat[3*1024+4*32+x]&15));
    std::array<bool,6> faces{};assert(g.fill_sky(5,&faces));assert(g.heap_capacity_bytes()==count/2);
    for(auto& x:flat)x=uint8_t((x&15)|0x50);g.unpack(out.data());assert(out==flat&&std::all_of(faces.begin(),faces.end(),[](bool v){return v;}));
    g.clear_block();assert(g.is_uniform()&&g.get(4,4,4)==0x50);
    fill([](size_t i){return uint8_t((i/1024>=i%31?240:0)|2);});
    assert(g.assign_resident_words(words)&&g.compact_cold()==count-1024&&g.heap_capacity_bytes()==1024);verify(g);
    fill([](size_t i){return uint8_t(i%256);});
    assert(g.assign_resident_words(words)&&g.compact_cold()==0);verify(g);
    for(bool varyingSky:{false,true})for(int operation=0;operation<7;++operation){
        fill([&](size_t i){return varyingSky?uint8_t(((i/9)%16)<<4|7):uint8_t(0xa0|(i/9)%16);});
        Chunk_Light_Grid dense,cold;assert(dense.assign_resident_words(words)&&cold.assign_resident_words(words));
        assert(cold.compact_cold()==count/2);
        std::array<bool,6> da{},ca{};
        std::array<uint8_t,count> resolved{};
        for(size_t i=0;i<count;++i)resolved[i]=uint8_t((i/123)%16);
        std::array<int16_t,1024> tops{};for(size_t i=0;i<tops.size();++i)tops[i]=int16_t(i%24);
        switch(operation){
            case 0:dense.clear_sky();cold.clear_sky();break;
            case 1:dense.clear_block();cold.clear_block();break;
            case 2:assert(dense.fill_sky(5,&da)==cold.fill_sky(5,&ca)&&da==ca);break;
            case 3:dense.assign_local_block_levels(resolved);cold.assign_local_block_levels(resolved);break;
            case 4:dense.assign_resolved_sky_levels(resolved);cold.assign_resolved_sky_levels(resolved);break;
            case 5:assert(dense.replace_direct_sky(tops,0,da)==cold.replace_direct_sky(tops,0,ca)&&da==ca);break;
            case 6:dense.set_block(3,7,11,8);cold.set_block(3,7,11,8);break;
        }
        dense.unpack(flat.data());cold.unpack(out.data());assert(flat==out);
    }
    std::cout<<"lossless cold sky/block nibble packing, cutoff, materialization, row, wire and capture parity PASS\n";
}
