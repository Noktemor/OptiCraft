#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Ice_Spire.h"
#include "world/blocks/Packed_Ice.h"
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
static std::vector<uint32_t> ice(const std::vector<uint32_t>& all){
    std::vector<uint32_t> out;for(auto w:all)if(!(w&0x80000000u)&&uint16_t(w)==uint16_t(Packed_Ice::block))out.push_back(w);return out;
}
static void write(std::ofstream& out,const std::vector<uint32_t>& v){
    const uint32_t n=uint32_t(v.size());out.write(reinterpret_cast<const char*>(&n),4);
    out.write(reinterpret_cast<const char*>(v.data()),v.size()*4);
}
static int fd(int n){return (n>=0?n:n-31)/32;}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets/output");
    World_Generator g("Classic",31337,Dimension_Id::Single_Biome);
    g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(Biome_Id::Ice_Fields);
    std::set<Key> world;std::map<Key,std::vector<uint32_t>> sections;
    for(int z=-5;z<=5;++z)for(int x=-5;x<=5;++x)for(int y=1;y<=12;++y){
        std::vector<uint32_t> ops;Generation_Overlay o(x,y,z,ops);g.place_ice_spires_in_chunk(o);
        if(ops.empty())continue;ck(ops==ice(ops),"packed ice only");sections.emplace(Key{x,y,z},ops);
        o.replay([&](int lx,int ly,int lz,B b){ck(world.emplace(x*32+lx,y*32+ly,z*32+lz).second&&b==Packed_Ice::block,"nonoverlap");},
                 [](int,int,int,uint8_t){throw std::runtime_error("unexpected metadata");});
    }
    int roots=0,cross=0,negative=0;std::set<int> variants;
    for(int gz=-6;gz<=6;++gz)for(int gx=-6;gx<=6;++gx){
        auto a=Ice_Spire::anchor(gx,gz,31337);if(!a||std::abs(a->x)>128||std::abs(a->z)>128)continue;
        const int y=g.get_height(a->x,a->z)+1;
        if(!world.contains(Key{a->x,y,a->z}))continue;
        const auto root=g.get_block(a->x,y-1,a->z);ck(root==B::Snow_Block||root==B::Ice,"natural snowy root");
        bool wraps=false;for(auto p:Ice_Spire::shape({a->x,y,a->z},a->variant)){
            ck(world.contains(Key{p.x,p.y,p.z}),"complete ice shape across sections");
            ck(g.get_block(p.x,p.y,p.z)==B::Air,"unobstructed base");
            if(p.y==y)ck(get_block_props(g.get_block(p.x,y-1,p.z)).is_solid,"every bottom voxel supported");
            wraps|=fd(p.x)!=fd(a->x)||fd(p.z)!=fd(a->z)||fd(p.y)!=fd(y);
        }
        ++roots;cross+=wraps;negative+=a->x<0||a->z<0;variants.insert(a->variant);
    }
    ck(roots>4&&cross>0&&negative>0&&variants.size()>3,"real diverse cross-boundary spires");
    std::ofstream f(argv[1],std::ios::binary);ck(bool(f),"packet output");const uint32_t count=uint32_t(std::min<size_t>(sections.size(),10));f.write(reinterpret_cast<const char*>(&count),4);
    unsigned actual=0,n=0;
    for(auto [coord,ops]:sections){
        if(n>=count)break;auto [x,y,z]=coord;
        std::vector<uint32_t> cpu,native;Generation_Overlay a(x,y,z,cpu),b(x,y,z,native,nullptr,nullptr,true);
        collect_generation_overlay(g,a);collect_generation_overlay(g,b);
        ck(ice(cpu)==ops&&ice(native)==ops,"shared CPU/native placement");
        for(auto w:ops){const uint32_t m=((w>>18u)&8191u)<<18u|Gpu_Native_Flora::scene_tag;ck(std::find(native.begin(),native.end(),m)<std::find(native.begin(),native.end(),w),"scene first");}
        Chunk chunk(x,y,z,g);auto p=g.prepare_chunk_column(x,z,{y});g.generate_prepared_chunk(p,0,chunk);
        std::array<Block_ID,32768> base{};chunk.get_blocks().unpack(base.data());
        std::vector<uint32_t> words(16384),ordered;
        for(size_t i=0;i<words.size();++i)words[i]=uint32_t(base[i*2])|(uint32_t(base[i*2+1])<<16u);
        for(auto w:ops)ordered.push_back((w&0xffff0000u)|uint32_t(B::Snow_Block));ordered.insert(ordered.end(),ops.begin(),ops.end());
        write(f,words);write(f,ordered);
        chunk.finish_generation(false,true);
        for(auto w:ops){ck(chunk.get_block((w>>16u)&31,(w>>26u)&31,(w>>21u)&31)==Packed_Ice::block,"materialized ice");++actual;}
        ++n;
    }
    ck(n==count&&actual>0&&bool(f),"generated GPU fixture");
    World_Generator plains("Classic",31337,Dimension_Id::Single_Biome);plains.set_generation_algorithm(9);plains.set_biome(Biome_Id::Plains);
    for(int i=-2;i<=2;++i){std::vector<uint32_t> ops;Generation_Overlay o(i,3,i,ops);plains.place_ice_spires_in_chunk(o);ck(ops.empty(),"no Plains spires");}
    std::cout<<"PASS roots="<<roots<<" crossing="<<cross<<" negative="<<negative<<" variants="<<variants.size()
             <<" all voxels="<<world.size()<<" actual "<<n<<" sections "<<actual<<" ice voxels\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
