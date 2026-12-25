#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Predation.h"
#include "mobs/Wild_Mob_Save.h"
#include "mobs/Pet_Save.h"
#include "utils/text/Localization.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <map>
using B=Block_Types;using K=Aquatic::Kind;using namespace std::chrono_literals;
namespace W=Wild_Mob_Save;
namespace D=Wild_Predation::Wolf_Defense;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static W::Record wolf(glm::vec3 p,const char* name,bool baby=false){
    W::Record r;r.group=W::Group::Fauna;r.kind=unsigned(K::Wolf);r.position=p;r.hp=Aquatic::get(K::Wolf).hp;r.custom_name=name;
    if(baby)r.pet.baby=Pets::grow_ticks;return r;
}
static auto wild(Mobs_Update& m){
    std::ostringstream out;m.save_wild(out);ck(bool(out),"saved wild");
    std::istringstream in(out.str());W::Store s;s.load(in);std::map<std::string,W::Record> records;
    s.each([&](const auto&r){records[r.custom_name]=r;});return records;
}
enum class Scene{Neutral,Retaliate,Pack,Uncredited,Creative,Baby,Tamed,Wall,Expiry};
static void exercise(Chunk_Manager& chunks,Scene scene){
    const glm::vec3 origin{9.4f,705,9.5f};const glm::vec3 neighbor{11.2f,705,9.6f};
    const bool tamed=scene==Scene::Tamed;
    Mobs_Update mobs;Dropped_Item_Manager drops;
    std::ostringstream seed;seed<<W::magic<<'\n';
    if(!tamed)W::write(seed,wolf(origin,"Target",scene==Scene::Baby));
    if(scene==Scene::Pack||scene==Scene::Tamed||scene==Scene::Baby)W::write(seed,wolf(neighbor,"Pack"));
    std::istringstream input(seed.str());mobs.load_wild(input);
    if(tamed){
        Pet_Save::Record r;r.kind=K::Wolf;r.position=origin;r.health=Aquatic::get(K::Wolf).hp;r.state.tamed=true;r.state.sitting=true;r.custom_name="Target";
        std::ostringstream out;out<<Pet_Save::magic<<'\n';Pet_Save::write(out,r);std::istringstream pet(out.str());ck(mobs.load_pets(pet),"actual tamed wolf owner");
    }
    Mob_Player_View player;player.overworld=true;player.survival=true;player.position=origin+glm::vec3(0,0,1.7f);player.spawn_radius=32;
    auto initial=mobs.update_tick(.05f,player,chunks,drops);
    ck(initial.player_damage==0,"neutral at entry");
    unsigned active=0;mobs.visit_pressure_bodies([&](auto,float){++active;});ck(active>=(scene==Scene::Pack||scene==Scene::Tamed||scene==Scene::Baby?2u:1u),"wolves awake");
    auto records=wild(mobs);
    const glm::vec3 target=tamed?origin:records.at("Target").position;
    player.position=target+glm::vec3(0,0,1.7f);
    const glm::vec3 eye=player.position+glm::vec3(0,1.6f,0);
    const glm::vec3 look=glm::normalize(target+glm::vec3(0,scene==Scene::Baby?.25f:.45f,0)-eye);
    auto aim=[&](){
        ck(mobs.aim(eye,look,4.f)>=0,"actual wolf aim");
        auto label=mobs.target_name_label();ck(label&&label->text=="Target","exact named aim");
    };
    if(scene!=Scene::Neutral){
        aim();
        Mob_Interact_Input hit;hit.player=player;hit.eye=eye;hit.look_dir=look;hit.block_targets_entity=true;hit.left_click=true;
        hit.projectile_damage=scene==Scene::Pack?100.f:1.f;
        hit.survival=scene!=Scene::Creative;hit.player.survival=hit.survival;hit.uncredited_projectile=scene==Scene::Uncredited;
        hit.world=&chunks;
        mobs.interact(hit,drops);
        records=wild(mobs);
        if(scene==Scene::Pack)ck(!records.contains("Target")&&records.contains("Pack"),"source killed and packmate alive");
        else if(!tamed)ck(records.at("Target").hp<Aquatic::get(K::Wolf).hp,"actual credited or test damage landed");
        if(scene==Scene::Retaliate){
            Inventory bag;bag.set_mode(Game_Mode::Survival);ck(bag.add_resource(B::Bone,3)&&bag.get_selected_block()==B::Bone,"bone selected");
            aim();Mob_Interact_Input feed;feed.player=player;feed.eye=eye;feed.look_dir=look;feed.block_targets_entity=true;feed.right_click=true;feed.survival=true;feed.inventory=&bag;
            feed.held_block=B::Bone;feed.held_stack=bag.get_selected_stack();feed.world=&chunks;
            std::string feedback;feed.chat=[&](const std::string& text){feedback=text;};
            ck(mobs.interact(feed,drops).cancel_block_actions&&bag.get_selected_stack().count==3,"angry wolf refuses taming without bone loss");
            ck(feedback=="The wolf is angry.","actual localized refusal");
        }
    }
    if(scene==Scene::Wall)player.position={15.2f,705,9.5f}; // solid closed pen wall x13
    if(scene==Scene::Expiry){
        player.position={28.0f,705,25.5f};
        for(int i=0;i<540;++i){const auto result=mobs.update_tick(.05f,player,chunks,drops);ck(result.player_damage==0,"no far hit while cooling");}
        const auto saved=wild(mobs);ck(saved.contains("Target"),"source retained after cooldown");
        player.position=saved.at("Target").position+glm::vec3(0,0,1.5f);
    }
    const bool expect=scene==Scene::Retaliate||scene==Scene::Pack;
    int damage=0;unsigned hits=0;
    for(unsigned t=0;t<180;++t){
        auto result=mobs.update_tick(.05f,player,chunks,drops);
        damage+=result.player_damage;
        for(const auto& hit:result.player_hits){ck(hit.source.has_value()&&hit.damage==4,"normal contact damage");++hits;}
        if(expect&&hits>=1)break;
        if(!expect)ck(result.player_damage==0,"neutral or blocked wolf did not hurt player");
    }
    ck((damage>0)==expect&&(!expect||hits==1),"retaliation or exact neutral result");
    std::cout<<"PASS actual wolf defense "<<unsigned(scene)<<" damage="<<damage<<" hits="<<hits<<"\n";
}
int main(int argc,char**argv)try{
    ck(D::adult_wild(K::Wolf,false,false)&&!D::adult_wild(K::Wolf,true,false)&&!D::adult_wild(K::Wolf,false,true)&&!D::adult_wild(K::Dog,false,false),"exact wild and adult gate");
    ck(D::nearby({0,0,0},{16,10,0})&&!D::nearby({0,0,0},{16.1f,0,0})&&!D::nearby({0,0,0},{0,10.1f,0}),"pack boundary");
    ck(argc==2&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    ck(Localization::get().set_language("ru")&&tr("mob.wolf_angry")=="Волк рассержен.","Russian compiled localization");
    ck(Localization::get().set_language("en")&&tr("village.trade_locked")!="village.trade_locked","English compiled trade localization");
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"fresh world");
    World_File file(root/"world.json");World_Settings s;s.name="Wolf defense";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    for(int y=1;y<=3;++y)for(int a=6;a<=13;++a){b.set(6,y,a,B::Stone);b.set(13,y,a,B::Stone);b.set(a,y,6,B::Stone);b.set(a,y,13,B::Stone);}
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"resident pen");
    Chunk_Manager chunks(1,false);chunks.set_world_generator(gen);chunks.set_world_storage(file,key);chunks.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));chunks.set_load_radius(1);chunks.set_vertical_radius(1);
    const auto stop=std::chrono::steady_clock::now()+30s;
    while(!chunks.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){chunks.update_player_position(15.5f,705,15.5f);std::this_thread::sleep_for(8ms);}
    ck(chunks.is_chunk_loaded(0,22,0)&&chunks.get_block_world(13,705,10)==B::Stone,"wall resident");
    for(auto scene:{Scene::Neutral,Scene::Retaliate,Scene::Pack,Scene::Uncredited,Scene::Creative,Scene::Baby,Scene::Tamed,Scene::Wall,Scene::Expiry})exercise(chunks,scene);
    std::cout<<"PASS nine actual wolf-defense cases.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
