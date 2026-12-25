#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/generation/Gpu_Tree_Overlay_Catalog.h"
#include "world/chunks/Chunk.h"
#include "world/blocks/Ladder_Mount.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <tuple>
#include <vector>
#include <stdexcept>
using B=Block_Types;using V=glm::ivec3;using Coord=std::tuple<int,int,int>;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root(argv[1]);ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    const auto vine=Wall_Vine::block;
    const auto& pack=Tree_Pack::instance();ck(pack.valid(),"tree pack");
    const auto cat=Gpu_Tree_Overlay::catalog_words();ck(!cat.empty(),"GPU tree catalog");
    size_t variants=0,voxels=0;
    for(int v=0;v<36;++v){
        const auto tree=pack.template_at(Tree_Type::Jungle,v);
        std::map<Coord,B> cells;
        for(auto b:tree)cells[{b.x,b.y,b.z}]=b.type;
        auto read=[&](V p)->std::optional<B>{auto i=cells.find({p.x,p.y,p.z});return i==cells.end()?B::Air:i->second;};
        const auto handle=uint32_t(int(Tree_Type::Jungle)*36+v);
        const auto begin=cat[handle*2],end=cat[handle*2+1];
        std::map<Coord,B> gpu;
        for(auto w=begin;w<end;w+=2){
            const int x=int16_t(cat[w]),y=int16_t(cat[w]>>16),z=int16_t(cat[w+1]);
            gpu[{x,y,z}]=B(cat[w+1]>>16);
        }
        ck(gpu==cells,"coordinate and material exact catalog match");
        size_t count=0;
        for(auto b:tree)if(b.type==vine){
            ck(Ladder_Mount::state(V(b.x,b.y,b.z),0,read,vine)==Ladder_Mount::State::Supported,"real template anchor/hanging cell");
            ++count;
        }
        voxels+=count;variants+=count>0;
    }
    ck(variants>=20&&voxels>=70,"natural decoration present in jungle templates");
    std::cout<<"PASS "<<variants<<"/36 jungle templates contain "<<voxels<<" vines, all support and packed GPU catalog IDs equal.\n";
    World_Generator g("Classic",31337,Dimension_Id::Single_Biome);g.set_generation_algorithm(9);g.set_hydrology_revision(2);g.set_biome(Biome_Id::Jungle);
    std::vector<V> target; V camera{};
    for(int z=-4;z<=4&&target.empty();++z)for(int x=-4;x<=4&&target.empty();++x){
        const int sy=g.get_height(x*32+16,z*32+16)/32;
        for(int y=sy;y<=sy+1&&target.empty();++y){
            Chunk c(x,y,z,g);auto prep=g.prepare_chunk_column(x,z,{y});g.generate_prepared_chunk(prep,0,c);c.finish_generation(false,true);
            std::vector<V> local;
            for(int yy=1;yy<31;++yy)for(int zz=1;zz<29;++zz)for(int xx=1;xx<31;++xx){
                if(c.get_block(xx,yy,zz)!=vine)continue;
                ck(c.get_meta(xx,yy,zz)==0,"generated mount");
                const auto read=[&](V q)->std::optional<B>{return c.get_block(q.x,q.y,q.z);};
                if(Ladder_Mount::state({xx,yy,zz},0,read,vine)!=Ladder_Mount::State::Supported)continue;
                const V p=V(x,y,z)*32+V(xx,yy,zz);
                local.push_back(p);
            }
            if(local.size()>=6){target=local;camera=target.front();}
        }
    }
    ck(target.size()>=6,"natural generated world sample");
    World_Settings s;s.name="Natural wall vine test";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension="single_biome";s.biome=biome_name(Biome_Id::Jungle);s.game_mode="spectator";s.has_player_position=true;
    s.player_x=camera.x+.5f;s.player_y=float(camera.y)-1.f;s.player_z=camera.z+6.5f;s.day_time=.25f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    std::ofstream expected(root/"expected.txt");
    for(auto p:target)expected<<p.x<<' '<<p.y<<' '<<p.z<<" vine\n";
    std::cout<<"PASS exact naturally generated "<<target.size()<<" candidate vines; no fixture chunks written.\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
