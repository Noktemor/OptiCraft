// Run against the complete release objects, from the build's assets directory.
// python3 tools/link_mesh_fixture.py BUILD OUT tests/integration/mule_native.cpp
// (cd BUILD && ./mule_native ./fresh-mule-world)
// The last argument must be a new disposable folder, not a saved world.
#include "entities/items/Dropped_Item.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Owned_Animal_Save.h"
#include "mobs/Wild_Mob_Save.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Container_Session.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace fs=std::filesystem;
using namespace std::chrono_literals;
using B=Block_Types;
constexpr float step=.05f;
constexpr glm::vec3 center{8.5f,8.f,8.5f};
constexpr glm::vec3 horse_pos{7.80f,8.f,8.5f}, donkey_pos{9.20f,8.f,8.5f};
constexpr auto hot=Inventory::k_panel_hotbar_start;
constexpr unsigned mule_kind=2;
auto no_obstacle=[](const glm::vec3&){return false;};
void ck(bool assertion,const char* failure){if(!assertion)throw std::runtime_error(failure);}
std::string read(const fs::path& file){std::ifstream in(file);ck(bool(in),"read emitted checkpoint");return {std::istreambuf_iterator<char>(in),{}};}
void write(const fs::path& file,const std::string& data){std::ofstream out(file);out<<data;out.close();ck(bool(out),"write emitted checkpoint");}
std::string pets(const Mobs_Update& mobs){std::ostringstream out;mobs.save_pets(out);ck(bool(out),"serialize owned");return out.str();}
std::string wild(const Mobs_Update& mobs){std::ostringstream out;mobs.save_wild(out);ck(bool(out),"serialize wild");return out.str();}
std::vector<Horse_Save::Record> owned(const Mobs_Update& mobs){
    std::istringstream in(pets(mobs));std::vector<Horse_Save::Record> rows;
    ck(Owned_Animal_Save::read_all(in,[](const auto&){},[&](const auto& r){rows.push_back(r);}),"decode real owned records");
    return rows;
}
std::vector<Wild_Mob_Save::Record> mules(const Mobs_Update& mobs){
    std::istringstream in(wild(mobs));Wild_Mob_Save::Store store;store.load(in);
    std::vector<Wild_Mob_Save::Record> rows;
    store.each([&](const auto& r){if(r.group==Wild_Mob_Save::Group::Horse&&r.kind==mule_kind)rows.push_back(r);});
    return rows;
}
Wild_Mob_Save::Record single(const Mobs_Update& mobs){const auto rows=mules(mobs);ck(rows.size()==1,"exactly one wild/sleeping mule foal");return rows.front();}
void restore(Mobs_Update& mobs,const std::string& p,const std::string& w={}){
    std::istringstream pi(p),wi(w);ck(mobs.load_pets(pi),"restore owned parents through normal owner");
    if(!w.empty())mobs.load_wild(wi);
}
Mob_Result click(Mobs_Update& mobs,Chunk_Manager& world,Dropped_Item_Manager& drops,Inventory& bag,
                 Mob_Player_View view,glm::vec3 location,std::string_view name,bool sneak=false){
    std::string tried;
    for(auto offset:{glm::vec3(0,0,2.2f),glm::vec3(2.2f,0,0),glm::vec3(0,0,-2.2f),glm::vec3(-2.2f,0,0),
                     glm::vec3(1.1f,0,1.1f),glm::vec3(-1.1f,0,1.1f),glm::vec3(-1.1f,0,-1.1f),glm::vec3(1.1f,0,-1.1f),
                     glm::vec3(0,1.6f,.6f)}){
        for(float h:{.82f,1.32f,.45f,.27f}){
            const auto eye=location+offset+glm::vec3(0,h,0);
            const auto ray=glm::normalize(-offset);
            if(mobs.aim(eye,ray,3.f)<0.f)continue;
            const auto info=mobs.debug_target_lines();
            for(const auto& line:info)if(line.starts_with("Target: "))tried+=line+", ";
            const auto custom=mobs.target_name_label();
            if((!custom||custom->text!=name)&&std::ranges::none_of(info,[&](const auto& line){return line.starts_with("Target: ")&&line.find(name)!=std::string::npos;}))continue;
            Mob_Interact_Input input;view.position=location+offset;view.sneaking=sneak;
            input.eye=eye;input.look_dir=ray;input.block_targets_entity=true;input.right_click=true;
            input.survival=true;input.inventory=&bag;input.player=view;input.world=&world;input.blocked=no_obstacle;
            input.held_stack=bag.get_selected_stack();input.held_block=input.held_stack.type;
            return mobs.interact(input,drops);
        }
    }
    throw std::runtime_error("normal aim did not reach expected actor: "+std::string(name)+" saw "+tried);
}
void exercise(Chunk_Manager& w,const fs::path& path){
    Mob_Player_View player;player.position=center+glm::vec3(0,0,3);player.overworld=false;player.survival=true;player.spawn_radius=6;
    Inventory bag;bag.set_mode(Game_Mode::Survival);Dropped_Item_Manager drops;
    auto* hand=bag.get_panel_slot_mutable(hot);
    const auto golden=B::Golden_Carrot;
    Horse_Save::Record h,d;h.position=horse_pos;d.position=donkey_pos;h.hp=d.hp=15;
    h.custom_name="Test Mare";d.custom_name="Test Donkey";d.donkey=true;
    std::ostringstream initial;initial<<Pet_Save::magic<<'\n';Horse_Save::write(initial,h);Horse_Save::write(initial,d);
    ck(bool(initial),"author only two tamed parent fixtures");
    auto tick=[&](Mobs_Update& mobs,Mob_Player_View view){return mobs.update_tick(step,view,w,drops);};
    {
        Mobs_Update mobs;restore(mobs,initial.str());
        *hand={golden,5};
        click(mobs,w,drops,bag,player,horse_pos,"Test Mare");
        ck(hand->count==4,"normal survival RMB consumes exactly one golden carrot for tamed horse");
        click(mobs,w,drops,bag,player,horse_pos,"Test Mare");
        ck(hand->count==4,"repeated food click does not consume in love");
        tick(mobs,player);ck(mules(mobs).empty(),"no birth with only one parent fed");
        click(mobs,w,drops,bag,player,donkey_pos,"Test Donkey");
        ck(hand->count==3,"normal survival RMB consumes exactly one golden carrot for tamed donkey");
        for(int i=0;i<80&&mules(mobs).empty();++i){
            tick(mobs,player);
            if(mules(mobs).empty())mobs.update_frame(step,player,no_obstacle,w,&drops);
        }
        if(mules(mobs).empty()){
            std::cerr<<"world birth cells "<<unsigned(w.get_block_world(8,7,8))<<' '
                     <<unsigned(w.get_block_world(8,8,8))<<" owned:\n"<<pets(mobs)<<"wild:\n"<<wild(mobs);
        }
        const auto birth_xp=[&]{unsigned count=0;for(const auto& item:drops.get_items())if(item.stack.type==B::Experience_Orb){ck(item.experience>=1&&item.experience<=7,"mule birth XP range");++count;}return count;};
        ck(birth_xp()==1,"one XP orb from admitted mule birth");
        const auto newborn=single(mobs);
        ck(newborn.breeding.is_baby()&&newborn.parent_a==unsigned(golden)&&newborn.parent_b==unsigned(golden),"actual foal via normal breeding owner");
        const auto rows=owned(mobs);
        ck(rows.size()==2&&rows.front().breeding.cooldown_left>0.f&&rows.back().breeding.cooldown_left>0.f,"both parents consume love and receive cooldown");
        click(mobs,w,drops,bag,player,donkey_pos,"Test Donkey");ck(hand->count==3,"cannot duplicate birth during parent cooldown");
        ck(birth_xp()==1,"parent cooldown cannot duplicate XP");
        auto far=player;far.position+=glm::vec3(384,0,0);tick(mobs,far);
        ck(mobs.debug_counts().passive==2,"foal removed from resident actor list into sleeping store");
        write(path/"foal-pets.txt",pets(mobs));write(path/"foal-wild.txt",wild(mobs));
        ck(single(mobs).breeding.grow_left==newborn.breeding.grow_left,"sleeping foal retains exact remaining age");
        std::cout<<"PASS one distinct foal from actual feeding, no repeats/extra consumption, sleeping checkpoint"<<std::endl;
    }
    Mobs_Update reloaded;restore(reloaded,read(path/"foal-pets.txt"),read(path/"foal-wild.txt"));
    const auto sleeping=single(reloaded);
    ck(sleeping.breeding.is_baby()&&reloaded.debug_counts().passive==2,"reopen same owned parents and serialized sleeping foal");
    for(int i=0;i<10;++i)tick(reloaded,player);
    ck(reloaded.debug_counts().passive==3&&single(reloaded).breeding.is_baby(),"returning to resident chunk wakes same foal once");
    std::cout<<"CHECK awake baby mount "<<single(reloaded).position.x<<","<<single(reloaded).position.y<<","<<single(reloaded).position.z<<std::endl;
    *hand={};
    ck(!click(reloaded,w,drops,bag,player,single(reloaded).position,"Mule").riding,"foal rejects normal mount");
    for(int i=0;i<int(std::ceil(sleeping.breeding.grow_left/step))+100;++i)
        reloaded.update_frame(step,player,no_obstacle,w,&drops);
    auto adult=single(reloaded);ck(!adult.breeding.is_baby(),"grow through actual fixed-duration Horse::update frames without altering row");
    std::cout<<"CHECK natural adult "<<adult.position.x<<","<<adult.position.y<<","<<adult.position.z<<std::endl;
    *hand={golden,3};
    click(reloaded,w,drops,bag,player,adult.position,"Mule");
    ck(hand->count==3&&!single(reloaded).breeding.in_love(),"adult sterile mule cannot consume golden carrot in healthy state");
    *hand={B::Chest,2};
    click(reloaded,w,drops,bag,player,adult.position,"Mule");
    ck(hand->count==2&&owned(reloaded).size()==2,"untamed mule cannot attach chest");
    *hand={}; bool tamed=false;unsigned mounts=0;
    for(int attempt=0;attempt<60&&!tamed;++attempt){
        if(!reloaded.is_riding()){
            adult=single(reloaded);
            const auto mounted=click(reloaded,w,drops,bag,player,adult.position,"Mule");
            ck(mounted.set_riding&&mounted.riding,"normal adult mount accepts empty-hand RMB");
            ++mounts;
            player.position=mounted.player_position;
        }
        for(int i=0;i<200&&reloaded.is_riding();++i){
            const auto res=reloaded.update_frame(step,player,no_obstacle,w,&drops);
            if(res.set_player_position)player.position=res.player_position;
            if(i%8==0&&owned(reloaded).size()==3){tamed=true;break;}
        }
        if(owned(reloaded).size()==3)tamed=true;
    }
    ck(tamed&&mules(reloaded).empty(),"normal repeated rider simulation produces owned mule once");
    if(reloaded.is_riding())reloaded.dismount(true,player,no_obstacle);
    auto entries=owned(reloaded);const auto& mule=entries.back();const auto mule_pos=mule.position;
    ck(entries.size()==3&&mule.kind()==Equine::Kind::Mule&&mule.a==golden&&mule.b==golden,"only one tamed mule remains");
    *hand={B::Chest,2};
    ck(click(reloaded,w,drops,bag,player,mule_pos,"Mule").cancel_block_actions&&hand->count==1,"tamed adult attaches exactly one normal chest");
    ck(click(reloaded,w,drops,bag,player,mule_pos,"Mule").cancel_block_actions&&hand->count==1,"tamed adult cannot attach another chest");
    *hand={};
    auto pack=click(reloaded,w,drops,bag,player,mule_pos,"Mule",true).pack_cargo;
    ck(pack&&pack->slots.size()==15&&reloaded.pack_cargo_reachable(pack,mule_pos,w),"actual crouch-open creates 15 reachable slots");
    Container_Session cargo;cargo.open(*pack);Item_Stack named{B::Iron_Helmet,1,7};named.custom_name="Mule freight";named.enchant_mending=1;
    *hand=named;cargo.click_slot(15+hot,bag);cargo.click_slot(6,bag);
    ck(hand->is_empty()&&pack->slots[6].custom_name==named.custom_name&&pack->slots[6].damage==7,"deposit named item in real click session");
    write(path/"adult-pets.txt",pets(reloaded));write(path/"adult-wild.txt",wild(reloaded));
    Mobs_Update check;restore(check,read(path/"adult-pets.txt"),read(path/"adult-wild.txt"));
    const auto owners=owned(check);ck(owners.size()==3&&owners.back().kind()==Equine::Kind::Mule&&mules(check).empty(),"reopened no duplicate or lost mule");
    auto restored=click(check,w,drops,bag,player,owners.back().position,"Mule",true).pack_cargo;
    ck(restored&&restored->slots[6].damage==7&&restored->slots[6].custom_name==named.custom_name&&restored->slots[6].enchant_mending==1,
       "reopened owned pack retains positional item metadata");
    Container_Session extract;extract.open(*restored);extract.click_slot(6,bag);extract.click_slot(15+hot,bag);
    ck(restored->slots[6].is_empty()&&hand->custom_name==named.custom_name&&hand->enchant_mending==1,"actual click recovers same cargo");
    ck(drops.size()==1&&drops.get_items().front().stack.type==B::Experience_Orb&&drops.get_items().front().experience>=1&&drops.get_items().front().experience<=7,"one birth XP orb, no duplicate physical items");
    std::cout<<"PASS actual " << sleeping.breeding.grow_left << " simulated seconds growth, "<<mounts
             <<" normal mount attempts, sterile, 15-slot chest, cargo metadata and restart"<<std::endl;
}
int main(int argc,char** argv)try{
    ck(argc==2,"expected a new disposable path");
    const auto path=fs::absolute(argv[1]);ck(fs::create_directories(path),"refuse existing save path");
    auto& atlases=Atlas_Registry::get_instance();
    ck(atlases.load_all("assets/atlases",false)>0,"atlas");
    fs::create_directory_symlink(fs::absolute("assets"),path/"assets");fs::current_path(path);
    World_File terrain(path/"world.json");World_Settings st;st.dimension="superflat";st.seed=31237;st.generation_algorithm=9;
    ck(terrain.save(st),"isolated world settings");
    auto gen=std::make_shared<World_Generator>("Classic",st.seed,Dimension_Id::Superflat);gen->set_generation_algorithm(9);
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(terrain,gen->get_storage_key());
    w.set_vertical_radius(2);w.set_texture_atlas(*atlases.get_atlas("blocks_main"));
    const auto until=std::chrono::steady_clock::now()+30s;
    while(!w.is_chunk_loaded(0,0,0)&&std::chrono::steady_clock::now()<until){
        w.update_player_position(center.x,center.y,center.z);std::this_thread::sleep_for(8ms);
    }
    ck(w.is_chunk_loaded(0,0,0),"authored pen section");
    for(int x=4;x<=15;++x)for(int z=4;z<=15;++z){
        ck(w.set_block_world(x,7,z,B::Stone),"pen floor");
        for(int y=8;y<=12;++y){
            const auto desired=(x==4||x==15||z==4||z==15)?B::Stone:B::Air;
            if(w.get_block_world(x,y,z)!=desired)ck(w.set_block_world(x,y,z,desired),"clear real pen volume");
        }
    }
    exercise(w,path);return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
