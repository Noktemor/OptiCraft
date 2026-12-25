#include "core/game/World_Game_Rules.h"
#include "core/game/Difficulty_Rules.h"
#include "entities/player/Player.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "entities/player/Inventory.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace G=World_Game_Rules;namespace D=Difficulty_Rules;
using B=Block_Types;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static void rules(){
    G::State r;
    for(auto e:G::entries)ck(G::parse(e.name)==e.rule&&G::name(e.rule)==e.name&&(r.enabled(e.rule)==(e.rule!=G::Rule::Limited_Crafting)),"default rule");
    ck(!G::parse("nonexistent")&&r.valid(),"unknown rule");
    for(int mask=0;mask<1024;++mask){
        G::State q{unsigned(mask)};ck(q.valid(),"mask validation");
        for(auto e:G::entries){auto t=q;t.set(e.rule,false);ck(!t.enabled(e.rule),"disable");t.set(e.rule,true);ck(t.enabled(e.rule),"enable");}
    }
    ck(!G::State{1024}.valid(),"reject unknown saved bits");
    Player p;p.set_hunger_enabled(true);ck(p.restore_vitals({10,18,0,0,0,0,0}),"normal seed");
    for(int i=0;i<20;++i)p.update_hunger(1.f,D::normal,false);
    ck(p.get_health()==10,"natural regen disabled");
    p.update_hunger(4.f,D::normal,true);ck(p.get_health()==11,"normal regen reenabled");
    ck(p.restore_vitals({10,4,0,0,0,0,0}),"peaceful seed");
    p.update_hunger(5.f,D::peaceful,false);ck(p.get_health()==10&&p.get_food_level()==4,"peaceful natural recovery disabled");
    p.update_hunger(1.f,D::peaceful,true);ck(p.get_health()==11&&p.get_food_level()==6,"peaceful recovery reenabled");
    ck(p.restore_vitals({10,0,0,0,0,0,3.95f}),"starve seed");
    p.update_hunger(.1f,D::normal,false);ck(p.get_health()==9,"starvation still independent");
    std::cout<<"PASS rule mask, actual normal/peaceful recovery, starvation independence.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    std::string mode=argv[1];const auto path=std::filesystem::path(argv[2]);World_File f(path/"world.json");World_Settings s;
    if(mode=="native"){
        rules();ck(std::filesystem::create_directory(path),"fresh directory");
        for(unsigned mask=0;mask<1024;++mask){s.game_rules.disabled=mask;ck(f.save(s),"save mask");World_Settings t;ck(f.load(t)&&t.game_rules.disabled==mask,"read exact mask");}
        s.game_rules.disabled=1024;ck(!f.save(s),"invalid write rejected");World_Settings t;ck(f.load(t)&&t.game_rules.disabled==1023,"previous state remains");
        std::cout<<"PASS 1024 exact persistent masks and invalid write control.\n";return 0;
    }
    if(mode.starts_with("verify")){
        ck(f.load(s)&&s.player_vitals.has_value(),"actual saved owner");
        const auto hp=s.player_vitals->health;
        if(mode=="verify-frozen")ck(s.game_rules.disabled==3&&s.day_time==.25f&&hp==10,"frozen clock and HP persisted");
        else ck(s.game_rules.disabled==0&&s.day_time>.25f&&hp>10,"reenabled clock and regeneration");
        std::cout<<"PASS "<<mode<<" mask="<<s.game_rules.disabled<<" time="<<s.day_time<<" HP="<<hp<<"\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directory(path),"fresh scene");s.name="World game rules";
    s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.game_mode="survival";
    s.has_player_position=true;s.player_x=12.5f;s.player_y=705.f;s.player_z=12.5f;s.day_time=.25f;
    s.game_rules.set(G::Rule::Natural_Regeneration,false);s.player_vitals=Player_Vitals::State{10,18,0,0,0,0,0};
    ck(f.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    Chunk_Block_Grid c;for(int x=0;x<32;++x)for(int z=0;z<32;++z)c.set(x,0,z,B::Stone);
    ck(f.save_chunk(0,22,0,g.get_storage_key(),c)&&f.flush_chunks(g.get_storage_key()),"platform");
    Inventory inv;inv.set_mode(Game_Mode::Survival);std::ofstream bag(path/"inventory.txt");bag<<inv.serialize();ck(bool(bag),"inventory");
    std::cout<<"PASS seeded rules fixture\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
