#include "mobs/Bird_Shoulder.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Pet_Save.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <map>
using B=Block_Types;using K=Aquatic::Kind;using namespace std::chrono_literals;
static void ck(bool b,const char* why){if(!b)throw std::runtime_error(why);}
static bool close(glm::vec3 a,glm::vec3 b){return glm::distance(a,b)<.001f;}
static std::string snapshot(Mobs_Update& mobs){std::ostringstream out;mobs.save_pets(out);return out.str();}
static auto records(Mobs_Update& mobs){
    std::istringstream in(snapshot(mobs));std::string line;std::getline(in,line);std::map<std::string,Pet_Save::Record> m;
    while(std::getline(in,line)){std::istringstream row(line);Pet_Save::Record r;ck(Pet_Save::read(row,r),"owned record");
        ck(m.emplace(r.custom_name,r).second,"unique name");}return m;
}
static void seed(Mobs_Update& m,const Mob_Player_View& p,bool extras=true){
    std::ostringstream out;out<<Pet_Save::magic<<'\n';
    auto bird=[&](const char* name,glm::vec3 pos,bool sitting=false){
        Pet_Save::Record r;r.kind=K::CrestedWhistler;r.position=pos;r.health=5;r.state.tamed=true;r.state.sitting=sitting;r.custom_name=name;Pet_Save::write(out,r);
    };
    bird("Left",Bird_Shoulder::anchor(p.position,p.forward,p.body_height,0));
    bird("Right",Bird_Shoulder::anchor(p.position,p.forward,p.body_height,1));
    if(extras){bird("Third",p.position+glm::vec3(0,1.1f,2.1f));bird("Sitting",p.position+glm::vec3(0,1.f,-2),true);}
    std::istringstream in(out.str());ck(m.load_pets(in),"actual pets");
}
static void assert_anchored(Mobs_Update& m,const Mob_Player_View& p){
    const auto r=records(m);
    ck(close(r.at("Left").position,Bird_Shoulder::anchor(p.position,p.forward,p.body_height,0)),"left bird anchored");
    ck(close(r.at("Right").position,Bird_Shoulder::anchor(p.position,p.forward,p.body_height,1)),"right bird anchored");
    for(auto name:{"Left","Right"})ck(r.at(name).health==5&&r.at(name).state.tamed&&!r.at(name).state.sitting,"state preserved");
    if(r.contains("Third"))for(unsigned s=0;s<2;++s)ck(!close(r.at("Third").position,Bird_Shoulder::anchor(p.position,p.forward,p.body_height,s)),"third not seated");
    if(r.contains("Sitting"))ck(r.at("Sitting").state.sitting,"ground sit unchanged");
}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const std::string mode=argc==3?argv[1]:"native";
    std::filesystem::path root=argv[argc-1];
    if(mode=="verify"){
        std::ifstream in(root/"pets.txt");ck(bool(in),"checkpoint pets");Mobs_Update loaded;ck(loaded.load_pets(in),"checkpoint pet parse");
        const auto r=records(loaded);ck(r.size()==2&&r.contains("Left")&&r.contains("Right")&&r.at("Left").health==5&&r.at("Right").health==5,"saved two unique named pets");
        World_Settings p;World_File f(root/"world.json");ck(f.load(p),"checkpoint world");
        const glm::vec3 pos{p.player_x,p.player_y,p.player_z};
        for(auto n:{"Left","Right"})ck(glm::distance(r.at(n).position,pos)<2.f,"saved close to player");
        std::cout<<"PASS saved two unique nearby birds.\n";return 0;
    }
    ck(std::filesystem::create_directory(root),"world root");
    World_File file(root/"world.json");World_Settings s;s.name="Shoulder test";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=9.5f;s.player_y=705;s.player_z=9.5f;ck(file.save(s),"settings");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
    for(int x=18;x<=22;++x)for(int z=18;z<=22;++z)b.set(x,3,z,B::Stone);
    ck(file.save_chunk(0,22,0,key,b)&&file.flush_chunks(key),"fixture");
    if(mode=="seed"){
        Mobs_Update pets;Mob_Player_View p;p.position={9.5f,705,9.5f};p.forward={0,0,-1};seed(pets,p,false);
        std::ofstream out(root/"pets.txt");out<<snapshot(pets);ck(bool(out),"seed pets");
        std::cout<<"PASS seeded world and two owned birds.\n";return 0;
    }
    Chunk_Manager w(1,false);w.set_world_generator(gen);w.set_world_storage(file,key);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_load_radius(1);w.set_vertical_radius(1);
    auto stop=std::chrono::steady_clock::now()+30s;while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<stop){w.update_player_position(9.5f,705,9.5f);std::this_thread::sleep_for(8ms);}ck(w.is_chunk_loaded(0,22,0),"resident");
    Mob_Player_View p;p.position={9.5f,705,9.5f};p.forward={0,0,-1};p.bird_shoulders_allowed=true;p.overworld=false;
    Mobs_Update m;Dropped_Item_Manager drops;seed(m,p);auto blocked=[](auto){return false;};
    m.update_tick(.05f,p,w,drops);
    p.position.x+=.4f;m.update_frame(.016f,p,blocked,w,&drops);assert_anchored(m,p); // attachment follows before next animal tick
    p.position.z+=.3f;p.forward={1,0,0};m.update_frame(.016f,p,blocked,w,&drops);assert_anchored(m,p);
    // Raycast aimed toward the shoulder cannot accidentally attack the passenger.
    const auto bird=Bird_Shoulder::anchor(p.position,p.forward,p.body_height,0);const auto eye=p.position+glm::vec3(0,1.62f,0);
    m.aim(eye,glm::normalize(bird+glm::vec3(0,.25f,0)-eye),1.f);
    if(auto n=m.target_name_label())ck(n->text!="Left","attached passenger excluded from hostile aim");
    const auto saved=snapshot(m);{Mobs_Update reopen;std::istringstream in(saved);ck(reopen.load_pets(in),"reload all pets");ck(records(reopen).size()==4,"reload exactly four");
        reopen.update_tick(.05f,p,w,drops);auto moved=p;moved.position.x+=.15f;reopen.update_frame(.016f,moved,blocked,w,&drops);assert_anchored(reopen,moved);}
    // Airborne/crouching/water/riding share the same view guard. The existing bird remains at its last safe position.
    const auto before=records(m);auto air=p;air.bird_shoulders_allowed=false;air.position.y+=.6f;
    m.update_frame(.016f,air,blocked,w,&drops);auto after=records(m);ck(close(before.at("Left").position,after.at("Left").position)&&close(before.at("Right").position,after.at("Right").position),"release at last valid anchors");
    auto again=p;again.position.x+=.5f;m.update_frame(.016f,again,blocked,w,&drops);ck(close(after.at("Left").position,records(m).at("Left").position),"no frame reattach");
    // Independent safe portal owner transfer (not a newly created bird).
    {Mobs_Update src,dst;seed(src,p,false);src.update_tick(.05f,p,w,drops);
     auto batch=src.take_portal_companions(p.position,5.f);ck(records(src).empty(),"source no duplicate");ck(dst.place_portal_companions(batch,{14.5f,705,14.5f},w),"actual transfer");
     auto rec=records(dst);ck(rec.size()==2&&rec.at("Left").health==5&&rec.at("Right").health==5,"destination same marked pets");
     auto q=p;q.position={14.5f,705,14.5f};for(int tick=0;tick<150;++tick)dst.update_tick(.05f,q,w,drops);
     // either named bird may choose either shoulder after a portal; verify two distinct anchors.
     q.position.x+=.2f;dst.update_frame(.016f,q,blocked,w,&drops);rec=records(dst);
     const auto a=Bird_Shoulder::anchor(q.position,q.forward,q.body_height,0),b=Bird_Shoulder::anchor(q.position,q.forward,q.body_height,1);
     ck((close(rec.at("Left").position,a)&&close(rec.at("Right").position,b))||(close(rec.at("Left").position,b)&&close(rec.at("Right").position,a)),"two pets remount at destination");}
    // Closed ceiling prevents admission; neither pet can follow the player through it.
    {Mobs_Update roof;auto q=p;q.position={20.5f,705,20.5f};seed(roof,q,false);roof.update_tick(.05f,q,w,drops);
     auto prior=records(roof);q.position.x+=.25f;roof.update_frame(.016f,q,blocked,w,&drops);auto next=records(roof);
     ck(close(prior.at("Left").position,next.at("Left").position)&&close(prior.at("Right").position,next.at("Right").position),"blocked shoulder no frame carry");}
    std::cout<<"PASS two shoulders, third and sitting control, movement and turn, raycast, save/reload, release, portal and ceiling.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
