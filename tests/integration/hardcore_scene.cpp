#include "core/game/Hardcore_Rules.h"
#include "core/game/World_Catalog.h"
#include "core/game/World_Session.h"
#include "world/storage/Hardcore_Death.h"
#include "world/storage/World_Checkpoint.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Magma_Block.h"
#include "entities/items/Dropped_Item.h"
#include "entities/player/Inventory.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <sstream>
namespace fs=std::filesystem;namespace H=Hardcore_Rules;namespace D=Hardcore_Death;using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static World_Settings live(){
    World_Settings s;s.name="Hardcore test";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";
    s.hardcore=H::State::Alive;s.difficulty=Difficulty_Rules::hard;s.has_player_position=true;s.player_x=16.5f;s.player_y=7;s.player_z=16.5f;
    s.game_rules.set(World_Game_Rules::Rule::Keep_Inventory,false);s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);return s;
}
static void seed(const fs::path& root,bool natural=false){
    ck(fs::create_directories(root),"fresh world");World_File f(root/"world.json");auto s=live();if(natural){s.player_vitals=Player_Vitals::State{};s.player_vitals->health=1;}ck(f.save(s),"world settings");
    World_Generator gen("Classic",s.seed,Dimension_Id::Superflat);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,6,z,B::Stone);g.set(10,7,10,B::Stone);if(natural)g.set(16,6,16,Magma_Block::block);
    ck(f.save_chunk(0,0,0,gen.get_storage_key(),g)&&f.flush_chunks(gen.get_storage_key()),"known platform");
    Inventory inv;inv.set_mode(Game_Mode::Survival);(void)inv.try_add(B::Diamond,9);
    std::ofstream out(root/"inventory.txt");out<<inv.serialize();ck(bool(out),"seed inventory");
}
static unsigned item_count(const fs::path& root){std::ifstream in(root/"dropped_items_superflat.txt");if(!in)return 0;Dropped_Item_Manager d;ck(d.load(in),"saved drops");unsigned n=0;for(const auto& i:d.get_items())if(i.stack.type==B::Diamond)n+=i.stack.count;return n;}
static void native(const fs::path& root){
    ck(fs::create_directories(root),"fresh native");
    unsigned cases=0;
    for(auto state:{H::State::Normal,H::State::Alive,H::State::Dead,H::State::Observed})for(int diff:{-1,0,1,2})for(bool survival:{false,true})for(bool spectator:{false,true}){
        ck(H::difficulty(state,diff)==(state==H::State::Normal?diff:2),"difficulty fixed");
        ck(H::permits_mode(state,survival,spectator)==(state==H::State::Normal||(state==H::State::Alive?survival&&!spectator:!survival&&spectator)),"mode lock");++cases;
    }
    auto s=live();World_File f(root/"codec"/"world.json");ck(f.save(s),"alive codec");World_Settings r;ck(f.load(r)&&r.hardcore==H::State::Alive&&r.difficulty==2&&r.game_mode=="survival","alive restore");
    s.hardcore=H::State::Dead;s.game_mode="spectator";ck(f.save(s)&&f.load(r)&&r.hardcore==H::State::Dead&&r.game_mode=="spectator","dead codec");
    s.hardcore=H::State::Observed;ck(f.save(s)&&f.load(r)&&r.hardcore==H::State::Observed&&H::dead(r.hardcore),"observed codec remains dead");
    s.game_mode="survival";ck(!f.save(s),"inconsistent writer denied");
    auto normal=live();normal.hardcore=H::State::Normal;normal.difficulty=0;ck(f.save(normal)&&f.load(r)&&r.hardcore==H::State::Normal&&r.difficulty==0,"normal unchanged");
    {std::ofstream malformed(root/"codec"/"world.json");malformed<<"{ \"name\":\"bad\", \"hardcore_v1\":4 }";}
    ck(!f.load(r),"malformed hardcore denied");
    // A separate root simulates an uncommitted live checkpoint or old save.
    const auto crash=root/"crash";seed(crash);ck(D::read(crash,31337)==D::Marker::Absent,"no marker initially");
    ck(D::commit(crash,31337)&&D::commit(crash,31337),"one durable monotonic marker");
    ck(D::read(crash,31337)==D::Marker::Confirmed&&D::read(crash,7)==D::Marker::Invalid,"seed binds marker");
    ck(World_File(crash/"world.json").load(r)&&r.hardcore==H::State::Alive,"raw rollback snapshot still alive");
    {auto open=World_Session::prepare_open(crash,"crash",9);ck(open&&open->metadata.settings.hardcore==H::State::Dead&&open->metadata.settings.game_mode=="spectator"&&open->metadata.settings.difficulty==2,"session prevents rollback revival");}
    const auto observed=root/"observed";seed(observed);
    {World_File observed_file(observed/"world.json");auto os=live();os.hardcore=H::State::Observed;os.game_mode="spectator";ck(observed_file.save(os)&&D::commit(observed,31337),"observed marker and metadata");}
    {auto open=World_Session::prepare_open(observed,"observed",9);ck(open&&open->metadata.settings.hardcore==H::State::Observed&&open->metadata.settings.game_mode=="spectator","observed state preserved by marker");}
    const auto broken=root/"broken";seed(broken);{std::ofstream out(broken/D::filename);out<<"corrupt\n";}
    ck(D::read(broken,31337)==D::Marker::Invalid&&!D::commit(broken,31337)&&!World_Session::prepare_open(broken,"broken",9),"corruption fails closed");
    // Catalog creation and menu labeling through actual world owner, in an
    // isolated disposable cwd (never the user's worlds).
    const auto previous=fs::current_path();fs::create_directory(root/"catalog");fs::create_directory_symlink(previous/"assets",root/"catalog"/"assets");fs::current_path(root/"catalog");std::string error;
    auto dir=World_Catalog::create_world("One Life","31337",true,"Classic","superflat","Plains",error,true);
    ck(dir.has_value(),"catalog creates Hardcore");World_Settings c;ck(World_File(World_Catalog::world_path(*dir)/"world.json").load(c)&&c.hardcore==H::State::Alive&&!c.game_rules.enabled(World_Game_Rules::Rule::Keep_Inventory)&&c.difficulty==2,"new opt-in only");
    auto other=World_Catalog::create_world("Ordinary","123",true,"Classic","superflat","Plains",error);ck(other.has_value(),"ordinary catalog");ck(World_File(World_Catalog::world_path(*other)/"world.json").load(c)&&c.hardcore==H::State::Normal,"ordinary world remains normal");
    auto worlds=World_Catalog::list_worlds();ck(worlds.size()==2,"world menu still available");
    ck(std::ranges::any_of(worlds,[](const auto& w){return w.detail2.find("Hardcore")!=std::string::npos;}),"localized Hardcore mode on world menu");fs::current_path(previous);
    std::cout<<"PASS "<<cases<<" state combinations, exact codec, crash rollback, malformed marker, isolated catalog and ordinary world.\n";
}
int main(int argc,char**argv)try{
    ck(argc>=3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];auto root=fs::absolute(argv[2]);
    if(mode=="native"){native(root);return 0;}
    if(mode=="seed"){seed(root,argc>3&&std::string_view(argv[3])=="natural");return 0;}
    if(mode=="marker"){
        ck(D::read(root,31337)==D::Marker::Confirmed,"synchronously committed root marker");
        auto published=World_Checkpoint::metadata(root);World_Settings s;ck(!published.empty()&&World_File(published).load(s)&&s.hardcore==H::State::Alive,"previous published slot intentionally alive");
        std::cout<<"PASS marker survives before publishing gameplay checkpoint.\n";return 0;
    }
    if(mode=="verify"){
        const auto world=root;const auto snapshot=World_Checkpoint::metadata(world);ck(!snapshot.empty(),"published checkpoint");
        World_Settings s;World_File f(snapshot);ck(f.load(s)&&s.hardcore==((argc>3&&std::string_view(argv[3])=="observe")?H::State::Observed:H::State::Dead)&&s.game_mode=="spectator"&&s.difficulty==2,"permanent persisted spectator");
        ck(D::read(world,31337)==D::Marker::Confirmed,"root marker durable");
        Chunk_Block_Grid g;World_Generator gen("Classic",s.seed,Dimension_Id::Superflat);gen.set_generation_algorithm(9);gen.set_hydrology_revision(2);
        ck(f.load_chunk(0,0,0,gen.get_storage_key(),g)&&g.get(10,7,10)==B::Stone,"original construction intact");
        if(argc>3&&(std::string_view(argv[3])=="graceful"||std::string_view(argv[3])=="natural"||std::string_view(argv[3])=="observe"||std::string_view(argv[3])=="leave"))ck(item_count(snapshot.parent_path())==9,"exact death inventory returned once");
        std::cout<<"PASS saved dead hardcore world, difficulty, spectator, construction intact.\n";return 0;
    }
    throw std::runtime_error("mode");
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
