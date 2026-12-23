// Production-link integration for the Anchor Vault world/container boundary.
// From OptiCraft root after building with CMake/Ninja and exported compile commands:
//   python3 tools/link_mesh_fixture.py build build/anchor_vault_binding tests/integration/anchor_vault_binding.cpp
//   (cd build && ./anchor_vault_binding ./anchor-vault-disposable)
// Pass a new output directory. All writes stay there; no GUI or GPU context.
// Optional second path: committed Nether checkpoint from a cross-dimension
// run where 17 Stone were moved into the vault, to test those exact bytes.
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/blocks/Container_Session.h"
#include "world/blocks/World_Container_Binding.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/logic/Hopper.h"
#include "world/logic/Logic_Manager.h"
#include "world/storage/Anchor_Vault_Save.h"
#include "world/storage/Atomic_File.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
#include <thread>
#include <utility>
using namespace std::chrono_literals;
using B=Block_Types;using E=Block_Entity_Type;using V=glm::ivec3;
static constexpr V a{8,32,11},b{40,32,11},chest{12,32,11},push{7,32,11},pull{8,31,11},control{12,33,11};
static glm::vec3 center(V p){return glm::vec3(p)+.5f;}
static void ck(bool ok,const char* why){if(!ok)throw std::runtime_error(why);}
static B block(const Chunk_Manager& w,V p){return w.get_block_world(p.x,p.y,p.z);}
static auto* entity(Chunk_Manager& w,V p){return w.get_block_entity(p.x,p.y,p.z);}
static auto* entity(const Chunk_Manager& w,V p){return w.get_block_entity(p.x,p.y,p.z);}
static auto* chunk(const Chunk_Manager& w,V p){auto c=w.get_chunk_coords_for_world(p.x,p.y,p.z);return w.get_chunk(c.x,c.y,c.z);}
static void put(Chunk_Manager& w,V p,B t,uint8_t m=0){ck(w.set_block_world(p.x,p.y,p.z,t,m),"place real block");}
static void until(Chunk_Manager& w,glm::vec3 p,auto done){
    for(int i=0;i<3000;++i){w.update_player_position(p.x,p.y,p.z);if(done())return;std::this_thread::sleep_for(5ms);}
    throw std::runtime_error("fixture residency timeout");
}
static bool same_fixture_stack(const Item_Stack& l,const Item_Stack& r){return l.count==r.count&&Item_Stack_Transfer::same(l,r);}
static void deposit(Container_Session& session,Inventory& bag,size_t source,size_t destination,const Item_Stack& item){
    *bag.get_panel_slot_mutable(source)=item;
    session.click_slot(session.get_container_slot_count()+source,bag);
    ck(bag.get_panel_slot(source).is_empty()&&same_fixture_stack(session.get_carried(),item),"lift through container UI session");
    session.click_slot(destination,bag);
    ck(!session.has_carried()&&same_fixture_stack(session.get_container_slot(destination),item),"deposit through container UI session");
}
static void extract(Container_Session& session,Inventory& bag,size_t source,size_t destination,const Item_Stack& item){
    ck(bag.get_panel_slot(destination).is_empty(),"empty extract destination");
    session.click_slot(source,bag);session.click_slot(session.get_container_slot_count()+destination,bag);
    ck(!session.has_carried()&&session.get_container_slot(source).is_empty()&&same_fixture_stack(bag.get_panel_slot(destination),item),
       "extract exact stack via the second shell");
}
int main(int argc,char** argv)try{
    ck(argc==2||argc==3,"expected unused save path [real Nether checkpoint]");
    const auto incoming=argc==3?std::filesystem::absolute(argv[2]):std::filesystem::path{};
    auto& reg=Atlas_Registry::get_instance();ck(reg.load_all("assets/atlases",false)>0,"real assets");
    const auto* atlas=reg.get_atlas("blocks_main");
    ck(atlas&&Block_Registry::get_instance().is_known(static_cast<Block_ID>(B::Anchor_Vault)),"anchor registry");
    auto path=std::filesystem::absolute(argv[1]);ck(!std::filesystem::exists(path),"refuse existing path");
    std::filesystem::create_directories(path);
    const auto assets=std::filesystem::absolute("assets");
    std::error_code symlink_error;std::filesystem::create_directory_symlink(assets,path/"assets",symlink_error);
    if(symlink_error)std::filesystem::copy(assets,path/"assets",std::filesystem::copy_options::recursive);
    std::filesystem::current_path(path);
    World_File storage(path/"world.json");
    World_Settings spec;spec.seed=31237;spec.generation_algorithm=9;spec.dimension="superflat";
    ck(storage.save(spec),"save fixture world info");
    auto gen=std::make_shared<World_Generator>("Classic",spec.seed,Dimension_Id::Superflat);gen->set_generation_algorithm(9);
    auto vault=Block_Entity::make(E::Anchor_Vault);
    Item_Stack named{B::Iron_Helmet,1,8};named.custom_name="Diver's Gear";named.enchant_deep_breath=3;named.enchant_mending=1;
    Item_Stack signed_book{k_signed_book,1};
    auto payload=Player_Book::encode({"Field notes",{"Cave entrance","Safe route"}});
    ck(bool(payload),"book fixture");signed_book.book=std::make_shared<const std::string>(*payload);
    {
        Chunk_Manager w(1,false);
        w.set_world_generator(gen);w.set_world_storage(storage,gen->get_storage_key());w.set_texture_atlas(*atlas);w.set_vertical_radius(2);
        until(w,center(a),[&]{return chunk(w,a)&&chunk(w,b)&&chunk(w,pull);});
        ck(vault.type==E::Anchor_Vault&&vault.slots.size()==27,"27 personal slots");
        ck(block_entity_type_for(B::Anchor_Vault)==E::None&&block_entity_type_from_name("anchor_vault")==E::None,
           "anchor must not have world/cell entity identity");
        put(w,a,B::Anchor_Vault);put(w,b,B::Anchor_Vault);put(w,chest,B::Chest);
        put(w,push,B::Hopper,Hopper::direction({1,0,0}));put(w,pull,B::Hopper);put(w,control,B::Hopper);
        ck(!entity(w,a)&&!entity(std::as_const(w),a)&&!entity(w,b)&&!w.get_paired_block_entity(a.x,a.y,a.z),"no real anchor entity");
        auto* c=entity(w,chest);auto* hp=entity(w,push);auto* hr=entity(w,pull);auto* hc=entity(w,control);
        ck(c&&hp&&hr&&hc&&c->type==E::Chest,"ordinary container presence");
        c->slots[0]={B::Stone,12};hp->slots[0]={B::Cobblestone,5};hc->slots[0]={B::Stone,7};
        Container_Session session;World_Container_Binding open;Inventory bag;bag.set_mode(Game_Mode::Survival);
        open.bind_personal_anchor(a,chunk(w,a)->get_instance_id());session.open(vault);
        ck(open.active()&&open.touches(a)&&!open.touches(b)&&!open.paired(),"binding target isolation");
        ck(open.valid_for(w,center(a),session.get_entity())&&open.valid_for(w,center(a)+glm::vec3(8,0,0),&vault)&&
           !open.valid_for(w,center(a)+glm::vec3(8.01f,0,0),&vault)&&!open.valid_for(w,center(a),nullptr)&&
           !open.valid_for(w,center(a),c),"reach/expected owner kind");
        deposit(session,bag,0,5,named);deposit(session,bag,1,19,signed_book);ck(session.close(bag),"close session");
        ck(!Hopper::storage(vault.type)&&!Hopper::push(*hp,vault,false,Smelting_Registry::get_instance())&&!Hopper::pull(vault,*hr),
           "UI-only type excluded from hopper routes");
        auto access=make_chunk_world(w);
        ck(!access.container_signal(a)&&!access.container_signal(b)&&access.container_signal(chest).value_or(0)>0,"no meter signal; control positive");
        w.ensure_hopper(push);w.ensure_hopper(pull);w.ensure_hopper(control);
        for(int i=0;i<24;++i)w.update_hoppers([](V){return false;});
        ck(hp->slots[0].count==5&&hr->slots[0].is_empty()&&same_fixture_stack(vault.slots[5],named)&&same_fixture_stack(vault.slots[19],signed_book),
           "real hoppers cannot insert/pull private items");
        ck(c->slots[0].type==B::Stone&&c->slots[0].count>12&&hc->slots[0].count<7,"real hopper still feeds ordinary chest");
        std::cout<<"PASS production shell entity/meter isolation; actual hoppers blocked and control chest receives items"<<std::endl;
        ck(w.save_all(),"save placed shell");
        const auto id=chunk(w,a)->get_instance_id();
        until(w,{256.5f,32.5f,11.5f},[&]{return !chunk(w,a);});
        ck(!open.valid_for(w,center(a),&vault),"unloaded anchor must reject stale window");
        until(w,center(a),[&]{return chunk(w,a)&&chunk(w,b);});
        ck(block(w,a)==B::Anchor_Vault&&chunk(w,a)->get_instance_id()!=id&&!open.valid_for(w,center(a),&vault),"new chunk identity must reject stale window");
        open.bind_personal_anchor(a,chunk(w,a)->get_instance_id());ck(open.valid_for(w,center(a),&vault),"fresh binding");
        std::mt19937 roll(1);auto shell=roll_block_drop(B::Anchor_Vault,roll);
        ck(shell.type==B::Anchor_Vault&&shell.count==1,"normal block drop is only shell");
        put(w,a,B::Air);
        ck(!entity(w,a)&&!open.valid_for(w,center(a),&vault)&&same_fixture_stack(vault.slots[5],named)&&same_fixture_stack(vault.slots[19],signed_book),
           "removed shell cannot lose private slots");
        ck(w.save_all(),"save removed shell");
        ck(Atomic_File::replace(path/"anchor_vault.bin",[&](std::ostream& out){
           if(!Anchor_Vault_Save::write(out,vault.slots))out.setstate(std::ios::failbit);
        }),"write private root codec");
        std::cout<<"PASS range, removal and new chunk instance reject stale bindings; shell-only normal loot"<<std::endl;
    }
    {
        auto restored=Block_Entity::make(E::Anchor_Vault);
        std::ifstream in(path/"anchor_vault.bin",std::ios::binary);
        ck(in&&Anchor_Vault_Save::read(in,restored.slots),"read private root codec");
        Chunk_Manager w(1,false);
        w.set_world_generator(gen);w.set_world_storage(storage,gen->get_storage_key());w.set_texture_atlas(*atlas);w.set_vertical_radius(2);
        until(w,center(b),[&]{return chunk(w,a)&&chunk(w,b)&&chunk(w,chest);});
        ck(block(w,a)==B::Air&&block(w,b)==B::Anchor_Vault&&!entity(w,b),"independent persisted shells");
        ck(entity(w,chest)&&entity(w,chest)->slots[0].count>12,"ordinary chest persisted separately");
        World_Container_Binding open;Container_Session session;Inventory bag;bag.set_mode(Game_Mode::Survival);
        open.bind_personal_anchor(b,chunk(w,b)->get_instance_id());session.open(restored);
        ck(open.valid_for(w,center(b),session.get_entity()),"open second shell from fresh manager");
        extract(session,bag,5,4,named);extract(session,bag,19,6,signed_book);
        ck(session.close(bag),"close after extraction");
        std::cout<<"PASS signed book, name, damage and multiple enchantments roundtrip through disk and second shell"<<std::endl;
    }
    {
        // The UI receiver is an actual shell in a different chunk namespace,
        // using a production Nether generator and normal binding/session.
        auto remote=Block_Entity::make(E::Anchor_Vault);
        auto remote_settings=spec;
        remote_settings.dimension="nether";
        const auto contents=(incoming.empty()?path:incoming)/"anchor_vault.bin";
        if(!incoming.empty()){
            World_File source(incoming/"world.json");
            ck(source.load(remote_settings)&&remote_settings.dimension=="nether","actual destination checkpoint");
        }
        std::ifstream bytes(contents,std::ios::binary);
        ck(bytes&&Anchor_Vault_Save::read(bytes,remote.slots),"decode same owner file in Nether");
        ck(storage.save(remote_settings),"set test destination world info");
        auto nether=std::make_shared<World_Generator>("Classic",remote_settings.seed,Dimension_Id::Nether);
        nether->set_generation_algorithm(remote_settings.generation_algorithm);
        ck(nether->get_storage_key()!=gen->get_storage_key(),"distinct Nether storage key");
        Chunk_Manager w(1,false);
        w.set_world_generator(nether);w.set_world_storage(storage,nether->get_storage_key());w.set_texture_atlas(*atlas);w.set_vertical_radius(2);
        const V at{9,56,12};until(w,center(at),[&]{return chunk(w,at)!=nullptr;});
        ck(block(w,at)!=B::Anchor_Vault,"Nether endpoint is not inherited blocks");
        put(w,at,B::Anchor_Vault);
        ck(!entity(w,at),"Nether endpoint has no local slots");
        Container_Session session;World_Container_Binding link;Inventory bag;bag.set_mode(Game_Mode::Survival);
        link.bind_personal_anchor(at,chunk(w,at)->get_instance_id());session.open(remote);
        ck(link.valid_for(w,center(at),session.get_entity()),"valid Nether endpoint");
        if(incoming.empty()){
            extract(session,bag,5,4,named);
            extract(session,bag,19,6,signed_book);
        }else{
            extract(session,bag,0,4,Item_Stack{B::Stone,17});
        }
        ck(session.close(bag)&&std::all_of(remote.slots.begin(),remote.slots.end(),[](const auto& item){return item.is_empty();}),
           "all items transferred once through Nether shell");
        std::cout<<"PASS distinct Nether dimension via real container session and "<<(incoming.empty()?"fixture":"actual shipped runtime checkpoint")<<std::endl;
    }
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<"\n";return 1;}
