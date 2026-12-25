#include "world/storage/World_File.h"
#include "world/storage/World_Checkpoint.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Bed_Mechanics.h"
#include "world/blocks/Magma_Block.h"
#include "entities/player/Inventory.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <cmath>
#include <memory>
namespace fs=std::filesystem;using B=Block_Types;namespace G=World_Game_Rules;
static void ck(bool b,const char* m){if(!b)throw std::runtime_error(m);}
static constexpr Bed_Respawn::Anchor anchor{80,17,80,Block_Meta::facing_north};
static auto generator(Dimension_Id id){auto g=std::make_unique<World_Generator>("Classic",31337,id);g->set_generation_algorithm(9);g->set_hydrology_revision(2);return g;}
static void seed(const fs::path& root,const std::string& dim,const std::string& mode){
    ck(fs::create_directories(root),"fresh world");
    World_File f(root/"world.json");World_Settings s;s.name="Realm death";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;
    s.dimension=dim;s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=17;s.player_z=16.5f;
    s.game_rules.set(G::Rule::Keep_Inventory,mode=="keep");s.game_rules.set(G::Rule::Mob_Spawning,false);
    s.game_rules.set(G::Rule::Daylight,false);s.day_time=.25f;
    if(mode!="spawn")s.bed_respawn=anchor;
    if(mode=="natural"){s.player_vitals=Player_Vitals::State{};s.player_vitals->health=1;}
    if(mode=="dest"){s.dimension="overworld";s.death_return_pending=true;}
    ck(f.save(s),"world metadata");
    auto source=generator(dim=="nether"?Dimension_Id::Nether:Dimension_Id::End);
    auto over=generator(Dimension_Id::Overworld);
    Chunk_Block_Grid grid;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=16;++y)grid.set(x,y,z,B::Stone);
    grid.set(10,16,10,B::Cobblestone);
    if(mode=="natural")grid.set(16,16,16,Magma_Block::block);
    ck(f.save_chunk(0,0,0,source->get_storage_key(),grid)&&f.flush_chunks(source->get_storage_key()),"source platform");
    Chunk_Block_Grid home;for(int x=0;x<32;++x)for(int z=0;z<32;++z)for(int y=0;y<=16;++y)home.set(x,y,z,B::Stone);
    const B bed=B(420);ck(Bed_Mechanics::is_bed(bed),"bed registry");
    if(mode!="broken"){
        home.set(16,17,16,bed);home.set_meta(16,17,16,Block_Meta::facing_north|Bed_Mechanics::kHead);
        home.set(16,17,17,bed);home.set_meta(16,17,17,Block_Meta::facing_north);
    }
    home.set(14,16,14,B::Dirt);
    ck(f.save_chunk(2,0,2,over->get_storage_key(),home)&&f.flush_chunks(over->get_storage_key()),"Overworld home");
    Inventory inv;inv.set_mode(Game_Mode::Survival);if(mode!="dest")(void)inv.try_add(B::Diamond,9);
    std::ofstream out(root/"inventory.txt");out<<inv.serialize();ck(bool(out),"inventory");
    std::ofstream pos(root/"dimension_positions.txt");pos<<"\"overworld\" 1000 100 1000\n";ck(bool(pos),"obsolete old dimension route");
}
static unsigned drops(const fs::path& root,const std::string& dim){
    std::ifstream in(root/(dim=="overworld"?"dropped_items.txt":"dropped_items_"+dim+".txt"));
    if(!in)return 0;Dropped_Item_Manager dm;ck(dm.load(in),"physical drops");unsigned n=0;
    for(const auto& d:dm.get_items())if(d.stack.type==B::Diamond)n+=d.stack.count;return n;
}
static unsigned inventory(const fs::path& root){
    Inventory inv;inv.set_mode(Game_Mode::Survival);
    std::ifstream in(root/"inventory.txt");ck(bool(in),"saved inventory");
    inv.deserialize(std::string{std::istreambuf_iterator<char>(in),{}});
    return inv.get_selected_stack().type==B::Diamond?inv.get_selected_stack().count:0;
}
static void verify(const fs::path& root,const std::string& dim,const std::string& mode,bool pending,bool pending_destination=false){
    const auto snapshot=World_Checkpoint::metadata(root);ck(!snapshot.empty(),"published snapshot");
    World_File f(snapshot);World_Settings s;ck(f.load(s),"metadata");
    if(pending)ck(s.dimension==(pending_destination?"overworld":dim)&&s.death_return_pending,"checkpoint owns pending return");
    else {
        ck(s.dimension=="overworld"&&!s.death_return_pending&&s.game_mode=="survival","Overworld respawn completed");
        ck(s.player_vitals&&s.player_vitals->health==20&&s.player_vitals->food==20,"restored full life");
        if(mode=="spawn"||mode=="broken"){
            auto g=generator(Dimension_Id::Overworld);int x=8,z=8;g->find_spawn_surface(x,z);
            ck(std::abs(s.player_x-float(x))<1.f&&std::abs(s.player_z-float(z))<1.f,"fallback world spawn not saved route");
            ck(!s.bed_respawn,"broken/missing bed cleared");
        }else{
            ck(s.bed_respawn==anchor&&std::abs(s.player_x-81.5f)<.1f&&std::abs(s.player_z-80.5f)<.1f&&std::abs(s.player_y-17.f)<.1f,"exact safe bed neighbor");
        }
    }
    const auto path=snapshot.parent_path();
    const unsigned count=mode=="keep"?9u:0u;
    ck(inventory(path)==count,"only retained owner inventory");
    ck(drops(path,dim)==((mode=="keep"||mode=="dest")?0u:9u),"one source dimension death, no duplication");
    ck(drops(path,"overworld")==0,"no transferred death loot");
    auto source=generator(dim=="nether"?Dimension_Id::Nether:Dimension_Id::End);Chunk_Block_Grid block;
    ck(f.load_chunk(0,0,0,source->get_storage_key(),block)&&block.get(10,16,10)==B::Cobblestone,"source construction intact");
    std::cout<<"PASS "<<dim<<' '<<mode<<" pending="<<pending<<" source items="<<drops(path,dim)<<" inventory="<<inventory(path)<<" dest="<<s.dimension<<" x="<<s.player_x<<" y="<<s.player_y<<" z="<<s.player_z<<'\n';
}
static void native(const fs::path& root){
    ck(fs::create_directories(root),"native fresh");
    World_File f(root/"world.json");World_Settings s,r;s.seed=31337;s.generation_algorithm=9;s.game_mode="survival";
    unsigned cases=0;
    for(std::string dim:{"nether","end","overworld","superflat","void_test"})for(std::string mode:{"survival","creative","spectator"})for(bool pending:{false,true}){
        s.dimension=dim;s.game_mode=mode;s.death_return_pending=pending;
        const bool ok=!pending||(mode=="survival"&&(dim=="nether"||dim=="end"||dim=="overworld"));
        ck(f.save(s)==ok,"strict state admission");if(ok){r.death_return_pending=!pending;ck(f.load(r)&&r.death_return_pending==pending,"exact flag roundtrip");}++cases;
    }
    s.dimension="nether";s.game_mode="survival";s.death_return_pending=true;s.hardcore=Hardcore_Rules::State::Alive;s.difficulty=2;
    ck(!f.save(s),"Hardcore cannot publish regular respawn");s.hardcore=Hardcore_Rules::State::Normal;s.death_return_pending=false;
    ck(f.save(s),"legacy");std::ifstream in(f.get_path());const std::string text{std::istreambuf_iterator<char>(in),{}};
    ck(text.find("death_return_v1")==std::string::npos,"old save no new marker");
    for(std::string raw:{"0","2","null","true","\"1\"","1, \"death_return_v1\":1"}){
        auto row=text;row.insert(row.find('\n')+1,"\"death_return_v1\":"+raw+",\n");{std::ofstream out(f.get_path());out<<row;}
        ck(!f.load(r),"invalid marker rejected");++cases;
    }
    std::cout<<"PASS "<<cases<<" metadata combinations and corrupt marker rejection\n";
}
int main(int argc,char** argv)try{
    ck(argc>=3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::string action=argv[1];fs::path root=fs::absolute(argv[2]);
    if(action=="native"){native(root);return 0;}
    ck(argc==5,"mode args");std::string dim=argv[3],mode=argv[4];
    if(action=="seed")seed(root,dim,mode);
    else if(action=="verify")verify(root,dim,mode,false);
    else if(action=="pending")verify(root,dim,mode,true);
    else if(action=="pending-destination")verify(root,dim,mode,true,true);else throw std::runtime_error("mode");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
