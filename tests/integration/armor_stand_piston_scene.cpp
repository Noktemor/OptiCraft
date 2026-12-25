#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/decoration/Armor_Stands.h"
#include "world/logic/Piston_Entities.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <cmath>
using B=Block_Types;using namespace Piston_Entities;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Item_Stack gear(){Item_Stack s{B::Iron_Helmet,1};s.damage=13;s.custom_name="Piston casque";s.enchant_protection=2;return s;}
static void near(float actual,float expected,const char* name){std::cout<<name<<" "<<actual<<" expected "<<expected<<'\n';ck(std::abs(actual-expected)<.025f,name);}
static void native(){
    Armor_Stands a;ck(a.place({2,7,4},2)&&a.equip(0,0,gear()),"seed");a.clean();
    Transaction side({{{1,7,4},false,false}},{1,0,0},[](glm::ivec3 p){return p.x==2;});
    a.stage_piston_entities(side);ck(side.valid()&&!a.dirty()&&a.stands()[0].base().x==2.5f,"no move before owner commit");side.commit();
    near(a.stands()[0].base().x,3.351f,"side push");ck(a.dirty()&&a.stands()[0].gear[0].custom_name=="Piston casque"&&a.stands()[0].facing==2,"same equipped owner");
    std::stringstream wire;a.write(wire);Armor_Stands loaded;ck(loaded.read(wire)&&loaded.stands()[0].base()==a.stands()[0].base(),"fractional save");
    {std::istringstream legacy("OPTICRAFT_ARMOR_STANDS 2\n1\n0 7 0 1 0.5 -3 - - - -\n");Armor_Stands x;ck(x.read(legacy)&&x.stands()[0].base()==glm::vec3(.5f,7.5f,.5f)&&x.stands()[0].fall_speed==-3,"legacy v2 read");}
    {
        Armor_Stands b;ck(b.place({6,7,4},0),"blocked stand");b.clean();
        Transaction tx({{{5,7,4},false,false}},{1,0,0},[](glm::ivec3 p){return p.x==6||p.x==7;});b.stage_piston_entities(tx);
        ck(!tx.valid(),"wall rejects entire transaction");tx.commit();ck(b.stands()[0].base().x==6.5f&&!b.dirty(),"no blocked movement");
    }
    {
        Armor_Stands b;ck(b.place({9,7,12},0),"resin stand");
        Transaction tx({{{9,6,12},false,true}},{1,0,0},[](glm::ivec3){return false;});b.stage_piston_entities(tx);ck(tx.valid(),"resin move");tx.commit();near(b.stands()[0].base().x,10.5f,"carried top");
    }
    {
        Armor_Stands b;ck(b.place({10,7,20},0)&&b.place({11,7,20},1),"near stands");b.clean();
        Transaction tx({{{9,7,20},false,false}},{1,0,0},[](glm::ivec3){return false;});b.stage_piston_entities(tx);
        ck(!tx.valid(),"destination stand overlap rejects");tx.commit();ck(!b.dirty()&&b.stands()[0].base().x==10.5f&&b.stands()[1].base().x==11.5f,"two unchanged owners");
    }
    {
        Armor_Stands b;ck(b.place({4,7,4},0),"vertical stand");
        Transaction tx({{{4,6,4},false,false}},{0,1,0},[](glm::ivec3){return false;});b.stage_piston_entities(tx);ck(tx.valid(),"vertical push");tx.commit();near(b.stands()[0].base().y,8.001f,"vertical feet");
    }
    std::cout<<"PASS staging, side, resin, upward, wall/other owner rejection, v2/v3 persistence.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];
    if(mode=="native"){native();return 0;}
    const auto path=root/"armor_stands_superflat.txt";World_File file(root/"world.json");
    World_Generator g("Classic",31337,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    if(mode=="verify"){
        Armor_Stands a;ck(a.open(path)&&a.stands().size()==3,"saved stand owners");
        const auto& s=a.stands();near(s[0].base().x,11.351f,"side pushed");near(s[1].base().x,10.5f,"blocked x");near(s[2].base().x,10.5f,"resin top x");
        ck(s[0].gear[0].type==B::Iron_Helmet&&s[0].gear[0].damage==13&&s[0].gear[0].custom_name=="Piston casque"&&s[0].gear[0].enchant_protection==2&&s[0].facing==2,"gear and heading unchanged");
        Chunk_Block_Grid grid;ck(file.load_chunk(0,0,0,key,grid),"saved blocks");
        ck(grid.get(9,7,4)==B::Piston_Head&&grid.get(10,7,4)==B::Stone,"side blocks moved");
        ck(grid.get(9,7,8)==B::Stone&&grid.get(10,7,8)==B::Air,"blocked blocks unchanged");
        ck(grid.get(10,6,12)==B::Amber_Resin,"carrying platform moved");
        std::cout<<"PASS actual side push, blocked piston and resin transport saved.\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Piston armor stands";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=10;s.player_z=14.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    for(int z:{4,8}){grid.set(8,7,z,B::Piston);grid.set_meta(8,7,z,1);grid.set(9,7,z,B::Stone);}
    grid.set(11,7,8,B::Stone);grid.set(11,8,8,B::Stone);
    grid.set(8,6,12,B::Piston);grid.set_meta(8,6,12,1);grid.set(9,6,12,B::Amber_Resin);grid.set(10,6,12,B::Air);
    // Isolate the adhesive carrier from the surrounding floor: otherwise
    // it correctly tries to move the whole stone sheet and exceeds 12 blocks.
    grid.set(9,5,12,B::Air);grid.set(9,6,11,B::Air);grid.set(9,6,13,B::Air);
    ck(file.save_chunk(0,0,0,key,grid)&&file.flush_chunks(key),"pistons seed");
    Armor_Stands a;ck(a.place({10,7,4},2)&&a.equip(0,0,gear())&&a.place({10,7,8},1)&&a.place({9,7,12},0),"all stands seed");
    std::ofstream out(path);a.write(out);ck(bool(out),"stand save");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
