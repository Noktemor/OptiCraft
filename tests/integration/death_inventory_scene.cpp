#include "core/game/World_Game_Rules.h"
#include "entities/player/Inventory.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;namespace G=World_Game_Rules;
static void ck(bool v,const char*m){if(!v)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argv[1];const auto path=std::filesystem::path(argv[2]);const bool keep=std::string(argv[3])=="keep";
    World_Settings s;World_File f(path/"world.json");Inventory inv;inv.set_mode(Game_Mode::Survival);
    if(mode=="verify"){
        ck(f.load(s)&&s.game_rules.enabled(G::Rule::Keep_Inventory)==keep,"saved death rule");
        std::ifstream bag(path/"inventory.txt");std::string contents{std::istreambuf_iterator<char>(bag),{}};inv.deserialize(contents);
        ck(inv.total_xp()==(keep?42:0),"saved XP");
        ck(inv.get_selected_stack().type==(keep?B::Diamond:B::Air)&&inv.get_selected_stack().count==(keep?3:0),"saved main hand");
        const auto boots=inv.get_armor_slot(3);
        ck(keep?(boots.type==B::Iron_Boots&&boots.damage==7&&boots.custom_name=="Death boots"):boots.is_empty(),"armor owner");
        std::ifstream in(path/"dropped_items.txt");unsigned diamond=0,boot=0;int xp=0;
        if(in){std::string magic;unsigned ver,n;ck(bool(in>>magic>>ver>>n)&&magic=="OC_DROPS"&&ver==1,"drop header");
            while(n--){Dropped_Item d;ck(Dropped_Item_Codec::read(in,d),"physical drop");xp+=d.experience;
                if(d.stack.type==B::Diamond)diamond+=d.stack.count;
                if(d.stack.type==B::Iron_Boots&&d.stack.damage==7&&d.stack.custom_name=="Death boots")boot+=d.stack.count;
            }}
        Inventory initial;initial.add_xp(42);const int expected=std::min(100,initial.xp_level()*7);
        ck(diamond==(keep?0u:3u)&&boot==(keep?0u:1u)&&xp==(keep?0:expected),"drop/retain no duplication");
        std::cout<<"PASS durable "<<(keep?"keep":"drop")<<" diamond "<<diamond<<" boots "<<boot<<" XP "<<xp<<"\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directory(path),"fresh fixture");s.name="Death inventory";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.game_mode="survival";
    s.has_player_position=true;s.player_x=12.5f;s.player_y=705.f;s.player_z=12.5f;s.day_time=.25f;
    s.game_rules.set(G::Rule::Daylight,false);s.game_rules.set(G::Rule::Mob_Spawning,false);
    ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    *inv.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)={B::Diamond,3};
    Item_Stack boots{B::Iron_Boots,1};boots.damage=7;boots.custom_name="Death boots";ck(inv.equip_armor_from(boots),"equip boots");inv.add_xp(42);
    std::ofstream bag(path/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"bag");
    std::cout<<"PASS death inventory fixture\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
