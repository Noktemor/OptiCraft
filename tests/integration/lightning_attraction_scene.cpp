#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Boss_State_Save.h"
#include "mobs/Horse_Save.h"
#include "mobs/Pet_Save.h"
#include "mobs/Owned_Animal_Save.h"
#include "mobs/Knight_Ai.h"
#include "entities/hostile/Hostile_Mob.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==3||argc==4)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto root=std::filesystem::path(argv[1]);const auto mode=std::string(argv[2]);constexpr int cy=22,y=705;
    if(argc==4){
        if(mode=="knight"){
            std::ifstream in(root/"bosses.txt");std::string line;ck(bool(in)&&bool(std::getline(in,line))&&line==Boss_State_Save::magic,"boss save");
            bool hit=false;while(std::getline(in,line)){
                if(line.empty()||line[0]!='K')continue;
                std::istringstream row(line);Boss_State_Save::Knight_Record r;ck(Boss_State_Save::read(row,r),"knight record");
                if(r.name=="Lightning knight"){ck(r.health==Knight_Ai::MAX_HEALTH-13.f,"knight received 13 HP strike");hit=true;}
            }
            ck(hit,"saved hit knight");
        }else if(mode=="hostile"){
            std::ifstream in(root/"wild_mobs.txt");ck(bool(in),"mob record");Wild_Mob_Save::Store store;store.load(in);bool hit=false;
            store.each([&](const auto&r){if(r.custom_name=="Iron zombie"){ck(r.hp==13.f,"iron mob received 7 HP bypassing physical armor");hit=true;}});
            ck(hit,"saved hit iron mob");
        }else if(mode=="horse"){
            std::ifstream in(root/"pets.txt");ck(bool(in),"horse record");bool hit=false;
            ck(Owned_Animal_Save::read_all(in,[](const auto&){},[&](const Horse_Save::Record& r){
                if(r.custom_name=="Iron horse"){ck(r.armor==Horse_Barding::iron&&r.hp==13.f,"iron horse received 7 HP");hit=true;}
            })&&hit,"saved hit iron horse");
        }
        std::cout<<"PASS durable "<<mode<<" conductor.\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Lightning conductors";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=y;s.player_z=18.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        if((mode=="hostile"||mode=="horse")&&cx==0&&cz==0){
            if(mode=="hostile")
                for(auto p:std::array<glm::ivec2,4>{{{15,14},{17,14},{16,13},{16,15}}})for(int h=1;h<=2;++h)b.set(p.x,h,p.y,B::Stone);
            else for(int x=12;x<=20;++x)for(int z=10;z<=15;++z)
                if(x==12||x==20||z==10||z==15)for(int h=1;h<=3;++h)b.set(x,h,z,B::Stone);
        }
        if(mode=="sheltered"&&cx==0&&cz==0)
            for(int x=15;x<=17;++x)for(int z=17;z<=19;++z)b.set(x,3,z,static_cast<B>(260));
        ck(file.save_chunk(cx,cy,cz,key,b),"platform section");
    }
    ck(file.flush_chunks(key),"platform snapshot");
    if(mode=="player"||mode=="full"||mode=="knight"||mode=="sheltered"){
        Inventory inv;inv.set_mode(Game_Mode::Survival);
        const unsigned pieces=(mode=="full"||mode=="knight")?4:1;
        for(unsigned i=0;i<pieces;++i){
            Item_Stack piece{B(unsigned(B::Iron_Helmet)+i),1};
            ck(inv.equip_armor_from(piece)&&piece.is_empty(),"iron piece equipped");
        }
        std::ofstream inv_file(root/"inventory.txt");inv_file<<inv.serialize();ck(bool(inv_file),"iron inventory");
    }
    if(mode=="hostile"){
        Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Hostile;r.kind=unsigned(Hostile_Kind::Zombie);r.tier=2;r.hp=20;r.position={16.5f,y,14.5f};r.custom_name="Iron zombie";
        Mob_Equipment gear;gear.set(Mob_Equipment_Slot::Chestplate,{B::Iron_Chestplate,1});Wild_Mob_Save::capture_equipment(r,gear);
        std::ofstream out(root/"wild_mobs.txt");out<<Wild_Mob_Save::magic<<'\n';Wild_Mob_Save::write(out,r);ck(bool(out),"zombie seed");
    }
    if(mode=="horse"){
        Horse_Save::Record h;h.position={16.5f,y,13.5f};h.hp=20;h.custom_name="Iron horse";h.armor=Horse_Barding::iron;
        std::ofstream out(root/"pets.txt");out<<Pet_Save::magic<<'\n';Horse_Save::write(out,h);ck(bool(out),"horse seed");
    }
    if(mode=="knight"){
        Boss_State_Save::Knight_Record r;r.name="Lightning knight";r.position={16.5f,y,9.5f};r.health=Knight_Ai::MAX_HEALTH;
        ck(Boss_State_Save::valid(r),"native knight record");std::ofstream out(root/"bosses.txt");out<<Boss_State_Save::magic<<'\n';Boss_State_Save::write(out,r);ck(bool(out),"knight seed");
    }
    std::cout<<"PASS prepared "<<mode<<" conductor scene.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
