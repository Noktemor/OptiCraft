// Deterministic production-linked test, not a normal full-health playthrough.
// Link using tools/link_mesh_fixture.py BUILD /tmp/oc-rift-test tests/integration/rift_watch_rewards.cpp.
// Execute from BUILD so the actual atlas and boss model resolve.
#include "mobs/Mobs_Update.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/progression/Advancement_Ledger.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/generation/World_Generator.h"
#include "world/storage/World_File.h"
#include <chrono>
#include <filesystem>
#include <thread>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
#include <sstream>
#include <stdexcept>

namespace { thread_local bool reject_next_allocation=false; }
void* operator new(std::size_t n) {
    if(reject_next_allocation){reject_next_allocation=false;throw std::bad_alloc{};}
    if(auto* p=std::malloc(n?n:1)) return p;
    throw std::bad_alloc{};
}
void* operator new[](std::size_t n){return ::operator new(n);}
void operator delete(void* p) noexcept{std::free(p);}
void operator delete[](void* p) noexcept{std::free(p);}
void operator delete(void* p,std::size_t) noexcept{std::free(p);}
void operator delete[](void* p,std::size_t) noexcept{std::free(p);}

namespace {
using B=Block_Types;
constexpr auto watch=Boss_Kind::Rift_Watch;
constexpr auto core=B::Rift_Watch_Core;
constexpr auto advancement=Advancements::Id::Rift_Watch;
static_assert(unsigned(watch)==5&&unsigned(core)==1261&&unsigned(advancement)==13);
constexpr glm::vec3 center{44.5f,6.f,12.5f};
enum class Source {Sword,Arrow,Automated_Arrow,Area,Harm,No_Drop_Storage};
void need(bool ok,const char* what){if(!ok)throw std::runtime_error(what);}
void load(Mobs_Update& owner,std::istream& in) {
    Mobs_Update::Prepared_Bosses p;
    need(owner.prepare_bosses(&in,p),"actual boss owner parser/model");
    owner.install_prepared_bosses(std::move(p));
}
void controlled(Mobs_Update& owner,float hp) {
    Boss_State_Save::Boss_Record r;
    r.kind=unsigned(watch);r.name="Rift Watch controlled reward witness";r.position=center;r.health=hp;
    std::stringstream out;out<<Boss_State_Save::magic<<'\n';Boss_State_Save::write(out,r);load(owner,out);
}
std::string save_bosses(const Mobs_Update& owner) {
    std::ostringstream out;owner.save_bosses(out);need(bool(out),"save bosses");return out.str();
}
std::string save_drops(const Dropped_Item_Manager& drops) {
    std::ostringstream out;drops.save(out);need(bool(out),"save drops");return out.str();
}
std::vector<Boss_State_Save::Boss_Record> rows(const Mobs_Update& owner){
    std::istringstream in(save_bosses(owner));std::string line;std::getline(in,line);
    need(line==Boss_State_Save::magic,"boss codec header");
    std::vector<Boss_State_Save::Boss_Record> result;
    while(std::getline(in,line)){
        std::istringstream row(line);Boss_State_Save::Boss_Record r;
        need(Boss_State_Save::read(row,r),"boss codec row"); result.push_back(r);
    }
    return result;
}
int cores(const Dropped_Item_Manager& drops){
    int n=0;for(const auto& item:drops.get_items())if(item.stack.type==core)n+=item.stack.count;return n;
}
int experience(const Dropped_Item_Manager& drops) {
    int n=0; for(const auto& item:drops.get_items())if(item.stack.type==B::Experience_Orb)n+=item.experience;return n;
}
void assert_victory_once(Mobs_Update& owner){
    need(owner.take_rift_watch_victory()&&!owner.take_rift_watch_victory(),"drain one actual victory event");
}
void hit(Mobs_Update& owner,Dropped_Item_Manager& drops,Source source){
    if(source==Source::Area){owner.damage_in_radius(center,12.f,10000.f,drops);return;}
    if(source==Source::Harm||source==Source::No_Drop_Storage){
        const Potion_Info potion{Status_Effect::Instant_Damage,0.f,0};
        (void)owner.splash_potion(center,6.f,potion,[](glm::vec3,glm::vec3){return true;},
                                 source==Source::No_Drop_Storage?nullptr:&drops,60);
        return;
    }
    const auto sword=static_cast<B>(95);
    need(get_block_props(sword).tool_type==Tool_Type::Sword,"ordinary iron sword in registry");
    for(float heading:{0.f,1.57f,3.14f,4.71f})for(float height:{.7f,1.5f,2.2f,2.9f,3.5f}) {
        const glm::vec3 radial{std::cos(heading),0.f,std::sin(heading)};
        const auto eye=center+3.f*radial+glm::vec3(0.f,height,0.f);
        if(owner.aim(eye,-radial,6.f)<0.f)continue;
        Mob_Interact_Input input;
        input.left_click=input.block_targets_entity=input.survival=input.player.survival=true;
        input.eye=eye;input.look_dir=-radial;input.player.position=eye-glm::vec3(0.f,1.62f,0.f);
        if(source==Source::Sword){input.held_stack={sword,1};input.held_block=sword;}
        else{input.projectile_damage=100.f;input.uncredited_projectile=source==Source::Automated_Arrow;}
        (void)owner.interact(input,drops);return;
    }
    throw std::runtime_error("a genuine ray missed every Watch hit zone");
}
std::string ledger_snapshot(const Advancements::Ledger& ledger){
    std::ostringstream out;ledger.write(out);return out.str();
}
struct Environmental_Witness {
    std::filesystem::path dir=std::filesystem::temp_directory_path()/
        ("oc-rift-watch-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Environmental_Witness(){need(std::filesystem::create_directory(dir),"new fixture storage");}
    ~Environmental_Witness(){std::error_code error;std::filesystem::remove_all(dir,error);}
};
void environment(){
    using namespace std::chrono_literals;
    Environmental_Witness witness;
    World_File file(witness.dir/"world.json");
    auto generator=std::make_shared<World_Generator>("Classic",185u,Dimension_Id::End);
    generator->set_generation_algorithm(9);
    World_Settings settings;settings.generation_folder="Classic";settings.generation_algorithm=9;
    settings.dimension="end";settings.seed=185;settings.game_mode="survival";
    need(file.save(settings),"fixture World_File supports real Rift key");
    Chunk_Block_Grid grid;
    for(int x=0;x<32;++x)for(int z=0;z<32;++z)grid.set(x,5,z,B::End_Stone);
    grid.set(12,6,12,B::Fire);
    need(file.save_chunk(1,0,0,generator->get_storage_key(),grid)&&file.flush_chunks(generator->get_storage_key()),"save environmental witness");
    Chunk_Manager chunks(1,false);
    chunks.set_world_generator(generator);chunks.set_world_storage(file,generator->get_storage_key());
    chunks.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));
    chunks.set_load_radius(1);chunks.set_vertical_radius(1);
    const auto until=std::chrono::steady_clock::now()+40s;
    while(std::chrono::steady_clock::now()<until&&!chunks.is_chunk_loaded(1,0,0)){
        chunks.update_player_position(center.x,center.y,center.z);std::this_thread::sleep_for(8ms);
    }
    need(chunks.is_chunk_loaded(1,0,0)&&chunks.get_block_world(44,6,12)==B::Fire,"resident actual fire block");
    // Separate real-owners test: already resident arena, no automatic block
    // writes. One capsule pays for one active encounter, not for a rejected retry.
    {
        constexpr glm::vec3 actor{47.5f,6.f,15.5f};
        constexpr glm::ivec3 floor{47,5,19};
        constexpr auto sigil=B::Rift_Watch_Sigil;
        Inventory inventory;inventory.set_mode(Game_Mode::Survival);
        need(inventory.try_add(sigil,2)==2,"two physical reuse-control seals in selected slot");
        Mobs_Update arena;
        auto use=[&](Mobs_Update& who,glm::ivec3 target){
            return inventory.use_selected_after_commit(sigil,[&]{
                const auto state=who.begin_rift_watch(actor,target,chunks);
                return state==decltype(state)::Started;
            });
        };
        need(!use(arena,floor+glm::ivec3(0,1,0))&&inventory.has_resource(sigil,2)&&rows(arena).empty(),"air target declines uncharged");
        need(use(arena,floor)&&inventory.has_resource(sigil,1)&&!inventory.has_resource(sigil,2),"loaded End arena charges one");
        const auto boss=rows(arena);
        need(boss.size()==1&&boss.front().kind==unsigned(watch)&&boss.front().health==boss_stats(watch).max_health,"real Watch owned and alive");
        need(!use(arena,floor)&&inventory.has_resource(sigil,1),"repeat preserves seal");
        Mobs_Update reopened;std::istringstream saved(save_bosses(arena));load(reopened,saved);
        need(!use(reopened,floor)&&rows(reopened).size()==1&&inventory.has_resource(sigil,1),"reopened live fight cannot duplicate");
        Dropped_Item_Manager reward;
        reopened.damage_in_radius(boss.front().position,12.f,10000.f,reward);
        need(cores(reward)==1&&rows(reopened).empty(),"winning owned encounter converts exactly one boss to one real trophy");
        assert_victory_once(reopened);
        need(!use(reopened,floor)&&inventory.has_resource(sigil,1),"death animation still reserves current ritual");
        Mob_Player_View view;view.position=actor;view.alive=false;view.overworld=false;
        for(int i=0;i<180;++i)(void)reopened.update_tick(.05f,view,chunks,reward);
        need(use(reopened,floor)&&rows(reopened).size()==1&&!inventory.has_resource(sigil)&&cores(reward)==1,
             "explicit rematch after cleanup takes new sigil and cannot mint premature reward");
        need(chunks.get_block_world(floor.x,floor.y,floor.z)==B::End_Stone&&
             chunks.get_block_world(floor.x,floor.y+1,floor.z)==B::Air,"ritual never changes arena");
        std::cout<<"PASS loaded Rift admission: invalid decline, one charge, no world mutation, persistent duplicate refusal, explicit paid rematch\n";
    }
    {
        Boss_Player_View view;view.position=center+glm::vec3(6.f,0.f,0.f);
        Boss warning(watch,"Rift tell witness",center);need(warning.load_model(),"original Watch geometry is loadable");
        for(int i=0;i<120&&!warning.rift_watch_tell();++i)
            need(warning.update(.05f,view,&chunks,nullptr).player_damage==0,"no hit before visible warning");
        const auto tell=warning.rift_watch_tell();
        need(tell&&!tell->impact,"separate windup precedes active damage");
        const auto state=warning.persistent_state();
        need(Boss_State_Save::valid(state),"in-flight state encodes");
        Boss reloaded(watch,state.name,state.position);need(reloaded.load_model()&&reloaded.restore_state(state),"reopen in-flight boss");
        need(!reloaded.rift_watch_tell()&&reloaded.update(.05f,view,&chunks,nullptr).player_damage==0,
             "prior ephemeral windup cannot surprise player after open");
        int damage=0,impacts=0;
        for(int i=0;i<120;++i){
            const auto r=warning.update(.05f,view,&chunks,nullptr);
            damage+=r.player_damage;impacts+=r.player_damage>0;
            if(warning.rift_watch_tell()&&warning.rift_watch_tell()->impact)break;
        }
        need(impacts==1&&damage==5,"visible aimed impact has predictable single damage");
        Boss dodge(watch,"Rift dodge witness",center);need(dodge.load_model(),"load identical dodge boss");
        for(int i=0;i<120&&!dodge.rift_watch_tell();++i)
            need(dodge.update(.05f,view,&chunks,nullptr).player_damage==0,"dodge windup no early hit");
        const auto dodge_tell=dodge.rift_watch_tell();
        need(dodge_tell&&!dodge_tell->impact,"dodge sees a warning");
        view.position+=glm::vec3(0.f,0.f,5.f);
        for(int i=0;i<120;++i){
            need(dodge.update(.05f,view,&chunks,nullptr).player_damage==0,"actual move outside warned area avoids hurt");
            const auto at=dodge.rift_watch_tell();if(at&&at->impact)break;
        }
        view.position=center+glm::vec3(6.f,0.f,0.f);
        Boss shelter(watch,"Rift shelter witness",center);need(shelter.load_model(),"load shelter boss");
        for(int i=0;i<120&&!shelter.rift_watch_tell();++i)
            need(shelter.update(.05f,view,&chunks,nullptr).player_damage==0,"shelter witness no early hit");
        need(shelter.rift_watch_tell().has_value()&&chunks.set_block_world(47,7,12,B::End_Stone),"real resident wall placed during warning");
        bool saw_impact=false;
        for(int i=0;i<120;++i){
            need(shelter.update(.05f,view,&chunks,nullptr).player_damage==0,"solid wall blocks the actual impact");
            const auto mark=shelter.rift_watch_tell();
            if(mark&&mark->impact){saw_impact=true;break;}
        }
        need(saw_impact&&chunks.set_block_world(47,7,12,B::Air),"LOS impact verified before restoring fixture room");
        std::cout<<"PASS genuine telegraph, single hit, dodge, LOS shelter and windup reset on reloading\n";
    }
    Mobs_Update owner;Dropped_Item_Manager drops;controlled(owner,1.f);
    owner.damage_environment(center,chunks,drops);
    need(rows(owner).empty()&&cores(drops)==1&&experience(drops)==0,"actual environmental fire exactly one trophy without XP");
    assert_victory_once(owner);
    owner.damage_environment(center,chunks,drops);
    need(!owner.take_rift_watch_victory()&&cores(drops)==1,"environment cannot duplicate trophy");
    std::cout<<"PASS real resident fire lethal, one trophy, no XP\n";
}
void ledger_check(){
    using namespace Advancements;
    const std::string v1="OPTICRAFT_ADVANCEMENTS 1\n-1 -1 -1 -1 -1 -1 -1 -1 -1 -1 21 \n";
    const std::string v2="OPTICRAFT_ADVANCEMENTS 2\n-1 -1 -1 -1 -1 -1 -1 -1 -1 -1 21 24 25 \n";
    for(const auto& legacy:{v1,v2}){
        Ledger current;std::istringstream old(legacy);
        need(current.read(old)&&!current.day(advancement),"old v1/v2 ledger still opens without victory");
        need(ledger_snapshot(current)==legacy,"unchanged v1/v2 snapshots retain bytes");
        need(current.earn(advancement,28)&&!current.earn(advancement,29),"record first victory once");
        const auto seen=ledger_snapshot(current);
        need(seen.starts_with("OPTICRAFT_ADVANCEMENTS 3\n"),"new victory uses v3");
        Ledger reopened;std::istringstream encoded(seen);
        need(reopened.read(encoded)&&reopened.day(advancement)==28&&ledger_snapshot(reopened)==seen,
             "reopen actual victory ledger without assigning it a second time");
    }
}
}
int main() try {
    need(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"production atlas");
    need(get_block_props(core).is_item,"distinct trophy is a real item");
    ledger_check();
    {
        Mobs_Update owner;Dropped_Item_Manager drops;controlled(owner,60.f);hit(owner,drops,Source::Sword);
        const auto before=rows(owner);need(before.size()==1&&before[0].health>0.f&&before[0].health<60.f,"nonlethal ordinary sword");
        Mobs_Update resumed;std::istringstream in(save_bosses(owner));load(resumed,in);const auto after=rows(resumed);
        need(after.size()==1&&after[0].health==before[0].health&&after[0].position==before[0].position,"midfight HP/position restored");
        need(cores(drops)==0&&!owner.take_rift_watch_victory(),"pre-victory trophy count 0");
        std::cout<<"PASS midfight save "<<before[0].health<<" HP\n";
    }
    for(const auto source:{Source::Sword,Source::Arrow,Source::Automated_Arrow,Source::Area,Source::Harm}){
        Mobs_Update owner;Dropped_Item_Manager drops;controlled(owner,1.f);
        if(source==Source::Area){
            reject_next_allocation=true;hit(owner,drops,source);
            need(!reject_next_allocation&&rows(owner).size()==1&&cores(drops)==0&&!owner.take_rift_watch_victory(),"forced reward allocation failure refuses lethal hit");
        }
        hit(owner,drops,source);
        need(rows(owner).empty()&&cores(drops)==1,"one trophy after actual lethal path");
        need(experience(drops)==(source==Source::Sword||source==Source::Arrow?36:0),"XP only for credited melee/arrow");
        assert_victory_once(owner);
        owner.damage_in_radius(center,12.f,10000.f,drops);
        need(cores(drops)==1&&!owner.take_rift_watch_victory(),"repeated damage cannot publish second trophy");
        Mobs_Update resumed;Dropped_Item_Manager restored;
        std::istringstream bosses_in(save_bosses(owner)), drops_in(save_drops(drops));
        load(resumed,bosses_in);need(restored.load(drops_in),"actual trophy drop codec");
        resumed.damage_in_radius(center,12.f,10000.f,restored);
        need(rows(resumed).empty()&&cores(restored)==1&&!resumed.take_rift_watch_victory(),"boss remains gone and trophy persists exactly once");
        std::cout<<"PASS lethal source "<<int(source)<<" one Core through restart\n";
    }
    {
        Mobs_Update owner;Dropped_Item_Manager drops;controlled(owner,1.f);
        hit(owner,drops,Source::No_Drop_Storage);
        need(rows(owner).size()==1&&cores(drops)==0,"null reward storage refuses lethal harm");
        need(owner.kill_all(&drops)>0&&rows(owner).empty()&&cores(drops)==0&&!owner.take_rift_watch_victory(),"debug removal does not mint a trophy");
    }
    environment();
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
