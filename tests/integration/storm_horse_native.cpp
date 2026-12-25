#include "mobs/Mobs_Update.h"
#include "mobs/Horse_Save.h"
#include "mobs/Owned_Animal_Save.h"
#include "mobs/Wild_Mob_Save.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/crafting/Hay_Bale.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
using B=Block_Types;using K=Hostile_Kind;namespace W=Wild_Mob_Save;using namespace std::chrono_literals;
static void ck(bool b,const char* why){if(!b)throw std::runtime_error(why);}
static std::string pet_snapshot(Mobs_Update& m){std::ostringstream out;m.save_pets(out);ck(bool(out),"save pets");return out.str();}
static auto parse(const std::string& s){
    std::vector<Horse_Save::Record> r;std::istringstream in(s);
    ck(Owned_Animal_Save::read_all(in,[](auto const&){},[&](auto const& h){r.push_back(h);}),"owned parse");return r;
}
static auto pets(Mobs_Update& m){return parse(pet_snapshot(m));}
static void check_mount(const Horse_Save::Record& h){
    ck(h.storm&&h.kind()==Equine::Kind::Storm&&!h.mule&&!h.donkey&&h.hp>0&&
        h.armor==B::Air&&h.cargo.empty()&&!h.breeding.is_baby()&&!h.breeding.in_love()&&h.last==B::Air,"storm mount empty and tamed-format");
}
static void codec(){
    static_assert(Equine::valid(3)&&!Equine::wild_kind(3)&&!Equine::fertile(Equine::Kind::Storm)&&!Equine::carries_pack(Equine::Kind::Storm));
    Horse_Save::Record r;r.position={9.5f,705,9.5f};r.hp=20;r.yaw=90;r.storm=true;r.custom_name="Saved mount";
    std::ostringstream out;Horse_Save::write(out,r);ck(bool(out)&&out.str().find(" storm 0")!=std::string::npos,"new exact suffix");
    Horse_Save::Record restored;std::istringstream in(out.str());ck(Horse_Save::read(in,restored),"roundtrip");check_mount(restored);
    ck(restored.position==r.position&&restored.yaw==r.yaw&&restored.custom_name==r.custom_name,"exact position/name");
    for(int fault=0;fault<7;++fault){
        auto bad=r;
        switch(fault){case 0:bad.mule=true;break;case 1:bad.donkey=true;break;case 2:bad.armor=Horse_Barding::iron;break;
            case 3:bad.cargo.resize(15);break;case 4:bad.breeding.make_baby();break;case 5:bad.pending_death=true;break;case 6:bad.last=B::Wheat;break;}
        std::ostringstream broken;Horse_Save::write(broken,bad);ck(!broken,"invalid combo rejected");
    }
    W::Record wild;wild.kind=3;wild.group=W::Group::Horse;wild.hp=20;wild.position=r.position;
    ck(!W::valid(wild),"no wild storm horse admission");
}
static void seed(Mobs_Update& m,unsigned count){
    std::ostringstream o;o<<W::magic<<'\n';
    for(unsigned i=0;i<count;++i){
        W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(K::StormRider);r.hp=hostile_stats(K::StormRider).max_health;r.tier=2;
        r.position={9.5f+7.f*i,705,9.5f};r.custom_name="Rider"+std::to_string(i);
        W::write(o,r);
    }
    std::istringstream in(o.str());m.load_wild(in);m.set_hostiles_enabled(true);
}
static bool aim_named(Mobs_Update& m,glm::vec3 origin,std::string_view name,Mob_Interact_Input& input){
    for(auto off:{glm::vec3(0,0,2.3f),glm::vec3(2.3f,0,0),glm::vec3(0,0,-2.3f),glm::vec3(-2.3f,0,0)})
        for(float height:{1.4f,1.9f,2.3f,.9f,.55f}){
            const auto eye=origin+off+glm::vec3(0,height,0);const auto ray=glm::normalize(-off);
            if(m.aim(eye,ray,4.f)<0)continue;
            const auto label=m.target_name_label();
            if(!name.empty()&&(!label||label->text!=name))continue;
            input.eye=eye;input.look_dir=ray;input.player.position=origin+off;return true;
        }
    return false;
}
static void kill_rider(Mobs_Update& m,Chunk_Manager& w,Dropped_Item_Manager& d,unsigned i,bool credited,bool survival){
    Mob_Interact_Input input;input.player.overworld=false;input.player.survival=survival;input.survival=survival;
    input.world=&w;input.projectile_damage=1000;input.left_click=true;input.block_targets_entity=true;input.uncredited_projectile=!credited;
    ck(aim_named(m,{9.5f+7.f*i,705,9.5f},"Rider"+std::to_string(i),input),"actual composite rider aim");
    m.interact(input,d);
}
static Mob_Result horse_click(Mobs_Update& m,Chunk_Manager& w,Dropped_Item_Manager& d,Inventory& bag,glm::vec3 origin,std::string_view name,B held){
    *bag.get_panel_slot_mutable(Inventory::k_panel_hotbar_start)=held==B::Air?Item_Stack{}:Item_Stack{held,1};
    Mob_Interact_Input in;in.player.overworld=false;in.player.survival=true;in.survival=true;in.world=&w;in.inventory=&bag;in.right_click=true;in.block_targets_entity=true;
    in.held_block=held;in.held_stack=bag.get_selected_stack();in.blocked=[](auto){return false;};
    ck(aim_named(m,origin,name,in),"actual horse aim");
    return m.interact(in,d);
}
static void verify_released(Mobs_Update& m){
    auto owned=pets(m);ck(owned.size()==2,"two rescued originals, not duplicates");for(auto& h:owned)check_mount(h);
    ck(glm::distance(owned[0].position,owned[1].position)>5.f,"two different source riders");
}
static void exercise(Chunk_Manager& w){
    Mobs_Update m;Dropped_Item_Manager d;Mob_Player_View p;p.position={13.5f,705,12.9f};p.overworld=false;p.survival=false;p.night=true;
    seed(m,2);m.update_tick(.05f,p,w,d);ck(m.debug_counts().hostile==2,"two loaded storm riders");
    kill_rider(m,w,d,0,true,true);ck(m.debug_counts().hostile==1&&pets(m).size()==1,"first owned mount in lethal commit");
    kill_rider(m,w,d,1,true,true);ck(m.debug_counts().hostile==0,"both defeated");verify_released(m);
    unsigned shards=0;for(auto& drop:d.get_items())if(drop.stack.type==B::Glow_Shard)shards+=drop.stack.count;
    ck(shards==2,"existing ordinary reward unchanged");
    for(int i=0;i<10;++i)m.update_tick(.05f,p,w,d);verify_released(m);
    const auto save=pet_snapshot(m);
    {std::ostringstream out;m.save_wild(out);std::istringstream in(out.str());W::Store wild;wild.load(in);
     unsigned count=0;wild.each([&](auto& r){if(r.kind==unsigned(K::StormRider)&&r.group==W::Group::Hostile)++count;});ck(count==0,"dead riders not saved");}
    Mobs_Update reopened;std::istringstream in(save);ck(reopened.load_pets(in),"reload two actual owners");verify_released(reopened);
    // Give a test-only name to one saved owner, retaining the actual position
    // from the rider kill, for deterministic raycast checks.
    auto rec=pets(reopened);rec[0].custom_name="Ride me";rec[1].custom_name="Other mount";
    std::ostringstream named;named<<Pet_Save::magic<<'\n';for(auto& h:rec)Horse_Save::write(named,h);
    Mobs_Update ride;std::istringstream ni(named.str());ck(ride.load_pets(ni),"reload named owners");
    Inventory bag;bag.set_mode(Game_Mode::Survival);
    for(auto food:{B::Wheat,Hay_Bale::block,B::Golden_Carrot}){
        const auto result=horse_click(ride,w,d,bag,rec[0].position,"Ride me",food);
        ck(result.cancel_block_actions&&bag.get_selected_stack().count==1&&!ride.is_riding(),"ordinary food refused free");
    }
    auto bard=horse_click(ride,w,d,bag,rec[0].position,"Ride me",Horse_Barding::iron);
    ck(bard.cancel_block_actions&&bag.get_selected_stack().count==1&&!ride.is_riding(),"barding rejected without debit");
    auto r=horse_click(ride,w,d,bag,rec[0].position,"Ride me",B::Air);ck(r.set_riding&&r.riding&&ride.is_riding(),"immediate owned mount, no saddle");
    p.position=r.player_position;p.survival=true;
    Horse_Ride_Input drive;drive.wish_dir={0,0,1};drive.throttle=1;
    const auto start=p.position;
    for(int i=0;i<35;++i){ride.set_ride_input(drive);r=ride.update_frame(.05f,p,[](auto){return false;},w,&d);if(r.set_player_position)p.position=r.player_position;}
    ck(ride.is_riding()&&glm::distance(start,p.position)>1.5f,"normal physical riding");
    r=ride.dismount(true,p,[](auto){return false;},&w);ck(r.set_riding&&!r.riding&&!ride.is_riding(),"ordinary dismount");
    auto companions=ride.take_portal_companions(p.position,40.f);ck(pets(ride).empty(),"portal source owners removed");
    Mobs_Update destination;ck(destination.place_portal_companions(companions,{19.5f,705,20.5f},w),"portal actual owner transfer");
    auto transferred=pets(destination);ck(transferred.size()==2,"portal two exact owners");
    for(auto& mount:transferred)check_mount(mount);
    std::cout<<"PASS two rider rewards, existing loot, no duplicate, save/reload, food/barding controls, riding and portal.\n";
    for(bool survival:{false,true}){
        Mobs_Update control;Dropped_Item_Manager drops;seed(control,1);p.position={9.5f,705,12.5f};p.survival=false;
        control.update_tick(.05f,p,w,drops);
        kill_rider(control,w,drops,0,!survival,survival);
        ck(control.debug_counts().hostile==0&&pets(control).empty(),"Creative or uncredited death no rescued mount");
    }
    std::cout<<"PASS Creative and uncredited controls.\n";
    // A low-health rider striking the player once can be defeated by
    // ordinary credited retaliation; the same death admission owns the mount.
    {
        Mobs_Update reflected;Dropped_Item_Manager rewards;
        W::Record rider;rider.group=W::Group::Hostile;rider.kind=unsigned(K::StormRider);rider.tier=2;rider.hp=1;rider.position={9.5f,705,9.5f};rider.custom_name="Retaliation";
        std::ostringstream out;out<<W::magic<<'\n';W::write(out,rider);std::istringstream in(out.str());reflected.load_wild(in);reflected.set_hostiles_enabled(true);
        Mob_Player_View v;v.position={9.5f,705,11.f};v.survival=true;v.overworld=false;v.night=true;
        std::uint64_t contact=0;
        for(int tick=0;tick<100&&!contact;++tick){
            auto outcome=reflected.update_tick(.05f,v,w,rewards);
            for(auto& hit:outcome.player_hits)if(hit.body_contact){contact=hit.body_contact;break;}
        }
        ck(contact!=0,"actual rider body contact");
        auto r=reflected.retaliate_body_melee(contact,3,v.position,rewards);
        ck(r&&r->killed&&pets(reflected).size()==1,"credited retaliation rescued exact mount");
        ck(!reflected.retaliate_body_melee(contact,3,v.position,rewards)&&pets(reflected).size()==1,"repeat contact cannot duplicate");
    }
    std::cout<<"PASS actual rider retaliation and repeated contact control.\n";
}
static void seed_visual(const std::filesystem::path& root){
    ck(std::filesystem::create_directories(root),"fresh fixture");
    World_Settings s;s.name="Storm horse workshop";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.has_player_position=true;s.player_x=9.5f;s.player_y=8.f;s.player_z=13.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Superflat);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<7;++y)c.set(x,y,z,B::Stone);
    c.set(9,7,13,B::Stone);
    ck(file.save_chunk(0,0,0,g.get_storage_key(),c)&&file.flush_chunks(g.get_storage_key()),"floor");
    Horse_Save::Record h;h.position={9.5f,7,9.5f};h.hp=20;h.yaw=0;h.storm=true;h.custom_name="Rescued mount";
    std::ofstream out(root/"pets_superflat.txt");out<<Pet_Save::magic<<'\n';Horse_Save::write(out,h);ck(bool(out),"seed original rescued horse");
    std::cout<<"PASS visual storm mount fixture.\n";
}
static void verify_visual(const std::filesystem::path& root){
    std::ifstream f(root/"pets_superflat.txt");ck(bool(f),"checkpoint pets");
    auto r=parse(std::string(std::istreambuf_iterator<char>(f),{}));
    ck(r.size()==2,"one original and one commanded storm mount");
    bool named=false;for(auto& h:r){check_mount(h);named|=h.custom_name=="Rescued mount";}ck(named,"named original retained");
    std::cout<<"PASS two saved named/commanded mounts.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::filesystem::path root=argv[2];std::string mode=argv[1];
    if(mode=="seed"){seed_visual(root);return 0;}if(mode=="verify"){verify_visual(root);return 0;}
    codec();ck(std::filesystem::create_directory(root),"fresh native world");
    World_File file(root/"world.json");World_Settings s;s.name="Storm horse test";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";ck(file.save(s),"settings");
    auto g=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);g->set_generation_algorithm(9);g->set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    ck(file.save_chunk(0,22,0,g->get_storage_key(),c)&&file.flush_chunks(g->get_storage_key()),"floor");
    Chunk_Manager w(1,false);w.set_world_generator(g);w.set_world_storage(file,g->get_storage_key());w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto until=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<until){w.update_player_position(10,705,10);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,22,0),"resident");
    exercise(w);std::cout<<"PASS stage665 native storm horse systems.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
