#include "entities/player/Player.h"
#include "entities/player/Player_Vitals.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <iostream>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <cmath>
using B=Block_Types;namespace V=Player_Vitals;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V::State saved{9,12,2.25f,1.5f,0.f,.5f,0.f};
static void pure(){
    ck(V::decode(V::encode(V::State{}))==V::State{},"default roundtrip");
    ck(V::decode(V::encode(saved))==saved,"wounded roundtrip");
    for(int i=1;i<1001;++i){
        V::State s{1+i%20,i%21,float(i%21)*float(i%11)/11.f,float(i)*.03125f,
            std::nextafter(float(i%4)+.1f,0.f),float(i%99)/100.f,float(i%4)+.01f};
        ck(V::decode(V::encode(s))==s,"exact fractional state");
    }
    for(auto text:{"PV1 0 12 2 1 0 0 0","PV1 21 12 2 1 0 0 0","PV1 9 -1 0 0 0 0 0","PV1 9 12 13 0 0 0 0","PV1 9 12 2 -1 0 0 0","PV1 9 12 2 nan 0 0 0","PV1 9 12 2 0 5 0 0","PV1 9 12 2 0 0 1 0","PV1 9 12 2 0 0 0 5","PV1 9 12 2 0 0 0 0 extra","bad 9 12 2 0 0 0 0","PV1 9 12"}){
        ck(!V::decode(text),"reject malformed state");
    }
    Player p;ck(p.vitals_snapshot()==V::State{}&&p.restore_vitals(saved)&&p.vitals_snapshot()==saved,"live owner restore");
    V::State bad=saved;bad.health=0;ck(!p.restore_vitals(bad)&&p.vitals_snapshot()==saved,"invalid does not alter live player");
    p.set_hunger_enabled(true);p.add_exhaustion(3.f);p.update_hunger(.05f);
    auto s=p.vitals_snapshot();ck(s.health==9&&s.food==12&&s.saturation==1.25f&&s.exhaustion==.5f,"actual exhaustion consumption");
    p.take_damage(2);s=p.vitals_snapshot();ck(s.health==7&&std::abs(s.exhaustion-.8f)<.001f,"actual harm and hunger cost");
    Player restored;ck(restored.restore_vitals(*V::decode(V::encode(s)))&&restored.vitals_snapshot()==s,"live mutated state restored");
    ck(p.restore_vitals({9,0,0,0,0,0,3.95f}),"starve seed");p.update_hunger(.10f);ck(p.get_health()==8&&p.vitals_snapshot().starvation_timer==0,"starvation phase resumed");
    p.respawn({0,705,0});ck(p.vitals_snapshot()==V::State{},"new life reset");
    std::cout<<"PASS 1000 exact fractional rows, malformed controls, actual hunger, damage, starvation phase and respawn.\n";
}
int main(int argc,char**argv)try{
    pure();ck(argc==3,"mode path");std::string mode=argv[1];const std::filesystem::path root=argv[2];World_File file(root/"world.json");World_Settings s;
    if(mode.starts_with("verify")){
        ck(file.load(s)&&s.player_vitals.has_value(),"saved actual player vitals");
        ck(*s.player_vitals==(mode=="verify-fresh"?V::State{}:saved),"exact live save");
        std::cout<<"PASS exact saved "<<V::encode(*s.player_vitals)<<".\n";return 0;
    }
    ck(std::filesystem::create_directory(root),"fresh fixture");
    s.name="Player vitals";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=705;s.player_z=16.5f;s.player_vitals=saved;
    ck(file.save(s),"saved seeded vitals");
    if(mode=="native"){
        World_Settings r;ck(file.load(r)&&r.player_vitals==s.player_vitals,"actual world codec");
        const auto before=V::encode(*r.player_vitals);s.player_vitals->health=99;
        ck(!file.save(s)&&file.load(r)&&V::encode(*r.player_vitals)==before,"invalid write leaves world unchanged");
        std::ifstream in(root/"world.json");std::string text(std::istreambuf_iterator<char>(in),{});in.close();
        auto at=text.find("\"player_vitals_v1\"");ck(at!=std::string::npos,"saved field");
        auto duplicate=text;duplicate.insert(duplicate.find("{")+1,"\n\"player_vitals_v1\":\"PV1 20 20 5 0 0 0 0\",");
        std::ofstream(root/"world.json")<<duplicate;
        ck(file.load(r)&&!r.player_vitals,"duplicate top-level field rejected");
        text.erase(at,text.find('\n',at)-at+1);std::ofstream(root/"world.json")<<text;
        ck(file.load(r)&&!r.player_vitals,"legacy world absent field uses initial vitals");
        std::cout<<"PASS actual world codec atomic invalid write, duplicate and old record.\n";return 0;
    }
    ck(mode=="seed","known mode");ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"fixture atlas");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"fixture");
    std::cout<<"PASS wounded hungry player world seeded.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
