#include "entities/animals/Horse.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Owned_Animal_Save.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "rendering/Horse_Barding_Visual.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "world/chunks/Chunk_Manager.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <thread>
using B=Block_Types;using K=Equine::Kind;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Horse_Save::Record record(const char* name,glm::vec3 pos,K k,bool saddle=false){
    Horse_Save::Record r;r.custom_name=name;r.position=pos;r.hp=20;r.donkey=k==K::Donkey;r.mule=k==K::Mule;r.storm=k==K::Storm;r.saddle=saddle;return r;
}
static std::map<std::string,Horse_Save::Record> read(std::istream& in){
    std::map<std::string,Horse_Save::Record> r;ck(Owned_Animal_Save::read_all(in,[](auto const&){},[&](const Horse_Save::Record& a){r.emplace(a.custom_name,a);}),"owned rows");return r;
}
static auto snapshot(Mobs_Update& m){std::ostringstream out;m.save_pets(out);std::istringstream in(out.str());return read(in);}
static void seed_floor(World_File& f,World_Generator& g,bool scene){
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=6;++y)b.set(x,y,z,B::Stone);
    if(scene){
        // A wide jump stall, front open for a manual equip. Other adult
        // horses live in tight stalls for deterministic dispenser contact.
        for(int a:{17,24})for(int x=a;x<=a+2;++x)for(int z=7;z<=9;++z)for(int h=7;h<=11;++h)if(x==a||x==a+2||z==7||z==9)b.set(x,h,z,B::Stone);
        for(int x=8;x<=12;++x)for(int z=8;z<=13;++z)for(int h=7;h<=10;++h)if(x==8||x==12||z==8)b.set(x,h,z,B::Stone);
    }
    ck(f.save_chunk(0,0,0,g.get_storage_key(),b)&&f.flush_chunks(g.get_storage_key()),"floor");
}
static void native(const std::filesystem::path& root,Chunk_Manager& w){
    for(K k:{K::Horse,K::Donkey,K::Mule}){
        Horse h("Actual saddle",{10.5f,7,10.5f},k);ck(h.load_equine_model(),"model");
        h.restore_tamed(20,0,{},B::Air,B::Air,B::Air);ck(!h.saddled()&&!h.can_control_rider()&&h.mount(),"mount unsaddled");
        Horse_Context context;context.player_position=h.get_position();context.player_alive=true;
        Horse_Ride_Input drive;drive.controls_active=true;drive.throttle=1;drive.wish_dir={0,0,1};drive.jump_held=true;drive.jump=true;
        glm::vec3 start=h.get_position();for(int i=0;i<25;++i){h.update(.05f,w,context,drive);drive.jump=false;}
        drive.jump_held=false;h.update(.05f,w,context,drive);
        ck(glm::distance(h.get_position(),start)<.05f&&h.jump_charge()==0,"no rider locomotion or jump without saddle");
        h.dismount(start+glm::vec3(0,0,2));ck(h.equip_saddle()&&h.can_control_rider()&&!h.equip_saddle()&&h.mount(),"one saddle controls");
        for(int i=0;i<30;++i)h.update(.05f,w,context,drive);
        ck(glm::distance(h.get_position(),start)>1.f,"real acceleration after equipping");
    }
    for(auto kind:{K::Horse,K::Donkey,K::Mule,K::Storm})for(bool saddle:{false,true})for(bool dead:{false,true}){
        auto r=record("codec",{10.5f,7,10.5f},kind,saddle);r.pending_death=dead;if(dead)r.hp=0;
        const bool valid=kind==K::Storm?(!saddle&&!dead):(!dead||saddle);
        std::ostringstream out;Horse_Save::write(out,r);ck(bool(out)==valid,"codec admission");
        if(valid){Horse_Save::Record loaded;std::istringstream in(out.str());ck(Horse_Save::read(in,loaded)&&loaded.saddle==saddle&&loaded.pending_death==dead&&loaded.kind()==kind,"exact saddle roundtrip");}
    }
    {
        auto r=record("combined",{10.5f,7,10.5f},K::Donkey,true);r.hp=0;r.pending_death=true;r.cargo.resize(15);r.cargo[2]={B::Stone,4};
        std::ostringstream out;out<<Pet_Save::magic<<'\n';Horse_Save::write(out,r);std::istringstream in(out.str());Mobs_Update m;ck(m.load_pets(in),"restored pending saddle/pack");
        Dropped_Item_Manager drops;Mob_Player_View v;v.position={10.5f,7,13.5f};v.natural_spawning=false;
        for(int i=0;i<80;++i){m.update_tick(.05f,v,w,drops);m.update_frame(.05f,v,[](glm::vec3){return false;},w,&drops);}
        unsigned saddle=0,chest=0,stone=0;for(auto& d:drops.get_items()){if(d.stack.type==B::Trail_Saddle)saddle+=d.stack.count;if(d.stack.type==B::Chest)chest+=d.stack.count;if(d.stack.type==B::Stone)stone+=d.stack.count;}
        ck(saddle==1&&chest==1&&stone==4&&snapshot(m).empty(),"exact independent death ownership");
    }
    {
        std::ostringstream out;out<<Pet_Save::magic<<'\n';Horse_Save::write(out,record("Hand",{10.5f,7,10.5f},K::Horse));Horse_Save::write(out,record("Dispenser",{20.5f,7,10.5f},K::Donkey));Horse_Save::write(out,record("Storm",{25.5f,7,10.5f},K::Storm));
        std::istringstream in(out.str());Mobs_Update m;ck(m.load_pets(in),"actual owners");Inventory i;i.set_mode(Game_Mode::Survival);Dropped_Item_Manager drops;auto* hand=i.get_panel_slot_mutable(Inventory::k_panel_hotbar_start);
        auto interact=[&](B item,bool sneak){
            ck(m.aim({10.5f,8.2f,13.5f},{0,0,-1},5.f)>=0.f,"actual horse ray");
            Mob_Interact_Input a;a.right_click=true;a.block_targets_entity=true;a.survival=true;a.world=&w;a.inventory=&i;a.held_block=item;a.held_stack=*hand;a.player.sneaking=sneak;a.player.position={10.5f,7,13.5f};return m.interact(a,drops);
        };
        *hand={B::Trail_Saddle,1};hand->custom_name="Named";interact(B::Trail_Saddle,false);ck(hand->count==1&&!snapshot(m).at("Hand").saddle,"metadata refusal");
        *hand={B::Trail_Saddle,1};interact(B::Trail_Saddle,false);ck(hand->is_empty()&&snapshot(m).at("Hand").saddle,"manual commit");
        *hand={B::Shears,1};interact(B::Shears,true);ck(!snapshot(m).at("Hand").saddle&&i.has_resource(B::Trail_Saddle,1),"manual removal returns exactly one");
        Item_Stack gear{B::Trail_Saddle,1};ck(m.equip_mount_gear_in_cell({20,7,10},gear)&&gear.is_empty()&&snapshot(m).at("Dispenser").saddle,"dispenser owner");
        gear={B::Trail_Saddle,1};ck(!m.equip_mount_gear_in_cell({20,7,10},gear)&&!m.equip_mount_gear_in_cell({25,7,10},gear)&&gear.count==1,"repeat and original storm blocked");
        std::vector<Horse_Barding_Visual::Pose> poses;m.append_horse_barding({16,7,10},w,poses);ck(poses.size()==1&&poses[0].saddle,"real rendered saddle pose");
        std::vector<Chunk_Vertex> mesh;Horse_Barding_Visual::append(mesh,poses[0],1.f);ck(mesh.size()==252,"seven textured boxes");
    }
    std::cout<<"PASS 3 ordinary equines, no unsaddled controls, saddled motion, codec, death escrow, hand/dispenser and actual mesh.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");const std::string mode=argv[1];const auto root=std::filesystem::path(argv[2]);World_File f(root/"world.json");auto g=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);g->set_generation_algorithm(9);g->set_hydrology_revision(2);auto key=g->get_storage_key();
    if(mode!="verify"){
        ck(std::filesystem::create_directories(root),"fresh world");World_Settings s;s.name="Equine saddle";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=0;s.has_player_position=true;s.player_x=10.5f;s.player_y=7;s.player_z=13.5f;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);ck(f.save(s),"world");seed_floor(f,*g,mode=="seed");
        if(mode=="seed"){
            std::ofstream out(root/"pets_superflat.txt");out<<Pet_Save::magic<<'\n';Horse_Save::write(out,record("Hand horse",{10.5f,7,10.5f},K::Horse));Horse_Save::write(out,record("Donkey",{18.5f,7,8.5f},K::Donkey));Horse_Save::write(out,record("Mule",{25.5f,7,8.5f},K::Mule));ck(bool(out),"owners");
        }
    }else{
        std::ifstream in(root/"pets_superflat.txt");auto r=read(in);for(auto name:{"Hand horse","Donkey","Mule"})ck(r.at(name).saddle,"three saddles retained");
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(g);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(16,7,13);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(mode=="native"){native(root,w);return 0;}
    for(int x:{17,24})if(mode=="seed"){
        ck(w.set_block_world(x,7,8,B::Copper_Dispenser,1),"dispenser");auto* e=w.get_block_entity(x,7,8);ck(e,"entity");e->slots[0]={B::Trail_Saddle,1};
    }else{const auto* e=w.get_block_entity(x,7,8);ck(e&&e->slots[0].is_empty(),"exact consumed saddle");}
    if(mode=="seed")ck(w.save_all(),"save");else std::cout<<"PASS three saved saddle owners and two empty dispensers.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
