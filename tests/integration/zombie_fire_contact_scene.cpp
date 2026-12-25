#include "entities/hostile/Hostile_Kind.h"
#include "entities/player/Player_Vitals.h"
#include "entities/effects/Status_Effects.h"
#include "entities/effects/Player_Burn.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cmath>
using B=Block_Types;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string action=argv[1],mode=argv[2];auto root=std::filesystem::path(argv[3]);
    World_File f(root/"world.json");World_Settings s;
    if(action=="verify"){
        ck(f.load(s)&&s.player_vitals.has_value(),"saved health");
        ck(s.player_vitals->health<20&&s.player_vitals->health>0,"actual survived melee");
        auto burn=Player_Burn::State::unpack(s.player_burn_v1);
        ck(mode=="burn"?burn.remaining()>0:burn.remaining()==0,"correct residual fire in save");
        std::cout<<"PASS health "<<s.player_vitals->health<<" burn ticks "<<burn.remaining()<<'\n';return 0;
    }
    ck(action=="seed"&&!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    s.name="Zombie fire contact";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=2;
    s.has_player_position=true;s.player_x=12.5f;s.player_y=7.f;s.player_z=12.5f;s.player_vitals=Player_Vitals::State{};s.day_time=.75f;s.player_vitals->food=16;s.player_vitals->saturation=0.f;
    if(mode=="resistant"){Status_Effects e;e.apply(Status_Effect::Fire_Resistance,60.f,0);s.player_effects=e.serialize();}
    ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,6,z,B::Stone);
    ck(f.save_chunk(0,0,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    std::ofstream wild(root/"wild_mobs_superflat.txt");wild<<W::magic<<'\n';
    for(int i=0;i<(mode=="burn"?8:2);++i){
       W::Record z;z.group=W::Group::Hostile;z.kind=unsigned(Hostile_Kind::Zombie);z.tier=2;z.hp=20;
       const float a=float(i)*.78539816f;z.position={12.5f+1.65f*std::cos(a),7.f,12.5f+1.65f*std::sin(a)};z.custom_name="Fire z "+std::to_string(i);
       if(mode!="unlit"){Status_Effects e;ck(e.ignite_ember(),"seed burn");z.effects=e.serialize();}
       if(mode=="armed")z.equip[std::size_t(Mob_Equipment_Slot::MainHand)]=95;
       W::write(wild,z);
    }ck(bool(wild),"seed zombies");
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    for(auto b:{B::Diamond_Helmet,B::Diamond_Chestplate,B::Diamond_Leggings,B::Diamond_Boots}){Item_Stack item{b,1};item.enchant_protection=4;ck(inv.equip_armor_from(item),"player armor");}
    std::ofstream bag(root/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"inventory");
    std::cout<<"PASS zombie fire world seed "<<mode<<'\n';return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
