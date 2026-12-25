#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/crafting/Mushroom_Shape.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <algorithm>
#include <map>
#include <set>
#include <tuple>
#include <iostream>
#include <stdexcept>
#include <fstream>
using B=Block_Types;using Key=std::tuple<int,int,int>;
static void ck(bool v,const char* why){if(!v)throw std::runtime_error(why);}
static std::vector<uint32_t> fungal(const std::vector<uint32_t>& all){
    std::vector<uint32_t> out;
    for(auto w:all)if(!(w&0x80000000u)&&Mushroom_Growth::large(static_cast<B>(uint16_t(w))))out.push_back(w);
    return out;
}
template<class T> static void write(std::ofstream& out,const std::vector<T>& v){
    const uint32_t n=uint32_t(v.size());out.write(reinterpret_cast<const char*>(&n),4);
    out.write(reinterpret_cast<const char*>(v.data()),v.size()*sizeof(T));
}
int main(int argc,char**argv)try{
    ck(argc==2,"fixture output required");
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    World_Generator g("Classic",31337,Dimension_Id::Single_Biome);
    g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(Biome_Id::Mushroom_Fields);
    std::map<Key,B> world;
    std::map<Key,std::vector<uint32_t>> sections;
    for(int z=-4;z<=4;++z)for(int x=-4;x<=4;++x)for(int y=1;y<=12;++y){
        std::vector<uint32_t> ops;Generation_Overlay direct(x,y,z,ops);
        g.place_giant_mushrooms_in_chunk(direct);
        if(ops.empty())continue;
        ck(ops==fungal(ops),"only fungal writes");
        sections.emplace(Key{x,y,z},ops);
        direct.replay([&](int lx,int ly,int lz,B b){
            ck(world.emplace(Key{x*32+lx,y*32+ly,z*32+lz},b).second,"no overlapping sites");
        },[](int,int,int,uint8_t){throw std::runtime_error("unexpected metadata");});
    }
    ck(!world.empty(),"natural sites");
    int red=0,brown=0,cross=0,negative=0;
    for(const auto& [key,b]:world){
        if(b!=Mushroom_Growth::stem)continue;
        auto [x,y,z]=key;
        if(world.contains(Key{x,y-1,z})||x< -95||x>95||z< -95||z>95)continue;
        ck(g.get_block(x,y-1,z)==Mushroom_Growth::mycelium,"root on natural soil");
        const bool r=world.contains(Key{x,y+5,z})&&world.at(Key{x,y+5,z})==Mushroom_Growth::red_cap;
        const auto p=Mushroom_Growth::shape({x,y,z},r?B::Mushroom:B::Brown_Mushroom);
        if(r)++red;else ++brown;if(x<0||z<0)++negative;
        bool adjacent=false;
        for(const auto& [q,t]:p){
            ck(world.contains(Key{q.x,q.y,q.z})&&world.at(Key{q.x,q.y,q.z})==t,"complete cross-section shape");
            ck(g.get_block(q.x,q.y,q.z)==B::Air,"immutable natural base is air");
            auto fd=[](int v){return (v>=0?v:v-31)/32;};
            adjacent|=fd(q.x)!=fd(x)||fd(q.y)!=fd(y)||fd(q.z)!=fd(z);
        }
        if(adjacent)++cross;
    }
    ck(red>0&&brown>0&&cross>0&&negative>0,"both species, negative and boundary sites");
    int checked=0,actual=0,negative_sections=0;
    std::ofstream fixture(argv[1],std::ios::binary);
    ck(bool(fixture),"fixture file");
    const uint32_t planned=uint32_t(std::min<size_t>(sections.size(),10));
    fixture.write(reinterpret_cast<const char*>(&planned),4);
    for(auto& [coord,ops]:sections){
        if(checked>=int(planned))break;
        auto [x,y,z]=coord;
        std::vector<uint32_t> cpu,native,native_repeat;
        Generation_Overlay a(x,y,z,cpu),b(x,y,z,native,nullptr,nullptr,true),c(x,y,z,native_repeat,nullptr,nullptr,true);
        collect_generation_overlay(g,a);collect_generation_overlay(g,b);collect_generation_overlay(g,c);
        ck(fungal(cpu)==ops&&fungal(native)==ops&&native==native_repeat,"CPU/native same fungal writes and repeat");
        for(uint32_t w:ops){
            const uint32_t marker=((w>>18u)&8191u)<<18u|Gpu_Native_Flora::scene_tag;
            ck(std::find(native.begin(),native.end(),marker)<std::find(native.begin(),native.end(),w),"native scene precedes fungal override");
        }
        // Actual generated base, then actual production CPU finalization.
        Chunk chunk(x,y,z,g);auto p=g.prepare_chunk_column(x,z,{y});g.generate_prepared_chunk(p,0,chunk);
        std::array<Block_ID,32768> base{};chunk.get_blocks().unpack(base.data());
        std::vector<uint32_t> packed(16384);
        for(size_t i=0;i<packed.size();++i)packed[i]=uint32_t(base[i*2])|(uint32_t(base[i*2+1])<<16u);
        // Precede every fungal command with a synthetic ordinary flora write:
        // verifies that the production overlay really overrides earlier flora.
        std::vector<uint32_t> order;order.reserve(ops.size()*2);
        for(auto w:ops)order.push_back((w&0xffff0000u)|uint32_t(B::Mushroom));
        order.insert(order.end(),ops.begin(),ops.end());
        write(fixture,packed);write(fixture,order);
        chunk.finish_generation(false,true);
        for(auto w:ops){int lx=(w>>16u)&31,lz=(w>>21u)&31,ly=(w>>26u)&31;
            ck(chunk.get_block(lx,ly,lz)==static_cast<B>(uint16_t(w)),"materialized fungus");
            ++actual;}
        ++checked;if(x<0||z<0)++negative_sections;
    }
    ck(bool(fixture)&&checked==int(planned)&&negative_sections>0&&actual>0,"actual generated sections");
    World_Generator plains("Classic",31337,Dimension_Id::Single_Biome);
    plains.set_generation_algorithm(9);plains.set_hydrology_revision(2);plains.set_biome(Biome_Id::Plains);
    for(int x=-2;x<=2;++x){std::vector<uint32_t> out;Generation_Overlay o(x,3,x,out);plains.place_giant_mushrooms_in_chunk(o);ck(out.empty(),"no Plains mushrooms");}
    std::cout<<"PASS roots red="<<red<<" brown="<<brown<<" crossing="<<cross<<" negative="<<negative
             <<" actual sections="<<checked<<" actual mushroom voxels="<<actual<<" all planned voxels="<<world.size()<<'\n';
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
