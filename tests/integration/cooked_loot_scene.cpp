#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/blocks/Magma_Block.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;namespace W=Wild_Mob_Save;using B=Block_Types;using V=glm::vec3;using K=Aquatic::Kind;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V player{14.5f,7,14.5f},at{10.5f,7,10.5f};
static constexpr std::array raw{B::Raw_Porkchop,B::Raw_Beef,B::Raw_Mutton,B::Raw_Chicken,B::Raw_Horse_Meat,B::Raw_Rabbit};
static constexpr std::array cooked{B::Cooked_Porkchop,B::Cooked_Beef,B::Cooked_Mutton,B::Cooked_Chicken,B::Cooked_Horse_Meat,B::Cooked_Rabbit};
static std::optional<W::Record> actor(Mobs_Update& m){std::ostringstream o;m.save_wild(o);std::istringstream in(o.str());W::Store s;s.load(in);std::optional<W::Record> r;s.each([&](const auto& x){if(x.custom_name=="Thermal food")r=x;});return r;}
static W::Record record(int species,V p,const char* name,bool baby=false,bool ember=false){
    W::Record r;r.group=species==0?W::Group::Pig:species==4?W::Group::Horse:species==5?W::Group::Fauna:W::Group::Passive;
    r.kind=species==1?unsigned(Passive_Kind::Cow):species==2?unsigned(Passive_Kind::Sheep):species==3?unsigned(Passive_Kind::Chicken):species==5?unsigned(K::Rabbit):0;
    r.position=p;r.hp=1;r.custom_name=name;if(baby){if(species==5)r.pet.baby=Pets::grow_ticks;else r.breeding.make_baby();}
    if(ember){Status_Effects e;e.ignite_ember(1);r.effects=e.serialize();}return r;
}
static void hit(Mobs_Update& m,Chunk_Manager& w,Dropped_Item_Manager& d,Mob_Player_View v,bool flame){
    const auto r=actor(m);ck(bool(r),"actor");
    for(auto offset:{V(0,0,2),V(2,0,0),V(0,0,-2),V(-2,0,0)})for(float h:{.18f,.35f,.55f,.75f,1.05f,1.35f,1.6f}){
        auto eye=r->position+offset+V(0,h,0),dir=glm::normalize(-offset);
        if(m.aim(eye,dir,4.f)<0)continue;auto label=m.target_name_label();if(!label||label->text!="Thermal food")continue;
        Mob_Interact_Input in;in.eye=eye;in.look_dir=dir;in.left_click=true;in.block_targets_entity=true;in.survival=true;in.projectile_damage=1000;in.world=&w;in.player=v;in.player.alive=true;in.player.position=eye;
        in.held_stack={B(95),1};in.held_stack.enchant_looting=3;if(flame)in.projectile_ignition={&w,false};
        (void)m.interact(in,d);return;
    }
    throw std::runtime_error("no aimed actor");
}
static void native(Chunk_Manager& w){
    unsigned tests=0;
    for(int species=0;species<6;++species)for(int mode=0;mode<8;++mode){
        const int attempts=species==5?16:1;int pieces=0;
        for(int trial=0;trial<attempts;++trial){
            // 0 fire; 1 magma; 2 last ember pulse; 3 burning on direct hit;
            // 4 lethal ember projectile; 5 water already douses; 6 loot off; 7 baby fire.
            const bool baby=mode==7,ember=mode==2||mode==3||mode==5;
            const auto r=record(species,at,"Thermal food",baby,ember);ck(W::valid(r),"record");
            Mobs_Update m;m.set_hostiles_enabled(false);Dropped_Item_Manager drops;
            std::stringstream in;in<<W::magic<<'\n';W::write(in,r);m.load_wild(in);
            Mob_Player_View v;v.position=at+V(0,0,3);v.alive=false;v.overworld=true;v.natural_spawning=false;v.survival=true;v.mob_loot=mode!=6;
            for(int i=0;i<4;++i)m.update_tick(.05f,v,w,drops);
            auto a=actor(m);ck(bool(a),"loaded actor");
            const auto foot=glm::ivec3(glm::floor(a->position));const auto below=foot-glm::ivec3(0,1,0);
            if(mode==0||mode==6||mode==7)ck(w.set_block_world(foot.x,foot.y,foot.z,B::Fire),"fire contact");
            if(mode==1)ck(w.set_block_world(below.x,below.y,below.z,Magma_Block::block),"magma floor");
            if(mode==5)ck(w.set_block_world(foot.x,foot.y,foot.z,B::Water),"dousing water");
            const bool attack=mode>=3&&mode<=5;
            if(attack)hit(m,w,drops,v,mode==4);else m.damage_environment(a->position,w,drops,false,v.mob_loot);
            ck(!actor(m),"lethal environmental/weapon admission");
            const bool hot=mode==0||mode==2||mode==3||mode==4;
            int xp=0,natural=0;
            for(const auto& item:drops.get_items()){
                if(item.experience){xp+=item.experience;continue;}
                natural+=item.stack.count;
                if(item.stack.type==raw[species]||item.stack.type==cooked[species]){ck(item.stack.type==(hot?cooked[species]:raw[species]),"correct cooked/raw type");pieces+=item.stack.count;}
            }
            if(mode>=6)ck(natural==0&&xp==0,"disabled or baby no generated reward");
            else if(attack)ck(xp>=1&&xp<=3,"credited weapon XP");else ck(xp==0,"environment no XP");
            if(mode==0||mode==5||mode>=6)w.set_block_world(foot.x,foot.y,foot.z,B::Air);
            if(mode==1)w.set_block_world(below.x,below.y,below.z,B::Stone);
            m.shutdown();++tests;
        }
        if(mode<6)ck(pieces>0,"adult meat observed");else ck(pieces==0,"no meat");
        std::cout<<"species "<<species<<" mode "<<mode<<" correct pieces "<<pieces<<'\n';
    }
    std::cout<<"PASS "<<tests<<" actual death admissions, fire/magma/ember/water/disabled/baby.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];fs::path root=argv[2];World_File f(root/"world.json");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        std::ifstream wi(root/"wild_mobs_superflat.txt"),di(root/"dropped_items_superflat.txt");ck(bool(wi)&&bool(di),"saved owners");
        W::Store st;st.load(wi);unsigned alive=0;st.each([&](const auto& r){if(r.custom_name=="Fire pig"||r.custom_name=="Magma pig")++alive;});ck(alive==0,"both environmental deaths");
        Dropped_Item_Manager d;ck(d.load(di),"saved items");int c=0,r=0;for(const auto& i:d.get_items()){
            ck(i.experience==0,"environment XP zero");if(i.stack.type==B::Cooked_Porkchop){ck(i.position.x<14,"only fire cooked");c+=i.stack.count;}
            if(i.stack.type==B::Raw_Porkchop){ck(i.position.x>14,"only magma raw");r+=i.stack.count;}
        }ck(c>0&&r>0,"both meat kinds");std::cout<<"PASS actual cooked "<<c<<" raw "<<r<<" from contact death, no XP.\n";return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");World_Settings s;s.name="Cooked meat";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Fire_Tick,false);ck(f.save(s),"world");
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,6,z,B::Stone);
    if(mode=="seed"){for(int center:{8,18})for(int x=center-1;x<=center+1;++x)for(int z=7;z<=9;++z){if(x!=center||z!=8){g.set(x,7,z,B::Stone);g.set(x,8,z,B::Stone);}}g.set(18,6,8,Magma_Block::block);}
    ck(f.save_chunk(0,0,0,key,g)&&f.flush_chunks(key),"floor");
    if(mode=="seed"){std::ofstream out(root/"wild_mobs_superflat.txt");out<<W::magic<<'\n';W::write(out,record(0,{8.5f,7,8.5f},"Fire pig",false,true));W::write(out,record(0,{18.5f,7,8.5f},"Magma pig"));ck(bool(out),"actors");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
