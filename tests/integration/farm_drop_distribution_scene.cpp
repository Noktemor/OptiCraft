#include "mobs/Classic_Hostile_Loot.h"
#include "mobs/Mobs_Update.h"
#include "mobs/Wild_Mob_Save.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk_Manager.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;namespace W=Wild_Mob_Save;using B=Block_Types;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V at{10.5f,7,10.5f},player{16.5f,7,16.5f};
static constexpr B meats[]{B::Raw_Porkchop,B::Raw_Beef,B::Raw_Chicken};
static void rules(){
    unsigned long long samples=0;
    for(auto base:std::array{std::pair{1,3},std::pair{1,1},std::pair{0,2}})for(int level=0;level<=3;++level){
        std::array<unsigned,7> histogram{};
        for(int initial=base.first;initial<=base.second;++initial)for(int r=0;r<65536;++r){
            auto roll=[&](int lo,int hi){if(lo==0&&hi==65535)return r;ck(lo==base.first&&hi==base.second,"base bounds");return initial;};
            const auto n=Classic_Hostile_Loot::count(roll,level,base.first,base.second);
            ck(n>=base.first&&n<=base.second+level,"sum bounds");++histogram[n];++samples;
            const int expected=initial+(level?int((uint64_t(r)*level+32768)/65536):0);
            ck(n==expected,"exact rounded bonus");
        }
        uint64_t n=0,sum=0;for(unsigned i=0;i<histogram.size();++i){n+=histogram[i];sum+=uint64_t(i)*histogram[i];}
        ck(std::abs(double(sum)/n-(base.first+base.second+level)*.5)<.0001,"exact expected mean");
        if(base.first==0&&level==0)ck(histogram[0]==65536,"one third no byproduct");
    }
    std::cout<<"PASS "<<samples<<" deterministic additive distribution samples.\n";
}
static W::Record record(int species,V p,std::string name,bool baby=false){
    W::Record r;r.group=species==0?W::Group::Pig:W::Group::Passive;r.kind=species==1?unsigned(Passive_Kind::Cow):species==2?unsigned(Passive_Kind::Chicken):0;
    r.position=p;r.hp=1;r.custom_name=std::move(name);if(baby)r.breeding.make_baby();ck(W::valid(r),"record");return r;
}
static std::optional<W::Record> actor(Mobs_Update& m){std::ostringstream o;m.save_wild(o);std::istringstream in(o.str());W::Store st;st.load(in);std::optional<W::Record> r;st.each([&](auto& x){if(x.custom_name=="Farm fixture")r=x;});return r;}
static void native(Chunk_Manager& w){
    rules();unsigned cases=0;
    for(int species=0;species<3;++species)for(int mode=0;mode<6;++mode){
        const bool disabled=mode==5,uncredited=mode==4;const int level=mode<4?mode:0;
        int total_meat=0,total_secondary=0,zero=0;
        constexpr int trials=192;
        for(int trial=0;trial<trials;++trial){
            std::stringstream in;in<<W::magic<<'\n';W::write(in,record(species,at,"Farm fixture"));Mobs_Update m;m.set_hostiles_enabled(false);m.load_wild(in);Dropped_Item_Manager d;Mob_Player_View v;
            v.position=player;v.overworld=true;v.alive=false;v.natural_spawning=false;v.survival=true;v.mob_loot=!disabled;
            for(int i=0;i<4;++i)m.update_tick(.05f,v,w,d);auto a=actor(m);ck(bool(a),"real farm actor");
            Mob_Interact_Input hit;bool aimed=false;
            for(float h:{.2f,.35f,.5f,.75f,1.f,1.35f}){hit.eye=a->position+V(0,h,2);hit.look_dir={0,0,-1};if(m.aim(hit.eye,hit.look_dir,4)<0)continue;auto label=m.target_name_label();if(label&&label->text=="Farm fixture"){aimed=true;break;}}
            ck(aimed,"aim");hit.left_click=hit.block_targets_entity=true;hit.survival=true;hit.projectile_damage=1000;hit.uncredited_projectile=uncredited;hit.world=&w;hit.player=v;hit.player.alive=true;hit.player.position=hit.eye;
            hit.held_stack={B(95),1};hit.held_stack.enchant_looting=mode<4?mode:3;
            (void)m.interact(hit,d);ck(!actor(m),"lethal");
            int meat=0,secondary=0,xp=0;for(const auto& i:d.get_items()){xp+=i.experience;if(i.experience)continue;
                if(i.stack.type==meats[species])meat+=i.stack.count;
                else {ck((species==1&&i.stack.type==B::Leather)||(species==2&&i.stack.type==B::Feather),"only expected materials");secondary+=i.stack.count;}
            }
            ck(disabled?meat==0&&secondary==0:meat>=1&&meat<=(species==2?1:3)+level&&secondary<=2+level,"exact reward bounds");
            ck(disabled||uncredited?xp==0:xp>=1&&xp<=3,"credit");
            total_meat+=meat;total_secondary+=secondary;zero+=secondary==0;++cases;
        }
        if(!disabled){
            const double mean=(species==2?1.:2.)+level*.5;
            ck(std::abs(double(total_meat)/trials-mean)<.40,"real meat distribution");
            if(species!=0){ck(std::abs(double(total_secondary)/trials-(1.+level*.5))<.40,"real byproduct distribution");if(level==0)ck(zero>0,"zero outcome observed");}
        }
        std::cout<<"species "<<species<<" mode "<<mode<<" meat "<<total_meat<<" secondary "<<total_secondary<<" zero "<<zero<<'\n';
    }
    std::cout<<"PASS "<<cases<<" real actor kills, actual loot levels, credit and disabled rules.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];fs::path root=argv[2];World_File f(root/"world.json");auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        std::ifstream wi(root/"wild_mobs.txt"),di(root/"dropped_items.txt");ck(bool(wi)&&bool(di),"saved owners");W::Store s;s.load(wi);int alive=0;s.each([&](auto& r){if(r.custom_name.starts_with("Farm victim"))++alive;});ck(!alive,"all farm victims dead");
        Dropped_Item_Manager d;ck(d.load(di),"drops");int beef=0,chicken=0,leather=0,feather=0;for(const auto& i:d.get_items()){ck(!i.experience,"no XP from anvil");if(i.stack.type==B::Raw_Beef)beef+=i.stack.count;else if(i.stack.type==B::Raw_Chicken)chicken+=i.stack.count;else if(i.stack.type==B::Leather)leather+=i.stack.count;else if(i.stack.type==B::Feather)feather+=i.stack.count;}
        ck(chicken==8&&beef>=8&&beef<=24&&leather<=16&&feather<=16,"actual farm bounds");
        std::cout<<"PASS actual beef "<<beef<<" chicken "<<chicken<<" leather "<<leather<<" feather "<<feather<<" XP0.\n";return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");World_Settings s;s.name="Farm reward distributions";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=1;s.day_time=.75f;s.has_player_position=true;s.player_x=player.x;s.player_y=mode=="seed"?705.f:7.f;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Daylight,false);ck(f.save(s),"world");
    Chunk_Block_Grid g;int floor=mode=="seed"?0:6;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,floor,z,B::Stone);
    if(mode=="seed")for(int n=0;n<16;++n){int x=10+3*(n%4),z=n<4?10:n<8?13:n<12?19:22;for(auto q:{glm::ivec2(1,0),glm::ivec2(-1,0),glm::ivec2(0,1),glm::ivec2(0,-1)})for(int y:{1,2})g.set(x+q.x,y,z+q.y,B::Stone);g.set(x,6,z,B::Anvil);}
    ck(f.save_chunk(0,mode=="seed"?22:0,0,key,g)&&f.flush_chunks(key),"floor");
    if(mode=="seed"){std::ofstream out(root/"wild_mobs.txt");out<<W::magic<<'\n';for(int n=0;n<16;++n)W::write(out,record(n<8?1:2,{10.5f+3*(n%4),705.f,n<4?10.5f:n<8?13.5f:n<12?19.5f:22.5f},"Farm victim "+std::to_string(n)));ck(bool(out),"seed");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
