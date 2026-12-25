#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/decoration/Armor_Stands.h"
#include "world/blocks/Snow_Layers.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <thread>
#include <chrono>
#include <stdexcept>
#include <cmath>
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Item_Stack gear(){Item_Stack s{B::Iron_Helmet,1};s.damage=7;s.custom_name="Falling casque";s.enchant_protection=1;return s;}
static void verify(const Armor_Stands& a,bool unloaded){
    const auto& s=a.stands();ck(s.size()==(unloaded?6u:5u),"same physical stand owners");
    const float expected[]={7.001f,6.876f,7.501f,7.001f,8.792f};
    for(size_t i=0;i<5;++i){std::cout<<"Stand "<<i<<" feet "<<s[i].base().y<<" facing "<<unsigned(s[i].facing)<<'\n';ck(std::abs(s[i].base().y-expected[i])<.025f&&s[i].fall_speed==0.f,"exact support and stopped");}
    ck(s[0].gear[0].type==B::Iron_Helmet&&s[0].gear[0].damage==7&&s[0].gear[0].custom_name=="Falling casque"&&s[0].gear[0].enchant_protection==1&&s[0].facing==2,"gear and heading retained");
    if(unloaded)ck(s[5].base().y==14.f&&s[5].fall_speed==0.f,"unavailable section never forces fall");
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");const auto root=std::filesystem::path(argv[2]);const std::string mode=argv[1];
    const auto path=root/"armor_stands_superflat.txt";World_File file(root/"world.json");
    if(mode=="verify"){Armor_Stands a;ck(a.open(path),"saved stands");verify(a,false);std::cout<<"PASS actual supports removed and displays saved.\n";return 0;}
    ck(std::filesystem::create_directories(root),"fresh");
    World_Settings s;s.name="Falling armor stands";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="creative";s.difficulty=0;s.has_player_position=true;s.player_x=16.5f;s.player_y=10;s.player_z=14.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(file.save(s),"world");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);const auto key=g->get_storage_key();
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)grid.set(x,y,z,B::Stone);
    grid.set(12,6,4,B::Soul_Sand);grid.set(20,7,4,Snow_Layers::block);grid.set_meta(20,7,4,3);
    for(int x:{8,12,20,24})grid.set(x,13,4,B::Stone);
    ck(file.save_chunk(0,0,0,key,grid)&&file.flush_chunks(key),"floor supports");
    Armor_Stands a;ck(a.place({8,14,4},2)&&a.equip(0,0,gear()),"equipped stand");ck(a.place({12,14,4},1)&&a.place({20,14,4},3)&&a.place({24,7,4},0)&&a.place({24,14,4},1),"other stands");
    if(mode=="seed"){std::ofstream out(path);a.write(out);ck(bool(out),"seed stands");return 0;}
    ck(a.place({100000,14,100000},0),"unloaded stand");
    {std::istringstream old("OPTICRAFT_ARMOR_STANDS 1\n1\n0 7 0 2 - - - -\n");Armor_Stands legacy;ck(legacy.read(old)&&legacy.stands()[0].base().y==7.f,"old format");}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(file,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,16);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    for(int i=0;i<8;++i)a.tick_gravity(.05f,w);
    ck(a.stands()[0].base().y>13.99f&&a.stands()[0].fall_speed==0.f,"intact support");
    for(int x:{8,12,20,24})ck(w.set_block_world(x,13,4,B::Air),"remove support");
    for(int i=0;i<4;++i)a.tick_gravity(.05f,w);
    const auto mid=a.stands()[0].base().y,speed=a.stands()[0].fall_speed;
    ck(mid<14.f&&mid>7.f&&speed<0.f,"physical in-flight step");
    std::stringstream saved;a.write(saved);Armor_Stands reopened;ck(reopened.read(saved)&&reopened.stands()[0].base().y==mid&&reopened.stands()[0].fall_speed==speed,"in-flight resume exact");
    for(int i=0;i<120;++i)reopened.tick_gravity(.05f,w);
    verify(reopened,true);
    reopened.clean();for(int i=0;i<20;++i)reopened.tick_gravity(.05f,w);ck(!reopened.dirty(),"stationary not dirty");
    std::stringstream final;reopened.write(final);Armor_Stands after;ck(after.read(final),"settled reopen");verify(after,true);
    ck(!after.occupied({8,9,4})&&after.occupied({8,7,4}),"occupancy follows feet");
    const auto hit=after.aim({8.5f,8.5f,7.5f},{0,0,-1},4);ck(hit&&hit->index==0&&hit->region==0,"hitbox follows fallen stand");
    std::cout<<"PASS legacy, midair and settled save, ordinary/soul/snow/stand support, actual removal and unknown cell.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
