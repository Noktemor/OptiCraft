// Actual simulation owner and ordinary RMB mounting, with no rendering context.
#include "mobs/Mobs_Update.h"
#include "mobs/Owned_Animal_Save.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <thread>
using B=Block_Types;
using namespace std::chrono_literals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static auto no_obstacle=[](const glm::vec3&){return false;};
static Mob_Result mount(Mobs_Update& mobs,Chunk_Manager& chunks,Dropped_Item_Manager& drops,Inventory& bag,Mob_Player_View view,glm::vec3 target,std::string_view name){
    for(auto offset:{glm::vec3(0,0,2.2f),glm::vec3(2.2f,0,0),glm::vec3(0,0,-2.2f),glm::vec3(-2.2f,0,0)})
        for(float y:{.4f,.8f,1.3f}){
            auto eye=target+offset+glm::vec3(0,y,0),ray=glm::normalize(-offset);
            if(mobs.aim(eye,ray,3.f)<0)continue;
            const auto tag=mobs.target_name_label();if(!tag||tag->text!=name)continue;
            Mob_Interact_Input in;view.position=target+offset;in.eye=eye;in.look_dir=ray;in.player=view;
            in.block_targets_entity=true;in.right_click=true;in.survival=true;in.inventory=&bag;in.world=&chunks;in.blocked=no_obstacle;
            return mobs.interact(in,drops);
        }
    throw std::runtime_error("could not aim mounted fixture");
}
static float pig_hp(Mobs_Update& mobs){
    std::ostringstream out;mobs.save_wild(out);std::istringstream in(out.str());Wild_Mob_Save::Store s;s.load(in);
    float hp=-1;s.each([&](const auto&r){if(r.custom_name=="Mounted pig")hp=r.hp;});return hp;
}
static float horse_hp(Mobs_Update& mobs){
    std::ostringstream out;mobs.save_pets(out);std::istringstream in(out.str());float hp=-1;
    ck(Owned_Animal_Save::read_all(in,[](const auto&){},[&](const auto&r){if(r.custom_name=="Mounted horse")hp=r.hp;}),"owned decode");return hp;
}
static int count(Dropped_Item_Manager& drops,B type){
    int qty=0;for(const auto& d:drops.get_items())if(d.stack.type==type)qty+=d.stack.count;return qty;
}
static void exercise(Chunk_Manager& chunks,bool pig,bool lethal){
    Mobs_Update mobs;Dropped_Item_Manager drops;Inventory bag;bag.set_mode(Game_Mode::Survival);
    Mob_Player_View player;player.overworld=false;player.survival=true;player.spawn_radius=6;
    glm::vec3 at{8.5f,pig?(lethal?21.f:12.f):(lethal?22.f:16.f),8.5f};
    player.position=at+glm::vec3(0,0,2);
    if(pig){
        std::ostringstream out;out<<Wild_Mob_Save::v11_magic<<'\n';Wild_Mob_Save::Record r;r.group=Wild_Mob_Save::Group::Pig;r.hp=10;r.position=at;r.custom_name="Mounted pig";r.pig_saddle=Wild_Mob_Save::Pig_Saddle::Worn;Wild_Mob_Save::write(out,r,11);
        std::istringstream in(out.str());mobs.load_wild(in);
        mobs.update_tick(.05f,player,chunks,drops);
    }else{
        std::ostringstream out;out<<Pet_Save::magic<<'\n';Horse_Save::Record r;r.position=at;r.hp=20;r.custom_name="Mounted horse";r.armor=Horse_Barding::iron;Horse_Save::write(out,r);
        std::istringstream in(out.str());ck(mobs.load_pets(in),"owned horse spawn");
    }
    auto result=mount(mobs,chunks,drops,bag,player,at,pig?"Mounted pig":"Mounted horse");
    ck(result.set_riding&&result.riding&&mobs.is_riding(),"normal mount owner accepted");
    player.position=result.player_position;
    bool released=false;
    for(int i=0;i<80;++i){
        result=mobs.update_frame(.05f,player,no_obstacle,chunks,&drops);
        if(result.set_player_position)player.position=result.player_position;
        released|=result.set_riding&&!result.riding;
        mobs.update_tick(.05f,player,chunks,drops);
    }
    if(lethal){
        ck(released&&!mobs.is_riding(),"lethal landing owner forcibly dismounted");
        ck(count(drops,pig?B::Trail_Saddle:Horse_Barding::iron)==1,"one returned saddle/barding");
        ck((pig?pig_hp(mobs):horse_hp(mobs))<0,"dead mount not reserialized");
    }else{
        const float hp=pig?pig_hp(mobs):horse_hp(mobs);
        if(hp!=(pig?4.f:6.f))std::cerr<<"mounted "<<(pig?"pig":"horse")<<" hp "<<hp<<" y="<<player.position.y<<'\n';
        ck(hp==(pig?4.f:6.f)&&mobs.is_riding()&&!released,"nonlethal expected damage and rider stays");
        ck(count(drops,pig?B::Trail_Saddle:Horse_Barding::iron)==0,"living mount retains gear");
    }
    std::cout<<"PASS mounted "<<(pig?"pig ":"horse ")<<(lethal?"lethal dismount & exact recovery":"nonlethal health & retained gear")<<"\n";
}
int main(int argc,char**argv)try{
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"fresh fixture");
    World_File file(root/"world.json");World_Settings s;s.name="Mount descent";s.seed=12345;s.generation_algorithm=9;ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",12345,Dimension_Id::Overworld);gen->set_generation_algorithm(9);
    Chunk_Block_Grid blocks;for(int x=0;x<32;++x)for(int z=0;z<32;++z)blocks.set(x,5,z,B::Stone);
    ck(file.save_chunk(0,0,0,gen->get_storage_key(),blocks)&&file.flush_chunks(gen->get_storage_key()),"resident test floor");
    Chunk_Manager chunks(1,false);chunks.set_world_generator(gen);chunks.set_world_storage(file,gen->get_storage_key());chunks.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));chunks.set_load_radius(1);chunks.set_vertical_radius(1);
    const auto stop=std::chrono::steady_clock::now()+30s;
    while(!chunks.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<stop){chunks.update_player_position(8.5f,16.f,8.5f);std::this_thread::sleep_for(8ms);}
    ck(chunks.is_chunk_loaded(0,0,0)&&chunks.get_block_world(8,5,8)==B::Stone,"loaded floor");
    for(bool pig:{true,false})for(bool lethal:{false,true})exercise(chunks,pig,lethal);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
