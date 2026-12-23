#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Sandstone_Set.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/Generation_Overlay.h"
#include "world/generation/Gpu_Owned_Worldgen_Input.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <algorithm>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <iostream>
#include <optional>
#include <random>
#include <set>
#include <thread>
#include <tuple>

using B=Block_Types;using V=glm::ivec3;
constexpr B dune=Sandstone_Set::types[0],red=Sandstone_Set::types[5];
constexpr V up{0,1,0};
constexpr int chunk_size=32;
int section(int v){return v>=0?v/chunk_size:(v+1)/chunk_size-1;}
V chunk(V p){return {section(p.x),section(p.y),section(p.z)};}
struct Sample {V c,p;B rock;std::vector<uint32_t> words;};
std::vector<uint32_t> commands(const World_Generator& g,V c){
    std::vector<uint32_t> out;
    Generation_Overlay target(c.x,c.y,c.z,out);
    g.place_sandstone_beds_in_chunk(target);
    return out;
}
V location(V c,uint32_t w){
    return c*chunk_size+V{int((w>>16u)&31u),int((w>>26u)&31u),int((w>>21u)&31u)};
}
std::optional<Sample> check(const World_Generator& g,V c,B rock){
    auto out=commands(g,c);
    if(out.size()<6) return {};
    assert(out==commands(g,c));
    const auto original=rock==dune?B::Sand:B::Red_Sand;
    std::set<uint32_t> cells;
    for(auto w:out){
        assert(!(w&0x80000000u)&&cells.insert(w>>16u).second);
        const auto p=location(c,w);
        const auto h=g.get_height(p.x,p.z);
        const auto biome=g.surface_biome_id(p.x,p.z);
        const auto type=B(w&65535u);
        const auto sand=type==dune?B::Sand:B::Red_Sand;
        assert(type==dune||type==red);
        assert(h>=65&&(h-p.y==2||h-p.y==3));
        assert(type==red ? biome==Biome_Id::Badlands :
               biome==Biome_Id::Desert||biome==Biome_Id::Cold_Desert);
        assert(g.get_block(p.x,p.y,p.z)==sand);
        assert(g.get_block(p.x,h-1,p.z)==sand&&g.get_block(p.x,h,p.z)==sand&&g.get_block(p.x,h+1,p.z)==B::Air);
    }
    for(auto w:out)if(B(w&65535u)==rock){
        const auto p=location(c,w);
        assert(g.get_block(p.x,p.y,p.z)==original);
        return Sample{c,p,rock,std::move(out)};
    }
    return {};
}
std::optional<Sample> around(const World_Generator& g,int x,int z,B b){
    const auto c=chunk({x,g.get_height(x,z)-2,z});
    for(int dy:{0,1,-1}) if(auto sample=check(g,c+V{0,dy,0},b))return sample;
    return {};
}
Sample find(const World_Generator& g,B b,bool forced=false){
    std::mt19937 rand(221311);
    std::uniform_int_distribution<int> loc(-22000,22000);
    for(int i=0;i<22000;++i){
        const int x=loc(rand),z=loc(rand);
        if(!forced){
            const auto biome=g.surface_biome_id(x,z);
            if(b==dune ? biome!=Biome_Id::Desert&&biome!=Biome_Id::Cold_Desert : biome!=Biome_Id::Badlands)continue;
        }
        if(auto s=around(g,x,z,b)) return *s;
    }
    assert(false&&"Missing real sand lens");
    std::abort();
}
void load(Chunk_Manager& w,V p){
    const auto c=chunk(p);
    const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(35);
    while(!w.is_chunk_loaded(c.x,c.y,c.z)&&std::chrono::steady_clock::now()<until){
        w.update_player_position(p.x+.5f,p.y+.5f,p.z+.5f);
        std::this_thread::sleep_for(std::chrono::milliseconds(6));
    }
    assert(w.is_chunk_loaded(c.x,c.y,c.z));
}
B at(Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);}
int main(int argc,char**argv){
    assert(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0);
    constexpr uint32_t seed=31337;
    auto g=std::make_shared<World_Generator>("Classic",seed,Dimension_Id::Overworld);
    g->set_generation_algorithm(6);g->set_classic_landmarks(true);
    const auto light=find(*g,dune),dark=find(*g,red);
    for(const auto* s:{&light,&dark}){
        const auto p=s->p;
        std::cout<<"PASS natural biome "<<biome_name(g->surface_biome_id(p.x,p.z))<<" at "<<p.x<<','<<p.y<<','<<p.z
                 <<", checked "<<s->words.size()<<" dry sand replacement commands"<<std::endl;
        for(auto d:{Dimension_Id::Nether,Dimension_Id::End,Dimension_Id::Superflat}){
            World_Generator other("Classic",seed,d);
            assert(commands(other,s->c).empty());
        }
    }

    World_Generator fixed("Classic",seed,Dimension_Id::Single_Biome);
    fixed.set_generation_algorithm(4);fixed.set_biome(Biome_Id::Desert);
    const auto native=find(fixed,dune,true);
    const auto c=native.c;
    std::vector<Gpu_Owned_Worldgen_Input> request;
    assert(fixed.prepare_owned_gpu_column(c.x,c.z,{c.y},request));
    assert(request.size()==1&&request[0].identity().world==&fixed);
    std::set<uint32_t> packet(request[0].overlay().packet.commands.begin(),request[0].overlay().packet.commands.end());
    for(auto w:native.words)assert(packet.contains(w));
    std::cout<<"PASS certified native GPU input contains every sandstone placement"<<std::endl;

    // One old-format stored base chunk with the same seed contains original
    // sand and a player marker; an ungenerated coordinate gets natural stone.
    const auto root=std::filesystem::path(argv[1]);std::filesystem::create_directories(root);
    const World_File file(root/"world.json");World_Settings st;st.seed=seed;st.generation_algorithm=6;st.classic_landmarks=true;
    assert(file.save(st));
    auto p=light.p;
    {
        Chunk_Block_Grid legacy;
        const auto c=dark.c;
        g->generate_chunk(legacy,c.x,c.y,c.z);
        const auto local=dark.p-c*chunk_size;
        legacy.set(local.x,local.y,local.z,B::Nether_Bricks);
        assert(file.save_chunk(c.x,c.y,c.z,g->get_storage_key(),legacy));
        assert(file.flush_chunks(g->get_storage_key()));
    }
    for(bool reopen:{false,true}){
        Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(file,g->get_storage_key());w.set_vertical_radius(1);
        load(w,dark.p);
        assert(at(w,dark.p)==B::Nether_Bricks);
        for(auto cmd:dark.words){
            const auto q=location(dark.c,cmd);
            assert(at(w,q)==(q==dark.p?B::Nether_Bricks:g->get_block(q.x,q.y,q.z)));
        }
        load(w,p);
        if(!reopen){
            if(at(w,p)!=dune){
                for(auto cmd:light.words){
                    const auto pick=location(light.c,cmd);
                    if(at(w,pick)==dune){p=pick;break;}
                }
            }
            assert(at(w,p)==dune);
            Dropped_Item_Manager drops;std::function<void()> loot;
            assert(drops.prepare_player_drops(p,dune,true,0,{},loot));
            assert(w.set_block_world(p.x,p.y,p.z,B::Air));loot();
            assert(drops.get_items().size()==1&&drops.get_items()[0].stack.type==dune);
            assert(w.save_all());
        }else assert(at(w,p)==B::Air);
    }
    std::cout<<"PASS old stored sand/marker preserved; fresh deposit mined and did not regenerate"<<std::endl;
    const auto fresh=root/"fresh-badlands";std::filesystem::create_directories(fresh);
    const World_File fresh_file(fresh/"world.json");assert(fresh_file.save(st));
    Chunk_Manager uncontaminated(1,false);
    uncontaminated.set_world_generator(g);
    uncontaminated.set_world_storage(fresh_file,g->get_storage_key());
    uncontaminated.set_vertical_radius(1);
    load(uncontaminated,dark.p);
    unsigned count=0;
    for(auto cmd:dark.words)if(B(cmd&65535u)==red && at(uncontaminated,location(dark.c,cmd))==red)++count;
    assert(count>=6);
    std::cout<<"PASS fresh badlands contains "<<count<<" red sandstone voxels in sample section"<<std::endl;
}
