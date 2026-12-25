#include "entities/hostile/Hostile_Kind.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/chunks/Chunk.h"
#include "world/generation/World_Generator.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Owned_Animal_Save.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using K=Aquatic::Kind;namespace W=Wild_Mob_Save;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    bool verify=argc==3;const auto root=std::filesystem::path(argv[verify?2:1]);
    if(verify){
        std::ifstream pets(root/"pets.txt");unsigned count=0;ck(Owned_Animal_Save::read_all(pets,[&](const Pet_Save::Record&r){if(r.kind==K::CrestedWhistler){++count;ck(r.state.sitting&&r.state.tamed&&r.health==6,"bird stable");}},[](const auto&){}),"pet rows");
        ck(count==1,"one bird");std::cout<<"PASS ordinary whistler save\n";return 0;
    }
    ck(!std::filesystem::exists(root)&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Llama taming";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";
    s.has_player_position=true;s.player_x=10.5f;s.player_y=705.f;s.player_z=13.5f;
    World_File f(root/"world.json");ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    for(int y=1;y<=3;++y)for(int z=7;z<=14;++z)for(int x=16;x<=21;++x)if(x==16||x==21||z==7||z==14||y==3)c.set(x,y,z,B::Stone);
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    std::ofstream owned(root/"pets.txt");owned<<Pet_Save::magic<<'\n';
    Pet_Save::Record bird;bird.kind=K::CrestedWhistler;bird.position={12.5f,705,10.5f};bird.health=6;bird.state.tamed=true;bird.state.sitting=true;Pet_Save::write(owned,bird);ck(bool(owned),"bird record");
    std::ofstream wild(root/"wild_mobs.txt");wild<<W::v15_magic<<'\n';W::Record enemy;enemy.group=W::Group::Hostile;enemy.kind=unsigned(Hostile_Kind::Skeleton);enemy.tier=1;enemy.position={18.5f,705,10.5f};enemy.hp=20;W::write(wild,enemy,15);ck(bool(wild),"skeleton record");
    Inventory inv;inv.set_mode(Game_Mode::Survival);std::ofstream bag(root/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"inventory");
    std::cout<<"PASS llama arena\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
