#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;namespace W=Wild_Mob_Save;using B=Block_Types;using K=Aquatic::Kind;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V player{14.5f,7,14.5f},at{10.5f,7,10.5f};
static std::optional<W::Record> actor(Mobs_Update& m){std::ostringstream o;m.save_wild(o);std::istringstream in(o.str());W::Store s;s.load(in);std::optional<W::Record> r;s.each([&](const auto& x){if(x.custom_name=="Loot age fixture")r=x;});return r;}
static W::Record record(int species,bool baby,V pos,const char* name){
    W::Record r;r.group=species==0?W::Group::Pig:species==4?W::Group::Horse:species>=5?W::Group::Fauna:W::Group::Passive;
    r.kind=species==1?unsigned(Passive_Kind::Cow):species==2?unsigned(Passive_Kind::Sheep):species==3?unsigned(Passive_Kind::Chicken):species==5?unsigned(K::Rabbit):species==6?unsigned(K::Wolf):species==7?unsigned(K::Llama):species==8?unsigned(K::Sporeback):0;
    r.position=pos;r.hp=1;r.custom_name=name;if(baby){if(species>=5)r.pet.baby=Pets::grow_ticks;else r.breeding.make_baby();}return r;
}
static void strike(Mobs_Update& m,Chunk_Manager& chunks,Dropped_Item_Manager& d,Mob_Player_View view,int mode){
    const auto r=actor(m);ck(bool(r),"actual actor");
    for(auto offset:{V(0,0,2),V(2,0,0),V(0,0,-2),V(-2,0,0)})for(float h:{.22f,.35f,.52f,.75f,1.05f,1.35f,1.6f}){
        const V eye=r->position+offset+V(0,h,0),dir=glm::normalize(-offset);
        if(mode==2){
            auto hit=m.trace_archer_arrow(eye,dir,4,0);
            if(hit.target&&hit.domain==Archer_Target_Domain::Animal){
                ck(m.damage_archer_animal(hit.target,1000,eye,d,chunks,view.mob_loot),"real archer owner lethal hit");
                return;
            }
            continue;
        }
        if(m.aim(eye,dir,4.f)<0)continue;
        auto label=m.target_name_label();if(!label||label->text!="Loot age fixture")continue;
        Mob_Interact_Input in;in.eye=eye;in.look_dir=dir;in.left_click=true;in.block_targets_entity=true;in.survival=true;in.projectile_damage=1000;in.uncredited_projectile=mode==1;in.world=&chunks;in.player=view;in.player.alive=true;in.player.position=eye;
        in.held_stack={B(95),1};in.held_stack.enchant_looting=3;
        (void)m.interact(in,d);return;
    }
    throw std::runtime_error("no exact aim");
}
static void native(Chunk_Manager& w){
    int tested=0;
    for(int species=0;species<9;++species)for(bool baby:{false,true})for(int mode:{0,1,2}){
        W::Record r=record(species,baby,at,"Loot age fixture");
        const bool paid=baby&&(species==0||species==6);
        if(paid)r.leash={Animal_Lead::Mode::Held,true,{}};
        ck(W::valid(r),"valid row");
        std::stringstream input;input<<W::magic<<'\n';W::write(input,r);Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(input);Dropped_Item_Manager drops;
        Mob_Player_View v;v.position=at+V(0,0,3);v.alive=true;v.survival=true;v.overworld=true;v.natural_spawning=false;v.spawn_radius=16;v.mob_loot=true;
        for(int i=0;i<5;++i)m.update_tick(.05f,v,w,drops);
        strike(m,w,drops,v,mode);
        for(int i=0;i<65;++i)m.update_tick(.05f,v,w,drops);
        ck(!actor(m),"death committed");
        int xp=0,natural=0,leads=0;for(const auto& item:drops.get_items()){
            if(item.experience)xp+=item.experience;else if(item.stack.type==Animal_Lead::item)leads+=item.stack.count;else natural+=item.stack.count;
        }
        ck(leads==(paid?1:0),"paid lead returned only once");
        ck(baby?xp==0&&natural==0:mode==0?xp>=1&&xp<=3:xp==0,"age/credit reward");
        if(!baby&&(species<=4||species==8))ck(natural>0,"adult meat/material");
        ++tested;std::cout<<"species "<<species<<" baby "<<baby<<" route "<<mode<<" natural "<<natural<<" xp "<<xp<<" lead "<<leads<<'\n';m.shutdown();
    }
    std::cout<<"PASS "<<tested<<" deaths: direct credited, automated uncredited and exact archer owner.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];fs::path root=argv[2];World_File f(root/"world.json");
    auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        std::ifstream wi(root/"wild_mobs_superflat.txt"),di(root/"dropped_items_superflat.txt");ck(bool(wi)&&bool(di),"saved owners");
        W::Store st;st.load(wi);unsigned alive=0;st.each([&](auto& r){if(r.custom_name=="Young pig"||r.custom_name=="Adult pig")++alive;});ck(alive==0,"both pigs actually killed");
        Dropped_Item_Manager d;ck(d.load(di),"saved items");unsigned a=0,b=0,xp=0;for(const auto& item:d.get_items()){xp+=item.experience;if(item.stack.type==B::Raw_Porkchop){if(item.position.x<14)a+=item.stack.count;else b+=item.stack.count;}}
        ck(!a&&b>0&&!xp,"only adult meat and no automated XP");std::cout<<"PASS actual young=0 adult="<<b<<" pork, XP=0.\n";return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh root");World_Settings s;s.name="Age loot";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,6,z,B::Stone);
    if(mode=="seed")for(int x0:{7,17})for(int x=x0;x<=x0+3;++x)for(int z=7;z<=9;++z){
        if(x==x0+3||z==7||z==9)g.set(x,7,z,B::Stone);g.set(x,8,z,B::Stone);
    }
    ck(f.save_chunk(0,0,0,key,g)&&f.flush_chunks(key),"floor");
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"loaded");
    if(mode=="seed"){
        for(int x:{7,17}){ck(w.set_block_world(x,7,8,B::Copper_Dispenser,1),"real dispenser");auto* e=w.get_block_entity(x,7,8);ck(e,"dispenser owner");e->slots[0]={B::Arrow,1};}
        ck(w.save_all(),"dispenser save");std::ofstream out(root/"wild_mobs_superflat.txt");out<<W::magic<<'\n';W::write(out,record(0,true,{9.5f,7,8.5f},"Young pig"));W::write(out,record(0,false,{19.5f,7,8.5f},"Adult pig"));ck(bool(out),"seed actors");return 0;
    }
    native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
