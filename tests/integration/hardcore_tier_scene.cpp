#include "core/game/Hardcore_Rules.h"
#include "core/game/World_Catalog.h"
#include "core/game/World_Session.h"
#include "world/storage/Hardcore_Death.h"
#include "world/storage/World_File.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <algorithm>
namespace H=Hardcore_Rules;namespace D=Hardcore_Death;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static H::Tier tier_of(std::string_view s){return s=="hardcore+"?H::Tier::Plus:s=="hardcore++"?H::Tier::PlusPlus:H::Tier::Classic;}
static World_Settings sample(H::Tier tier,H::State state){
    World_Settings s;s.name="Hardcore profile";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";
    s.hardcore=state;s.hardcore_tier=tier;s.difficulty=H::difficulty(state,Difficulty_Rules::easy,tier);
    s.game_mode=H::mode(state);s.game_rules.set(World_Game_Rules::Rule::Keep_Inventory,false);return s;
}
static void native(const fs::path& root){
    ck(fs::create_directories(root),"fresh test root");
    World_File f(root/"codec"/"world.json");World_Settings loaded;
    unsigned combos=0;
    for(auto tier:{H::Tier::Classic,H::Tier::Plus,H::Tier::PlusPlus}){
        for(auto state:{H::State::Alive,H::State::Dead,H::State::Observed}){
            for(int diff:{-1,0,1,2}){
                ck(H::difficulty(state,diff,tier)==Difficulty_Rules::hard,"shared base Hard until configured");
                ck(!H::permits_mode(state,false,false),"creative locked");
                ck(H::permits_mode(state,true,false)==(state==H::State::Alive),"one life lock");
                ck(H::permits_mode(state,false,true)==H::dead(state),"spectator only after death");++combos;
            }
            auto s=sample(tier,state);
            ck(f.save(s)&&f.load(loaded)&&loaded.hardcore==state&&loaded.hardcore_tier==tier&&loaded.game_mode==H::mode(state),"profile and state independent");
        }
    }
    auto s=sample(H::Tier::Plus,H::State::Normal);ck(!f.save(s),"ordinary world denies hardcore profile");
    s=sample(static_cast<H::Tier>(3),H::State::Alive);ck(!f.save(s),"unknown profile denied");
    s=sample(H::Tier::Classic,H::State::Alive);ck(f.save(s)&&f.load(loaded)&&loaded.hardcore_tier==H::Tier::Classic,"old hardcore without profile is Classic");
    const auto file=root/"codec"/"world.json";std::ifstream raw(file);const std::string previous{std::istreambuf_iterator<char>(raw),{}};
    for(const std::string field:{"\n  \"hardcore_tier_v1\": 3,","\n  \"hardcore_tier_v1\": -1,","\n  \"hardcore_tier_v1\": \"1\","}){
        std::ofstream out(file);out<<"{"<<field<<previous.substr(1);out.close();ck(!f.load(loaded),"malformed or unknown profile fails closed");
    }
    // Creation uses the same world catalog owner as the in-game selector.
    const auto cwd=fs::current_path();const auto catalog=root/"catalog";fs::create_directories(catalog);
    fs::create_directory_symlink(fs::absolute("assets"),catalog/"assets");fs::current_path(catalog);
    std::string error;
    for(auto tier:{H::Tier::Classic,H::Tier::Plus,H::Tier::PlusPlus}){
        auto directory=World_Catalog::create_world(std::string(H::tier_name(tier)),"31337",true,"Classic","superflat","Plains",error,true,tier);
        ck(directory.has_value(),"catalog creates distinct profiles");
        auto world=World_Catalog::world_path(*directory);ck(World_File(world/"world.json").load(loaded)&&loaded.hardcore_tier==tier&&loaded.hardcore==H::State::Alive&&loaded.difficulty==2&&!loaded.game_rules.enabled(World_Game_Rules::Rule::Keep_Inventory),"profile opt-in persisted");
        ck(D::commit(world,31337),"irreversible marker");
        auto open=World_Session::prepare_open(world,*directory,9);
        ck(open&&open->metadata.settings.hardcore==H::State::Dead&&open->metadata.settings.hardcore_tier==tier&&open->metadata.settings.game_mode=="spectator","marker preserves profile and prevents rollback revival");
    }
    ck(!World_Catalog::create_world("Wrong","1",true,"Classic","superflat","Plains",error,false,H::Tier::Plus),"cannot apply profile to ordinary mode");
    ck(Localization::get().set_language("en"),"english");
    auto worlds=World_Catalog::list_worlds();ck(worlds.size()==3,"profiles present in world catalog");
    for(auto tier:{H::Tier::Classic,H::Tier::Plus,H::Tier::PlusPlus}){
        const auto suffix=std::string(tier==H::Tier::Classic?"Hardcore (spectator)":tier==H::Tier::Plus?"Hardcore+ (spectator)":"Hardcore++ (spectator)");
        ck(std::ranges::any_of(worlds,[&](const auto& w){return w.detail2.find(suffix)!=std::string::npos;}),"distinct dead profile on world list");
    }
    ck(Localization::get().set_language("ru"),"russian");
    worlds=World_Catalog::list_worlds();
    ck(std::ranges::any_of(worlds,[](const auto& w){return w.detail2.find("Хардкор++ (наблюдатель)")!=std::string::npos;}),"russian profile label");
    fs::current_path(cwd);
    std::cout<<"PASS "<<combos<<" state/profile/difficulty checks, 9 profile codec round trips, malformed and legacy, real catalog labels and monotonic death recovery\n";
}
int main(int argc,char**argv)try{
    ck(argc==4&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string action=argv[1];const fs::path root=argv[2];const auto tier=tier_of(argv[3]);
    if(action=="native"){native(root);return 0;}
    ck(action=="verify","action");
    auto open=World_Session::prepare_open(root,root.filename().string(),9);ck(bool(open),"real world opens");
    const auto& s=open->metadata.settings;
    ck(s.hardcore_tier==tier&&H::dead(s.hardcore)&&s.difficulty==H::base_difficulty(tier)&&s.game_mode=="spectator","profile persists independently after real death");
    ck(D::read(root,s.seed)==D::Marker::Confirmed,"monotonic marker");
    std::cout<<"PASS real checkpoint "<<H::tier_name(tier)<<" remains dead and locked\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
