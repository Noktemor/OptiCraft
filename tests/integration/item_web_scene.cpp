#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "entities/items/Dropped_Item.h"
#include "physics/Web_Contact.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];
    if(argc==3){
        std::ifstream d(root/"dropped_items_superflat.txt");Dropped_Item_Manager drops;ck(bool(d)&&drops.load(d),"durable drops");
        unsigned count=0;
        for(const auto& item:drops.get_items()){
            if(item.stack.custom_name=="Web drop"){ck(item.stack.count==3&&item.position.y>10.f&&item.position.y<21.f,"web drop remains aloft");++count;}
            if(item.stack.custom_name=="Dry drop"){ck(item.stack.count==2&&item.position.y>=6.99f&&item.position.y<7.1f,"dry drop landed");++count;}
            std::cout<<item.stack.custom_name<<" y="<<item.position.y<<" count="<<item.stack.count<<'\n';
        }
        ck(count==2,"both unique item stacks persisted");
        return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Item webs";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.has_player_position=true;s.player_x=16.5f;s.player_y=7.f;s.player_z=17.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    for(int y=7;y<=20;++y)c.set(12,y,8,Web_Contact::block);
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    Dropped_Item_Manager d;Item_Stack web{B::Dirt,3},dry{B::Stone,2};web.custom_name="Web drop";dry.custom_name="Dry drop";
    d.spawn(web,{12.5f,22.f,8.5f},{0,-12,0},0);d.spawn(dry,{20.5f,22.f,8.5f},{0,-12,0},0);
    std::ofstream out(root/"dropped_items_superflat.txt");d.save(out);ck(bool(out),"item save");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
