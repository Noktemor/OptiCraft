// Real production owner / interaction / pet + physical-item persistence test.
// From OptiCraft root after CMake + Ninja with an exported compile database:
//   python3 tools/link_mesh_fixture.py build build/pack_donkey_native tests/integration/pack_donkey_native.cpp
//   (cd build && ./pack_donkey_native ./pack-donkey-disposable)
// Pass a new directory. Optional --spawn adds the authored grassland spawn check.
// Writes (including initial preset migration) stay in that directory.
#include "entities/animals/Horse.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "mobs/Horse_Save.h"
#include "mobs/Mobs_Update.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Container_Session.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <new>
#include <sstream>
#include <stdexcept>
#include <thread>
using namespace std::chrono_literals;
using B=Block_Types;using E=Block_Entity_Type;
static constexpr glm::vec3 site{8.5f,32.f,11.5f};
static thread_local bool reject_drop_reserve=false;
static thread_local unsigned matching_reserves=0,rejected=0;
void* operator new(std::size_t n){
    // prepare_mob_rewards first reserves the 16-slot temporary batch, then
    // reserves the empty active queue (minimum 16). Fail only the latter.
    if(reject_drop_reserve&&n==16*sizeof(Dropped_Item)&&++matching_reserves==2){
        ++rejected;throw std::bad_alloc{};
    }
    if(auto* p=std::malloc(n?n:1))return p;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p)noexcept{std::free(p);}
void operator delete[](void* p)noexcept{std::free(p);}
void operator delete(void* p,std::size_t)noexcept{std::free(p);}
void operator delete[](void* p,std::size_t)noexcept{std::free(p);}
static void ck(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
static bool same_fixture_stack(const Item_Stack& a,const Item_Stack& b){return a.count==b.count&&Item_Stack_Transfer::same(a,b);}
static auto load_single(const Horse_Save::Record& r,Mobs_Update& mobs){
    std::ostringstream p;p<<"OC_PETS_1\n";Horse_Save::write(p,r);
    ck(bool(p),"serialize fixture row");std::istringstream in(p.str());ck(mobs.load_pets(in),"load fixture row through pet owner");
}
static std::optional<Horse_Save::Record> saved(const Mobs_Update& mobs){
    std::ostringstream out;mobs.save_pets(out);ck(bool(out),"write owned pets");
    std::istringstream in(out.str());std::string header;std::getline(in,header);ck(header=="OC_PETS_1","owned save schema");
    if(in.peek()==std::char_traits<char>::eof())return {};
    Horse_Save::Record row;ck(Horse_Save::read(in,row)&&in.peek()==std::char_traits<char>::eof(),"one exact owned record");
    return row;
}
static void save_both(const std::filesystem::path& dir,const Mobs_Update& mobs,const Dropped_Item_Manager& drops){
    std::filesystem::create_directories(dir);
    std::ofstream p(dir/"pets.txt");mobs.save_pets(p);p.close();ck(bool(p),"disk pets write");
    std::ofstream d(dir/"drops.txt");drops.save(d);d.close();ck(bool(d),"disk item write");
}
static void load_both(const std::filesystem::path& dir,Mobs_Update& mobs,Dropped_Item_Manager& drops){
    std::ifstream p(dir/"pets.txt"),d(dir/"drops.txt");
    ck(p&&mobs.load_pets(p),"disk pets read");ck(d&&drops.load_streaming(d),"disk item read");
}
static bool resident(const Chunk_Manager& w,glm::vec3 p){
    const auto c=w.get_chunk_coords_for_world(int(p.x),int(p.y),int(p.z));return w.is_chunk_loaded(c.x,c.y,c.z);
}
static void until(Chunk_Manager& w,glm::vec3 p,auto ready){
    for(int i=0;i<3000;++i){w.update_player_position(p.x,p.y,p.z);if(ready())return;std::this_thread::sleep_for(5ms);}
    throw std::runtime_error("residency timeout");
}
static void expect_batch(const Dropped_Item_Manager& drops,const Item_Stack& named,const Item_Stack& book){
    ck(drops.size()==4&&drops.get_items().size()==4,"expect one chest and three occupied slot drops");
    unsigned c=0,s=0,h=0,b=0;
    for(const auto& d:drops.get_items()){
        ck(!d.thrown&&!d.collecting&&!d.experience&&glm::length(d.position-site)<2,"normal physical drops only");
        if(d.stack.type==B::Chest)c+=d.stack.count;
        if(d.stack.type==B::Stone)s+=d.stack.count;
        if(same_fixture_stack(d.stack,named))++h;
        if(same_fixture_stack(d.stack,book))++b;
    }
    ck(c==1&&s==11&&h==1&&b==1,"count and metadata of initial cargo and shell");
}
static void check_equines(){
    Horse wild{"Wild donkey",site,true},baby{"Young donkey",site,true},adult{"Adult donkey",site,true},
          ridden{"Ridden donkey",site,true},horse{"Horse",site};
    Breeding_State young;young.grow_left=30.f;
    baby.restore_tamed(15,0,young,B::Air,B::Air,B::Air);
    for(auto* e:{&adult,&ridden,&horse})e->restore_tamed(15,0,{},B::Air,B::Air,B::Air);
    ck(!wild.attach_pack()&&!baby.attach_pack()&&!horse.attach_pack(),"chest only on tamed adult donkey");
    ck(ridden.mount()&&!ridden.attach_pack(),"ridden donkey cannot attach new cargo");
    ck(adult.attach_pack()&&!adult.attach_pack()&&adult.pack_cargo()&&adult.pack_cargo()->type==E::Pack_Donkey&&
       adult.pack_cargo()->slots.size()==15,"attach exactly one 15-slot pack");
    ck(!adult.equip_barding(Horse_Barding::iron)&&horse.equip_barding(Horse_Barding::iron),"horse-only protection");
    adult.take_damage(5,site-glm::vec3(1,0,0));horse.take_damage(5,site-glm::vec3(1,0,0));
    ck(std::abs(adult.get_health()-10)<.0001f&&std::abs(horse.get_health()-11)<.0001f,"unchanged horse armor damage; donkey unarmored");
    std::cout<<"PASS actual adult/tamed/unridden attach gates and legacy horse-only barding/damage"<<std::endl;
}
static void check_natural_spawn(Chunk_Manager& w){
    // Feet are exactly on a vertical section seam: the supporting y=31
    // section can finish later than the already-resident y=32 spawn section.
    until(w,site,[&]{return resident(w,site)&&resident(w,site-glm::vec3(0,1,0));});
    const auto author=[&](int x,int y,int z,B t){
        until(w,site,[&]{return w.get_block_world(x,y,z)==t||w.set_block_world(x,y,z,t);});
    };
    for(int z=8;z<=14;++z)for(int x=5;x<=11;++x){
        author(x,31,z,B::Grass);
        for(int y:{32,33})author(x,y,z,B::Air);
    }
    ck(w.world_generator()->try_biome_id(8,31,11)==Biome_Id::Plains,"authored plains biome");
    Mobs_Update mobs;Dropped_Item_Manager drops;mobs.set_hostiles_enabled(false);
    Mob_Player_View view;view.position=site;view.overworld=true;view.spawn_radius=2;
    mobs.update_tick(.05f,view,w,drops); // feeds the ordinary spawn radius into the frame path
    for(int i=0;i<20;++i)mobs.update_frame(0.f,view,[](glm::vec3){return false;},w,&drops);
    std::ostringstream snap;mobs.save_wild(snap);ck(bool(snap),"write wild records");
    std::istringstream lines(snap.str());std::string header,line;std::getline(lines,header);
    ck(header==Wild_Mob_Save::v9_magic||header==Wild_Mob_Save::magic,"wild snapshot version");
    const int version=header==Wild_Mob_Save::v9_magic?9:10;
    unsigned h=0,d=0;
    while(std::getline(lines,line)){
        std::istringstream in(line);Wild_Mob_Save::Record record;
        ck(Wild_Mob_Save::read(in,record,version),"valid authored wild snapshot");
        if(record.group!=Wild_Mob_Save::Group::Horse)continue;
        if(record.kind==0)++h;else if(record.kind==1)++d;
    }
    ck(h==2&&d==1,"normal local quota does not trade one of the original horses for a donkey");
    std::cout<<"PASS natural authored grassland quota: two regular horses plus one wild donkey"<<std::endl;
}
int main(int argc,char** argv)try{
    ck(argc==2||(argc==3&&std::string_view(argv[2])=="--spawn"),"expected unused path and optional --spawn");
    auto& ar=Atlas_Registry::get_instance();ck(ar.load_all("assets/atlases",false)>0,"assets");
    const auto* atlas=ar.get_atlas("blocks_main");ck(atlas!=nullptr,"block atlas");
    auto path=std::filesystem::absolute(argv[1]);ck(!std::filesystem::exists(path),"refuse existing path");
    std::filesystem::create_directories(path);
    const auto assets=std::filesystem::absolute("assets");
    std::error_code ec;std::filesystem::create_directory_symlink(assets,path/"assets",ec);
    if(ec)std::filesystem::copy(assets,path/"assets",std::filesystem::copy_options::recursive);
    std::filesystem::current_path(path);
    check_equines();
    World_File terrain(path/"world.json");World_Settings cfg;cfg.dimension="superflat";cfg.seed=31237;cfg.generation_algorithm=9;
    ck(terrain.save(cfg),"fixture settings");
    auto gen=std::make_shared<World_Generator>("Classic",cfg.seed,Dimension_Id::Superflat);gen->set_generation_algorithm(9);
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(terrain,gen->get_storage_key());w.set_texture_atlas(*atlas);w.set_vertical_radius(2);
    Mob_Player_View p;p.position=site+glm::vec3(0,0,2);p.overworld=false;p.survival=true;p.sneaking=true;
    const auto blocked=[](const glm::vec3&){return false;};
    Item_Stack named{B::Iron_Helmet,1,7};named.custom_name="Ferry Gear";named.enchant_deep_breath=3;named.enchant_mending=1;
    Item_Stack book{k_signed_book,1};
    const auto payload=Player_Book::encode({"Cargo ledger",{"Water cove","Cave camp"}});
    ck(bool(payload),"book fixture");book.book=std::make_shared<const std::string>(*payload);
    Horse_Save::Record live;live.donkey=true;live.position=site;live.hp=15;live.custom_name="Packy";
    until(w,site,[&]{return resident(w,site);});
    {
        Mobs_Update mobs;Dropped_Item_Manager drops;Inventory bag;bag.set_mode(Game_Mode::Survival);
        load_single(live,mobs);
        constexpr auto hot=Inventory::k_panel_hotbar_start;
        *bag.get_panel_slot_mutable(hot)={B::Chest,1};
        Mob_Interact_Input input;input.eye=p.position+glm::vec3(0,1.1f,0);input.look_dir={0,0,-1};
        input.block_targets_entity=true;input.right_click=true;input.survival=true;input.inventory=&bag;input.player=p;input.blocked=blocked;
        input.world=&w;input.held_stack=bag.get_selected_stack();input.held_block=input.held_stack.type;
        ck(mobs.aim(input.eye,input.look_dir,4.f)>=0,"actual ray needs target donor");
        const auto attach=mobs.interact(input,drops);
        ck(attach.cancel_block_actions&&bag.get_selected_stack().is_empty()&&drops.size()==0,"real survival attach consumes one chest without a physical drop");
        auto row=saved(mobs);ck(row&&row->donkey&&row->armor==B::Air&&row->cargo.size()==15,"actual container is in owned snapshot");
        *bag.get_panel_slot_mutable(hot)={B::Chest,1};
        input.held_stack=bag.get_selected_stack();input.held_block=B::Chest;
        ck(mobs.aim(input.eye,input.look_dir,4.f)>=0,"aim again for duplicate attach");
        ck(mobs.interact(input,drops).cancel_block_actions&&bag.get_selected_stack().count==1&&drops.size()==0,
           "second real attach attempt cannot consume another chest");
        *bag.get_panel_slot_mutable(hot)={};
        input.held_stack={};input.held_block=B::Air;
        ck(mobs.aim(input.eye,input.look_dir,4.f)>=0,"aim attached pack");
        const auto open=mobs.interact(input,drops);
        const auto pack=open.pack_cargo;ck(pack&&pack->slots.size()==15,"crouching actual interaction opens pack");
        ck(mobs.pack_cargo_reachable(pack,p.position,w)&&!mobs.pack_cargo_reachable(pack,p.position+glm::vec3(50,0,0),w),
           "actual pack reach gate");
        Container_Session session;session.open(*pack);
        for(const auto [idx,item]:{std::pair{0,Item_Stack{B::Stone,11}},std::pair{5,named},std::pair{14,book}}){
            *bag.get_panel_slot_mutable(hot)=item;
            session.click_slot(15+hot,bag);session.click_slot(idx,bag);
            ck(same_fixture_stack(session.get_container_slot(idx),item)&&bag.get_selected_stack().is_empty(),"native cargo click transfer");
        }
        ck(session.close(bag),"pack cursor clean on close");
        row=saved(mobs);ck(row&&same_fixture_stack(row->cargo[5],named)&&same_fixture_stack(row->cargo[14],book),"live cargo exact metadata");
        save_both(path/"live",mobs,drops);
        live=*row;
        std::cout<<"PASS actual aim/right-click consumes chest, opens reachable pack, and holds live item/enchanted/book metadata"<<std::endl;
        // A stale UI shared pointer must not own a second copy once an
        // ordinary environmental death publishes the pack. Disable natural loot
        // explicitly: owned cargo must still return independently of the rule.
        mobs.damage_in_radius(site,2.f,100.f,drops,false,nullptr,false,&w);
        auto dead=saved(mobs);
        ck(dead&&dead->pending_death&&!mobs.pack_cargo_reachable(pack,p.position,w)&&drops.size()==0,
           "actual environmental death keeps escrow but immediately rejects stale window");
        mobs.update_frame(.05f,p,blocked,w,&drops);
        expect_batch(drops,named,book);
        ck(!saved(mobs)&&std::ranges::all_of(pack->slots,[](const auto& slot){return slot.is_empty();}),
           "published pack cleared even through the retained UI pointer");
        std::cout<<"PASS actual death rejects and drains the stale pack pointer, not a second owner"<<std::endl;
    }
    {
        Mobs_Update mobs;Dropped_Item_Manager drops;load_both(path/"live",mobs,drops);
        const auto row=saved(mobs);ck(row&&row->donkey&&!row->pending_death&&same_fixture_stack(row->cargo[5],named)&&same_fixture_stack(row->cargo[14],book),"live disk reopen");
        live=*row;
    }
    {
        Mobs_Update mobs;Dropped_Item_Manager drops;load_both(path/"live",mobs,drops);
        mobs.update_frame(.05f,p,blocked,w,&drops);
        ck(mobs.damage_in_radius(site,2.f,100.f,drops,false,nullptr,true,&w)==1,"actual natural enabled pack death");
        unsigned meat=0,leather=0;
        for(const auto& d:drops.get_items()){
            ck(!d.experience,"uncredited pack death no XP");
            if(d.stack.type==B::Raw_Horse_Meat)meat+=d.stack.count;
            if(d.stack.type==B::Leather)leather+=d.stack.count;
        }
        ck(meat&&leather,"natural drops independent of pending cargo");
        auto pending=saved(mobs);ck(pending&&pending->pending_death,"pending owned cargo");
        const auto before=drops.size();until(w,pending->position,[&]{return resident(w,pending->position);});
        mobs.update_frame(.05f,p,blocked,w,&drops);
        ck(drops.size()==before+4&&!saved(mobs),"one cargo publication in addition to natural drops");
        unsigned chest=0;for(const auto& d:drops.get_items())if(d.stack.type==B::Chest)chest+=d.stack.count;
        ck(chest==1,"one returned chest");
        std::cout<<"PASS natural loot plus separate owned cargo when enabled"<<std::endl;
    }
    // Stage a persisted, dead pack owner explicitly, simulating a prior failed publication.
    live.hp=0;live.pending_death=true;
    until(w,{site.x,164.f,site.z},[&]{return resident(w,{site.x,164.f,site.z})&&!resident(w,site);});
    {
        Mobs_Update mobs;Dropped_Item_Manager drops;load_single(live,mobs);
        mobs.update_frame(.05f,p,blocked,w,&drops);
        auto row=saved(mobs);ck(row&&row->pending_death&&same_fixture_stack(row->cargo[5],named)&&drops.size()==0,"absent section retains escrow; nothing published");
        save_both(path/"pending",mobs,drops);
    }
    until(w,site,[&]{return resident(w,site);});
    {
        Mobs_Update mobs;Dropped_Item_Manager drops;load_both(path/"pending",mobs,drops);
        for(int i=0;i<60;++i)mobs.update_frame(.05f,p,blocked,w,nullptr);
        auto row=saved(mobs);ck(row&&row->pending_death&&row->cargo.size()==15&&drops.size()==0,"no sink: escrow outlives death timer");
        reject_drop_reserve=true;
        mobs.update_frame(.05f,p,blocked,w,&drops);
        reject_drop_reserve=false;
        row=saved(mobs);
        ck(matching_reserves==2&&rejected==1&&drops.size()==0&&row&&row->pending_death&&same_fixture_stack(row->cargo[14],book),"injected failure retains whole pack without partial drops");
        mobs.update_frame(.05f,p,blocked,w,&drops);
        expect_batch(drops,named,book);ck(!saved(mobs),"success clears escrow and horse");
        for(int i=0;i<60;++i)mobs.update_frame(.05f,p,blocked,w,&drops);
        expect_batch(drops,named,book);
        save_both(path/"released",mobs,drops);
        std::cout<<"PASS unloaded/no sink/allocation failure preserve escrow; retry yields 1 chest and 3 exact stacks once"<<std::endl;
    }
    {
        Mobs_Update mobs;Dropped_Item_Manager drops;load_both(path/"released",mobs,drops);
        ck(drops.size()==4,"physical records on disk");
        for(int i=0;i<1000&&drops.get_items().size()<4;++i){drops.refresh_residency(w);std::this_thread::sleep_for(2ms);}
        ck(!saved(mobs),"dead donkey does not return");
        for(int i=0;i<60;++i)mobs.update_frame(.05f,p,blocked,w,&drops);
        expect_batch(drops,named,book);
        std::cout<<"PASS durable physical drop reopen has no duplicate/dead donkey"<<std::endl;
    }
    if(argc==3)check_natural_spawn(w);
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
