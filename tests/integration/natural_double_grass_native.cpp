#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Natural_Double_Flower.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <array>
#include <algorithm>
#include <set>
#include <tuple>
#include <iostream>
#include <stdexcept>
#include <fstream>
using B=Block_Types;
using V=glm::ivec3;
using namespace Natural_Double_Flower;
static void ck(bool v,const char* why){if(!v)throw std::runtime_error(why);}
static int fd(int n,int d){return (n>=0?n:n-d+1)/d;}
static void write(std::ofstream& f,const std::vector<uint32_t>& v){uint32_t n=v.size();f.write(reinterpret_cast<char*>(&n),4);f.write(reinterpret_cast<const char*>(v.data()),n*4);}
static std::vector<uint32_t> direct(World_Generator& g,int x,int y,int z){std::vector<uint32_t> ops;Generation_Overlay o(x,y,z,ops);g.place_double_grass_in_chunk(o);return ops;}
static V cell(V chunk,uint32_t w){return chunk*32+V((w>>16)&31,(w>>26)&31,(w>>21)&31);}
static uint32_t encode(V chunk,V p,B b){auto l=p-chunk*32;return uint32_t(b)|(uint32_t(l.x)<<16)|(uint32_t(l.z)<<21)|(uint32_t(l.y)<<26);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets and packet");
    std::ofstream f(argv[1],std::ios::binary);const uint32_t cases=20;f.write(reinterpret_cast<const char*>(&cases),4);
    size_t emitted=0,total=0,materialized=0,expectedMaterialized=0,seam=0,seamMaterialized=0,negative=0,clustered=0;std::set<B> speciesSeen;
    auto inspect=[&](World_Generator& g,V c,bool emit){
        auto ops=direct(g,c.x,c.y,c.z);if(ops.empty())return false;
        std::set<std::tuple<int,int,int>> unique;
        for(uint32_t w:ops){
            const B type=B(uint16_t(w));const auto p=cell(c,w),base=Double_Flower::base(p,type),mate=Double_Flower::companion(p,type);
            ck(!(w>>31)&&Double_Flower::grass_part(type)&&unique.emplace(p.x,p.y,p.z).second,"unique actual flower cell");
            ck(Double_Flower::soil(g.get_block(base.x,base.y-1,base.z))&&g.get_block(base.x,base.y,base.z)==B::Air&&g.get_block(base.x,base.y+1,base.z)==B::Air,"exact unoccupied terrain and soil");
            const auto site=grass_anchor(fd(p.x,spacing),fd(p.z,spacing),31337);ck(site.has_value(),"stable grid");
            std::array<glm::ivec2,6> positions{};auto n=points(*site,positions);
            ck(std::find(positions.begin(),positions.begin()+n,glm::ivec2(p.x,p.z))!=positions.begin()+n,"stable grass patch point");
            if(const auto flower=anchor(fd(p.x,spacing),fd(p.z,spacing),31337)){
                std::array<glm::ivec2,6> reserved{};const auto nr=points(*flower,reserved);
                ck(std::find(reserved.begin(),reserved.begin()+nr,glm::ivec2(p.x,p.z))==reserved.begin()+nr,"never overlaps flower site");
            }
            V mc(fd(mate.x,32),fd(mate.y,32),fd(mate.z,32));auto other=mc==c?ops:direct(g,mc.x,mc.y,mc.z);
            ck(std::find(other.begin(),other.end(),encode(mc,mate,Double_Flower::other(type)))!=other.end(),"exact full pair across section");
            if(mc!=c){
                ++seam;
                if(Double_Flower::lower(type)&&seamMaterialized<6){
                    auto material=[&](V ch,V p0){
                        Chunk part(ch.x,ch.y,ch.z,g);auto prep=g.prepare_chunk_column(ch.x,ch.z,{ch.y});
                        g.generate_prepared_chunk(prep,0,part);part.finish_generation(false,true);
                        auto l=p0-ch*32;return part.get_block(l.x,l.y,l.z);
                    };
                    ck(material(c,p)==type&&material(mc,mate)==Double_Flower::other(type),"full generated pair through vertical seam");
                    ++seamMaterialized;
                }
            }
            speciesSeen.insert(Double_Flower::item(type));
        }
        total+=ops.size();negative+=c.x<0||c.z<0;clustered+=ops.size()>=4;
        if(!emit||emitted>=cases)return true;
        std::vector<uint32_t> cpu,native;Generation_Overlay a(c.x,c.y,c.z,cpu),b(c.x,c.y,c.z,native,nullptr,nullptr,true);
        collect_generation_overlay(g,a);collect_generation_overlay(g,b);
        ck(std::search(cpu.begin(),cpu.end(),ops.begin(),ops.end())!=cpu.end()&&std::search(native.begin(),native.end(),ops.begin(),ops.end())!=native.end(),"same ordered CPU/native packet");
        Chunk chunk(c.x,c.y,c.z,g);auto prep=g.prepare_chunk_column(c.x,c.z,{c.y});g.generate_prepared_chunk(prep,0,chunk);
        std::array<Block_ID,32768> base{};chunk.get_blocks().unpack(base.data());std::vector<uint32_t> words(16384);
        for(size_t i=0;i<words.size();++i)words[i]=uint32_t(base[2*i])|(uint32_t(base[2*i+1])<<16u);
        for(auto w:ops)ck(base[(w>>16)&32767u]==0,"exact prepared empty space");
        std::vector<uint32_t> combined;Generation_Overlay flowers(c.x,c.y,c.z,combined);
        g.place_double_flowers_in_chunk(flowers);
        for(auto w:combined)ck(base[(w>>16)&32767u]==0,"exact flower base");
        const auto countFlowers=combined.size();
        combined.insert(combined.end(),ops.begin(),ops.end());
        ck(std::search(cpu.begin(),cpu.end(),combined.begin(),combined.end())!=cpu.end()&&std::search(native.begin(),native.end(),combined.begin(),combined.end())!=native.end(),"ordered flower then grass in both overlay paths");
        write(f,words);write(f,combined);chunk.finish_generation(false,true);
        for(size_t i=0;i<countFlowers;++i){auto w=combined[i];auto p=cell({0,0,0},w);ck(chunk.get_block(p.x,p.y,p.z)==B(uint16_t(w)),"pre-existing flower remains");}
        expectedMaterialized+=ops.size();
        for(auto w:ops){auto p=cell({0,0,0},w);if(chunk.get_block(p.x,p.y,p.z)==B(uint16_t(w)))++materialized;
            else std::cout<<"overwritten planned cell "<<c.x*32+p.x<<' '<<c.y*32+p.y<<' '<<c.z*32+p.z<<" expected "<<uint16_t(w)<<" got "<<unsigned(chunk.get_block(p.x,p.y,p.z))<<std::endl;}
        ++emitted;return true;
    };
    for(auto biome:{Biome_Id::Plains,Biome_Id::Savanna,Biome_Id::Taiga,Biome_Id::Jungle,Biome_Id::Forest}){
        World_Generator g("Classic",31337,Dimension_Id::Single_Biome);g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(biome);
        unsigned sections=0,selected=0;
        for(int z=-4;z<=4;++z)for(int x=-4;x<=4;++x)for(int y=1;y<=5;++y)
            if(inspect(g,{x,y,z},selected<3)){++sections;if(selected<3)++selected;}
        ck(sections>0&&selected==3,"forced biome grass or fern");std::cout<<"forced biome "<<int(biome)<<" positive sections "<<sections<<std::endl;
    }
    // Previously this precise Jungle candidate put a fern upper over a cocoa pod.
    // Keep both plants independently deterministic, not a fix by runtime removal.
    {
        World_Generator g("Classic",31337,Dimension_Id::Single_Biome);g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(Biome_Id::Jungle);
        const V c(-3,4,-4),p(-70,144,-123);
        const auto ops=direct(g,c.x,c.y,c.z);
        ck(std::none_of(ops.begin(),ops.end(),[&](uint32_t w){return cell(c,w)==p||cell(c,w)==p-V(0,1,0);}),"cocoa trunk clearance prevents both fern halves");
        Chunk part(c.x,c.y,c.z,g);auto prep=g.prepare_chunk_column(c.x,c.z,{c.y});g.generate_prepared_chunk(prep,0,part);part.finish_generation(false,true);
        auto l=p-c*32;ck(part.get_block(l.x,l.y,l.z)==B(1081),"original cocoa remains");
    }
    World_Generator actual("Classic",31337,Dimension_Id::Overworld);actual.set_generation_algorithm(9);actual.set_hydrology_revision(2);
    for(int z=-16;z<=16&&emitted<cases;++z)for(int x=-16;x<=16&&emitted<cases;++x)for(int y=1;y<=5&&emitted<cases;++y)inspect(actual,{x,y,z},true);
    // A 9x9 region need not contain altitude 30 mod 32 after clearance.
    // Find deterministic real terrain at a vertical section seam, without
    // manufacturing either half or changing the source coordinates.
    if(!seamMaterialized){
        World_Generator g("Classic",31337,Dimension_Id::Single_Biome);g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(Biome_Id::Plains);
        for(int gz=-80;gz<=80&&!seamMaterialized;++gz)for(int gx=-80;gx<=80&&!seamMaterialized;++gx){
            const auto site=grass_anchor(gx,gz,31337);if(!site)continue;
            std::array<glm::ivec2,6> pts{};const auto n=points(*site,pts);
            for(unsigned j=0;j<n&&!seamMaterialized;++j){
                const int h=g.get_height(pts[j].x,pts[j].y);
                if(h<32||(h&31)!=30)continue;
                inspect(g,{fd(pts[j].x,32),fd(h+1,32),fd(pts[j].y,32)},false);
            }
        }
    }
    std::cout<<"coverage cases "<<emitted<<"/"<<cases<<" species "<<speciesSeen.size()<<" negative "<<negative<<" clustered "<<clustered
             <<" materialized "<<materialized<<"/"<<expectedMaterialized<<" seam "<<seam<<" exact seam "<<seamMaterialized<<std::endl;
    ck(emitted==cases&&speciesSeen.size()==2&&negative&&clustered&&materialized>=12&&materialized==expectedMaterialized&&seam&&seamMaterialized,"species, overlap, seam, natural materialization");
    std::cout<<"PASS planned grass cells "<<total<<" mixed GPU cases "<<emitted<<" materialized "<<materialized<<"/"<<expectedMaterialized<<" seams "<<seam<<" full seam pairs "<<seamMaterialized<<" clustered sections "<<clustered<<" negative "<<negative<<std::endl;
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
