#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Natural_Lily_Pad.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <algorithm>
#include <set>
#include <tuple>
#include <iostream>
#include <stdexcept>
#include <fstream>
using B=Block_Types;using namespace Natural_Lily_Pad;
static void ck(bool v,const char* why){if(!v)throw std::runtime_error(why);}
static int fd(int n,int d){return (n>=0?n:n-d+1)/d;}
static void write(std::ofstream& out,const std::vector<uint32_t>& v){
    const uint32_t n=uint32_t(v.size());out.write(reinterpret_cast<const char*>(&n),4);out.write(reinterpret_cast<const char*>(v.data()),v.size()*4);
}
static std::vector<uint32_t> direct(World_Generator& g,int x,int y,int z){
    std::vector<uint32_t> ops;Generation_Overlay o(x,y,z,ops);g.place_lily_pads_in_chunk(o);return ops;
}
static unsigned check_ops(World_Generator& g,int x,int y,int z,const std::vector<uint32_t>& ops){
    ck(ops.size()%2==0,"block plus exact source metadata");
    std::set<std::tuple<int,int,int>> unique;
    for(size_t i=0;i<ops.size();i+=2){
        const uint32_t w=ops[i],m=ops[i+1];
        ck(!(w&0x80000000u)&&B(uint16_t(w))==Lily_Pad::block&&m==((w&0xffff0000u)|0x80000000u),"leaf and meta zero");
        const int px=x*32+int((w>>16)&31),py=y*32+int((w>>26)&31),pz=z*32+int((w>>21)&31);
        ck(unique.emplace(px,py,pz).second,"no repeated cell");
        ck(g.get_block(px,py,pz)==B::Water&&g.get_block(px,py+1,pz)==B::Air,"real exposed source");
        const auto s=anchor(fd(px,spacing),fd(pz,spacing),31337);ck(s.has_value(),"stable site");
        std::array<glm::ivec2,3> candidates{};auto n=points(*s,candidates);
        ck(std::find(candidates.begin(),candidates.begin()+n,glm::ivec2(px,pz))!=candidates.begin()+n,"stable location");
    }
    return unsigned(unique.size());
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets/output");
    World_Generator forced("Classic",31337,Dimension_Id::Single_Biome);forced.set_generation_algorithm(9);forced.set_hydrology_revision(2);forced.set_biome(Biome_Id::Swamp);
    std::ofstream f(argv[1],std::ios::binary);ck(bool(f),"packet");const uint32_t count=10,forcedCount=6;f.write(reinterpret_cast<const char*>(&count),4);
    unsigned plants=0,sections=0,negative=0,materialized=0,emitted=0,clusters=0;
    for(int z=-8;z<=8;++z)for(int x=-8;x<=8;++x)for(int y=1;y<=2;++y){
        auto ops=direct(forced,x,y,z);if(ops.empty())continue;
        const auto n=check_ops(forced,x,y,z,ops);plants+=n;++sections;negative+=x<0||z<0;clusters+=n>1;
        if(emitted>=forcedCount)continue;
        std::vector<uint32_t> cpu,native;Generation_Overlay a(x,y,z,cpu),b(x,y,z,native,nullptr,nullptr,true);
        collect_generation_overlay(forced,a);collect_generation_overlay(forced,b);
        ck(std::search(cpu.begin(),cpu.end(),ops.begin(),ops.end())!=cpu.end()&&
           std::search(native.begin(),native.end(),ops.begin(),ops.end())!=native.end(),"same ordered CPU/native placement");
        Chunk chunk(x,y,z,forced);auto p=forced.prepare_chunk_column(x,z,{y});forced.generate_prepared_chunk(p,0,chunk);
        std::array<Block_ID,32768> base{};chunk.get_blocks().unpack(base.data());
        std::vector<uint32_t> words(16384);
        for(size_t i=0;i<words.size();++i)words[i]=uint32_t(base[i*2])|(uint32_t(base[i*2+1])<<16u);
        for(size_t i=0;i<ops.size();i+=2)ck(base[(ops[i]>>16)&32767u]==uint16_t(B::Water),"same real prepared water");
        write(f,words);write(f,ops);chunk.finish_generation(false,true);
        for(size_t i=0;i<ops.size();i+=2){const auto w=ops[i];const int lx=(w>>16)&31,ly=(w>>26)&31,lz=(w>>21)&31;
            if(chunk.get_block(lx,ly,lz)==Lily_Pad::block){ck(chunk.get_meta(lx,ly,lz)==0,"materialized source");++materialized;}}
        ++emitted;
    }
    ck(plants>20&&sections>10&&negative&&clusters&&emitted==forcedCount&&materialized>0,"representative actual swamp");
    std::cout<<"forced swamp plants "<<plants<<" sections "<<sections<<" negative sections "<<negative<<" clustered "<<clusters<<" materialized "<<materialized<<'\n';
    World_Generator natural("Classic",31337,Dimension_Id::Overworld);natural.set_generation_algorithm(9);natural.set_hydrology_revision(2);
    const auto wetland=[](Biome_Id b){return b==Biome_Id::Swamp||b==Biome_Id::Mangrove_Swamp;};
    std::set<std::tuple<int,int,int>> seen;unsigned actualSites=0,actualPlants=0,naturalMaterialized=0;
    for(int z=-128;z<=128&&actualSites<5;z+=4)for(int x=-128;x<=128&&actualSites<5;x+=4){
        if(!wetland(natural.surface_biome_id(x*32+16,z*32+16)))continue;
        for(int dz=-3;dz<=3&&actualSites<5;++dz)for(int dx=-3;dx<=3&&actualSites<5;++dx)for(int y=1;y<=2&&actualSites<5;++y){
            const int px=x+dx,pz=z+dz;if(!seen.emplace(px,y,pz).second)continue;
            auto ops=direct(natural,px,y,pz);if(ops.empty())continue;
            const auto n=check_ops(natural,px,y,pz,ops);actualPlants+=n;++actualSites;
            std::vector<uint32_t> cpu,native;Generation_Overlay a(px,y,pz,cpu),b(px,y,pz,native,nullptr,nullptr,true);
            collect_generation_overlay(natural,a);collect_generation_overlay(natural,b);
            ck(std::search(cpu.begin(),cpu.end(),ops.begin(),ops.end())!=cpu.end()&&
               std::search(native.begin(),native.end(),ops.begin(),ops.end())!=native.end(),"real Overworld CPU/native ordered commands");
            Chunk chunk(px,y,pz,natural);auto prepare=natural.prepare_chunk_column(px,pz,{y});natural.generate_prepared_chunk(prepare,0,chunk);
            std::array<Block_ID,32768> base{};chunk.get_blocks().unpack(base.data());
            std::vector<uint32_t> words(16384);
            for(size_t k=0;k<words.size();++k)words[k]=uint32_t(base[k*2])|(uint32_t(base[k*2+1])<<16u);
            for(size_t k=0;k<ops.size();k+=2)ck(base[(ops[k]>>16)&32767u]==uint16_t(B::Water),"real prepared source");
            if(emitted<count){write(f,words);write(f,ops);++emitted;}
            chunk.finish_generation(false,true);unsigned here=0;
            for(size_t k=0;k<ops.size();k+=2){const auto w=ops[k];const int lx=(w>>16)&31,ly=(w>>26)&31,lz=(w>>21)&31;
                if(chunk.get_block(lx,ly,lz)==Lily_Pad::block){ck(chunk.get_meta(lx,ly,lz)==0,"real exact metadata");++here;}}
            naturalMaterialized+=here;
            std::cout<<"natural section "<<px<<' '<<y<<' '<<pz<<" plants "<<n<<" materialized "<<here<<'\n';
        }
    }
    ck(actualSites>0&&naturalMaterialized>0&&emitted==count,"materialized real wetland and mixed GPU packet");
    World_Generator plains("Classic",31337,Dimension_Id::Single_Biome);plains.set_generation_algorithm(9);plains.set_biome(Biome_Id::Plains);
    for(int i=-4;i<=4;++i)for(int y=0;y<4;++y)ck(direct(plains,i,y,i).empty(),"single biome Plains no pads");
    ck(bool(f),"packet file");
    std::cout<<"PASS natural sites "<<actualSites<<" natural plants "<<actualPlants<<" natural materialized "<<naturalMaterialized<<" forced "<<plants<<" GPU cases "<<emitted<<'\n';return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
