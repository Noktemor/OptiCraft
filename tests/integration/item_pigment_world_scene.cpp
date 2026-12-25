#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "world/decoration/Armor_Stands.h"
#include "world/decoration/Item_Frames.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static constexpr uint32_t colors[]={0x01dc2727u,0x01265cecu};
static Item_Stack gear(unsigned color,unsigned part){
    Item_Stack item{B(unsigned(B::Leather_Helmet)+part),1,2};
    item.leather_color=colors[color];item.custom_name=color?"Blue display":"Red display";
    item.enchant_protection=1;item.anvil_work=1;
    return item;
}
static bool eq(const Item_Stack& a,const Item_Stack& b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"atlas");
    const auto root=std::filesystem::path(argv[1]);const bool verify=argc==3;
    const auto standsPath=root/"armor_stands_superflat.txt",framesPath=root/"item_frames_superflat.txt",dropsPath=root/"dropped_items_superflat.txt";
    Armor_Stands stands;Item_Frames frames;Dropped_Item_Manager drops;
    if(verify){
        ck(std::string(argv[2])=="--verify"&&stands.open(standsPath)&&frames.open(framesPath),"persistent displays");
        ck(stands.stands().size()==2&&frames.frames().size()==2,"two of each");
        for(unsigned i=0;i<2;++i){
            for(unsigned j=0;j<4;++j)ck(eq(stands.stands()[i].gear[j],gear(i,j)),"all eight exact stand slots");
            ck(eq(frames.frames()[i].item,gear(i,i)),"both frame items preserve all fields");
        }
        std::ifstream input(dropsPath);ck(bool(input)&&drops.load(input),"persistent drops");
        bool found[2]{};
        for(const auto& d:drops.get_items())for(unsigned i=0;i<2;++i)if(eq(d.stack,gear(i,i)))found[i]=true;
        ck(found[0]&&found[1],"both exact dropped items");
        std::cout<<"PASS exact RGB, damage, enchantment, name and prior work on stand, frame and drops.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh directory");
    World_Settings s;s.name="Pigment gallery";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";
    s.has_player_position=true;s.player_x=7.5f;s.player_y=7.f;s.player_z=12.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    const auto key=g.get_storage_key();Chunk_Block_Grid c;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z){for(int y=0;y<6;++y)c.set(x,y,z,B::Dirt);c.set(x,6,z,B::Stone);}
    for(int x=13;x<=17;++x)for(int y=7;y<=8;++y)c.set(x,y,7,B::Stone);
    ck(file.save_chunk(0,0,0,key,c)&&file.flush_chunks(key),"section");
    ck(stands.open(standsPath)&&frames.open(framesPath),"new stores");
    for(unsigned i=0;i<2;++i){
        ck(stands.place({6+int(i)*2,7,8},2),"stand place");
        for(unsigned j=0;j<4;++j)ck(stands.equip(i,j,gear(i,j)),"stand equip");
        ck(frames.place({14+int(i)*2,7,7},2)&&frames.display(i,gear(i,i)),"frame display");
        drops.spawn(gear(i,i),glm::vec3(22.5f+float(i)*2,7.1f,8.5f),{},60.f);
    }
    {std::ofstream o(standsPath);stands.write(o);ck(bool(o),"stand store");}
    {std::ofstream o(framesPath);frames.write(o);ck(bool(o),"frame store");}
    {std::ofstream o(dropsPath);drops.save(o);ck(bool(o),"drop store");}
    std::cout<<"PASS seeded independent red/blue displays, frames and dropped leather items.\n";return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
