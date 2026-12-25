#include "world/blocks/Mining_Hand.h"
#include "world/blocks/Block_Interaction.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cmath>
using B=Block_Types;namespace fs=std::filesystem;
static constexpr B iron=static_cast<B>(92),diamond=static_cast<B>(97);
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void native(){
    Item_Stack a{iron,1};auto b=a;b.damage=87;
    ck(Mining_Hand::matches(a,b)&&a.damage==87,"durability changes do not reset");
    b.enchant_efficiency=1;ck(!Mining_Hand::matches(a,b),"efficiency changes reset");
    b=a;b.enchant_fortune=3;ck(!Mining_Hand::matches(a,b),"fortune changes reset");
    b=a;b.enchant_silk_touch=1;ck(!Mining_Hand::matches(a,b),"silk changes reset");
    b=a;b.custom_name="Not the same tool";ck(!Mining_Hand::matches(a,b),"names differ");
    b={diamond,1};ck(!Mining_Hand::matches(a,b),"tool identity differs");
    b={};ck(!Mining_Hand::matches(a,b),"empty differs");
    a={B::Dirt,32};b={B::Dirt,1};ck(Mining_Hand::matches(a,b),"identical stack count ignored");
    b={B::Air,0};ck(!Mining_Hand::matches(a,b),"empty stack differs");
    a={};ck(Mining_Hand::matches(a,b),"same empty hand");
    ck(std::abs(Block_Interaction::get_survival_break_time(B::Stone,{iron,1})-.5f)<1.e-5f,"pick baseline");
    ck(std::abs(Block_Interaction::get_survival_break_time(B::Stone,{})-9.f)<1.e-5f,"empty baseline");
    std::cout<<"PASS 12 identity and timing checks\n";
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");if(argc==1){native();return 0;}
    ck(argc==3,"arguments");std::string mode=argv[1];auto root=fs::path(argv[2]);World_File file(root/"world.json");
    World_Generator gen("Classic",31337,Dimension_Id::Superflat);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);const auto key=gen.get_storage_key();
    if(mode=="seed"){
        ck(fs::create_directories(root),"fresh");World_Settings s;s.name="Mining tool reset";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=9.5f;s.player_y=7.f;s.player_z=14.5f;s.day_time=.25f;
        s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
        Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
        grid.set(9,8,11,B::Stone);ck(file.save_chunk(0,0,0,key,grid)&&file.flush_chunks(key),"floor and target");
        Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start+1)={iron,1};
        std::ofstream out(root/"inventory.txt");out<<inv.serialize();ck(bool(out),"inventory");return 0;
    }
    ck(mode=="verify","mode");Chunk_Block_Grid grid;ck(file.load_chunk(0,0,0,key,grid),"section");
    // Default saved look is slightly downward; the floor cell at (9,6,11)
    // is the ray target. The suspended stone is an untouched control.
    ck(grid.get(9,8,11)==B::Stone&&grid.get(9,6,11)==B::Air,"only aimed floor block mined");
    for(int y=0;y<=6;++y)for(int z=0;z<32;++z)for(int x=0;x<32;++x)
        if(x!=9||y!=6||z!=11)ck(grid.get(x,y,z)==B::Stone,"other floor blocks unchanged");
    std::ifstream in(root/"inventory.txt");ck(bool(in),"inventory");Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(std::string(std::istreambuf_iterator<char>(in),{}));
    auto* tool=inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start+1);ck(tool&&tool->type==iron&&tool->damage==1&&tool->count==1,"exact one use");
    std::cout<<"PASS physical target broken and exact pick durability\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
