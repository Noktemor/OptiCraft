#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Overworld_Fossil.h"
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
using B=Block_Types;using Key=std::tuple<int,int,int>;using namespace Overworld_Fossil;
static void ck(bool v,const char* why){if(!v)throw std::runtime_error(why);}
static int fd(int n){return (n>=0?n:n-31)/32;}
static Key key(glm::ivec3 p){return {p.x,p.y,p.z};}
static Key section(glm::ivec3 p){return {fd(p.x),fd(p.y),fd(p.z)};}
static void write(std::ofstream& out,const std::vector<uint32_t>& v){
    const uint32_t n=uint32_t(v.size());out.write(reinterpret_cast<const char*>(&n),4);
    out.write(reinterpret_cast<const char*>(v.data()),v.size()*4);
}
static std::vector<uint32_t> direct(World_Generator& g,Key k){
    auto[x,y,z]=k;std::vector<uint32_t> ops;Generation_Overlay a(x,y,z,ops);g.place_overworld_fossils_in_chunk(a);return ops;
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets/output");
    for(unsigned v=0;v<8;++v){const auto cells=shape({{0,32,0},uint8_t(v),123});std::set<Key> unique;
        for(auto c:cells){ck(unique.insert(key(c.pos)).second,"unique geometry coordinates");ck(c.pos.y>=32&&c.pos.y<32+height&&std::abs(c.pos.x)<=reach&&std::abs(c.pos.z)<=reach,"shape bounds");}
        ck(cells.size()>20,"fossil shape nontrivial");
    }
    constexpr uint32_t count=10;std::ofstream f(argv[1],std::ios::binary);ck(bool(f),"packet");f.write(reinterpret_cast<const char*>(&count),4);
    unsigned emittedSections=0,roots=0,cross=0,negative=0,coal=0,bones=0,materialized=0;std::set<int> variants;
    for(const auto biome:{Biome_Id::Desert,Biome_Id::Swamp}){
        World_Generator g("Classic",31337,Dimension_Id::Single_Biome);g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(biome);
        unsigned biomeRoots=0;
        std::map<Key,std::vector<uint32_t>> sections;
        std::map<Key,std::pair<B,uint8_t>> world;
        std::vector<Site> candidates;
        for(int gz=-5;gz<=5;++gz)for(int gx=-5;gx<=5;++gx)if(auto a=anchor(gx,gz,31337)){
            candidates.push_back(*a);
            auto r=a->root;
            for(int z=fd(r.z-reach);z<=fd(r.z+reach);++z)for(int x=fd(r.x-reach);x<=fd(r.x+reach);++x)
                for(int y=fd(r.y);y<=fd(r.y+height-1);++y){
                    Key k{x,y,z};if(!sections.contains(k))sections.emplace(k,direct(g,k));
                }
        }
        for(auto& [k,ops]:sections){
            const auto [x,y,z]=k;ck(ops.size()%2==0,"paired block/axis");
            for(size_t i=0;i<ops.size();i+=2){const uint32_t w=ops[i],m=ops[i+1];const B b=B(uint16_t(w));
                ck(!(w&0x80000000u)&&(b==Bone_Block::block||b==B::Coal_Ore)&&
                   (m&0xffff0000u)==((w&0xffff0000u)|0x80000000u),"ordered word pair");
                const glm::ivec3 p{x*32+int((w>>16)&31),y*32+int((w>>26)&31),z*32+int((w>>21)&31)};
                ck(world.emplace(key(p),std::pair{b,uint8_t(m)}).second,"one exact materialized coordinate");
            }
            if(emittedSections>=count||ops.empty())continue;
            std::vector<uint32_t> cpu,native;Generation_Overlay a(x,y,z,cpu),b(x,y,z,native,nullptr,nullptr,true);
            collect_generation_overlay(g,a);collect_generation_overlay(g,b);
            ck(std::search(cpu.begin(),cpu.end(),ops.begin(),ops.end())!=cpu.end()&&
               std::search(native.begin(),native.end(),ops.begin(),ops.end())!=native.end(),"same actual CPU/native fossil commands");
            Chunk chunk(x,y,z,g);auto p=g.prepare_chunk_column(x,z,{y});g.generate_prepared_chunk(p,0,chunk);
            std::array<Block_ID,32768> base{};chunk.get_blocks().unpack(base.data());
            std::vector<uint32_t> words(16384);
            for(size_t i=0;i<words.size();++i)words[i]=uint32_t(base[i*2])|(uint32_t(base[i*2+1])<<16u);
            write(f,words);write(f,ops);
            chunk.finish_generation(false,true);
            for(size_t i=0;i<ops.size();i+=2){const uint32_t w=ops[i],m=ops[i+1];
                int lx=(w>>16)&31,ly=(w>>26)&31,lz=(w>>21)&31;
                if(chunk.get_block(lx,ly,lz)==B(uint16_t(w))){
                    ck(chunk.get_meta(lx,ly,lz)==uint8_t(m),"actual materialized axis");++materialized;
                } // later independent structures have explicit priority
            }
            ++emittedSections;
        }
        size_t matched=0;
        for(auto& a:candidates){auto cells=shape(a);unsigned found=0;bool wraps=false;
            for(auto c:cells){auto it=world.find(key(c.pos));if(it==world.end())continue;
                ck(it->second==std::pair{c.type,c.meta},"exact shape, material and axis");
                const B before=g.get_block(c.pos.x,c.pos.y,c.pos.z);
                ck(host(before)||(before==B::Air&&c.type==Bone_Block::block),"immutable host");
                ck(g.get_height(c.pos.x,c.pos.z)>=c.pos.y+10,"buried");
                ++found;wraps|=section(c.pos)!=section(a.root);
            }
            if(found){ck(found==cells.size(),"all-or-none shape across section borders");matched+=found;++roots;++biomeRoots;cross+=wraps;negative+=a.root.x<0||a.root.z<0;variants.insert(a.variant);
                for(auto c:cells){bones+=c.type==Bone_Block::block;coal+=c.type==B::Coal_Ore;}
            }
        }
        ck(matched==world.size()&&biomeRoots>1,"complete biome deposit coverage");
        std::cout<<"biome "<<int(biome)<<" roots "<<biomeRoots<<" voxels "<<matched<<'\n';
    }
    ck(roots>4&&cross&&negative&&variants.size()>3&&bones>coal&&coal&&emittedSections==count&&materialized>0,"diverse materialized fossils");
    // Real natural biome, not a forced-biome artifact.
    World_Generator natural("Classic",31337,Dimension_Id::Overworld);natural.set_generation_algorithm(9);natural.set_hydrology_revision(2);
    unsigned naturalRoots=0;
    for(int gz=-20;gz<=20&&naturalRoots<3;++gz)for(int gx=-20;gx<=20&&naturalRoots<3;++gx)if(auto a=anchor(gx,gz,31337)){
        const auto r=a->root;const auto biome=natural.biome_id(r.x,natural.get_height(r.x,r.z),r.z);
        if(biome!=Biome_Id::Desert&&biome!=Biome_Id::Swamp)continue;
        std::set<Key> checks;for(auto c:shape(*a))checks.insert(section(c.pos));
        size_t found=0;for(auto k:checks){auto ops=direct(natural,k);found+=ops.size()/2;}
        if(found>=shape(*a).size()){++naturalRoots;std::cout<<"natural "<<r.x<<' '<<r.y<<' '<<r.z<<" biome "<<int(biome)<<" cells "<<found<<'\n';}
    }
    ck(naturalRoots>0,"real Overworld fossils");
    World_Generator plains("Classic",31337,Dimension_Id::Single_Biome);plains.set_generation_algorithm(9);plains.set_biome(Biome_Id::Plains);
    for(int i=-4;i<=4;++i)ck(direct(plains,{i,1,i}).empty(),"no Plains fossils");
    ck(bool(f),"packet output");
    std::cout<<"PASS roots "<<roots<<" crossings "<<cross<<" negatives "<<negative<<" variants "<<variants.size()<<" bones "<<bones<<" coal "<<coal<<" actual cells "<<materialized<<" GPU sections "<<count<<" natural sites "<<naturalRoots<<'\n';
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
