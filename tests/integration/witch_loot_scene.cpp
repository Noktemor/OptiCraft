#include "mobs/Witch_Loot.h"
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
#include <random>
#include <numeric>
#include <bit>
namespace fs=std::filesystem;namespace W=Wild_Mob_Save;namespace L=Witch_Loot;namespace P=Witch_Potion;using B=Block_Types;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V at{10.5f,7,10.5f},player{16.5f,7,16.5f};
static int idx(B b){auto it=std::ranges::find(L::ingredients,b);return it==L::ingredients.end()?-1:int(it-L::ingredients.begin());}
static void rules(){
    unsigned checks=0;
    for(unsigned w=0;w<8;++w)ck(L::ingredient_index(w)==std::min(6u,w),"stick double weight");
    for(auto k:{P::Kind::None,P::Kind::Healing,P::Kind::Fire,P::Kind::Water,P::Kind::Speed})for(bool credit:{false,true})for(int level=0;level<4;++level){
        int count=0;for(unsigned r=0;r<10000;++r){count+=L::potion_drop(r,level,credit,k);++checks;}
        ck(count==(credit&&k!=P::Kind::None?850+100*level:0),"exact rare cutoffs");
        if(k!=P::Kind::None){auto b=L::potion(k);ck(is_drinkable(b)&&potion_of(b).has_value(),"real drinkable item");}
    }
    std::mt19937 rng(31337);auto roll=[&](int lo,int hi){return std::uniform_int_distribution<int>(lo,hi)(rng);};
    for(int level=0;level<4;++level){
        std::array<long long,7> totals{};
        for(int n=0;n<100000;++n){int sum=0,seen=0;
            L::append(roll,[&](B b,int count){int i=idx(b);ck(i>=0&&count>0&&count<=3*(2+level),"valid common count");ck(!(seen&(1<<i)),"same ingredient coalesced");seen|=1<<i;totals[i]+=count;sum+=count;},level,false,P::Kind::Healing);
            ck(sum<=3*(2+level),"mutually exclusive common rolls");
        }
        const double expected=(2.+level)/8.;
        for(int i=0;i<7;++i)ck(std::abs(double(totals[i])/100000-expected*(i==6?2.:1.))<.025,"weighted mean");
        std::cout<<"looting "<<level<<" total "<<std::accumulate(totals.begin(),totals.end(),0LL)<<" sticks "<<totals[6]<<'\n';
    }
    std::cout<<"PASS "<<checks<<" exact potion threshold checks, 400000 seeded common distributions.\n";
}
static W::Record record(V position,std::string name,float hp=1){W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(Hostile_Kind::Witch);r.tier=2;r.hp=hp;r.position=position;r.custom_name=std::move(name);ck(W::valid(r),"witch record");return r;}
static std::optional<W::Record> actor(Mobs_Update& m){std::ostringstream o;m.save_wild(o);std::istringstream i(o.str());W::Store s;s.load(i);std::optional<W::Record> r;s.each([&](auto& x){if(x.custom_name=="Witch fixture")r=x;});return r;}
static void native(Chunk_Manager& w){
    rules();int all_potion=0;unsigned cases=0;
    // Wounded resident witches start the actual healing drink before the
    // hit. An uninjured control never starts that drink.
    for(int mode=0;mode<4;++mode){
        int potions=0,items=0,mask=0;
        const int trials=mode==0?192:64;
        for(int n=0;n<trials;++n){
            auto r=record(at,"Witch fixture",mode==3?hostile_stats(Hostile_Kind::Witch).max_health:1.f);
            std::stringstream in;in<<W::magic<<'\n';W::write(in,r);Mobs_Update m;m.set_hostiles_enabled(true);m.load_wild(in);Dropped_Item_Manager d;Mob_Player_View v;
            v.position=player;v.alive=false;v.overworld=false;v.natural_spawning=false;v.survival=true;v.night=true;v.sky_brightness=0;v.mob_loot=mode!=2;
            for(int i=0;i<5;++i)m.update_tick(.05f,v,w,d);
            auto a=actor(m);ck(bool(a),"resident witch");
            Mob_Interact_Input hit;bool aimed=false;
            for(float height:{.2f,.35f,.55f,.8f,1.f,1.35f,1.6f,2.1f}){
                hit.eye=a->position+V(0,height,2);hit.look_dir={0,0,-1};
                if(m.aim(hit.eye,hit.look_dir,4)<0)continue;auto label=m.target_name_label();if(label&&label->text=="Witch fixture"){aimed=true;break;}
            }
            ck(aimed,"exact aimed witch");hit.left_click=hit.block_targets_entity=true;hit.survival=true;hit.projectile_damage=1000;hit.uncredited_projectile=mode==1;hit.world=&w;hit.player=v;hit.player.alive=true;hit.player.position=hit.eye;
            (void)m.interact(hit,d);ck(!actor(m),"lethal witch");
            int xp=0,total=0;for(const auto& i:d.get_items()){
                xp+=i.experience;if(i.experience)continue;
                const auto b=i.stack.type;
                if(b==B::Healing_Draught){ck(i.stack.count==1&&mode==0,"only credited active drink");++potions;continue;}
                const int k=idx(b);ck(k>=0,"only registered common ingredients");mask|=1<<k;total+=i.stack.count;
            }
            ck(total<=6&&(mode!=2||total==0),"bounded common pool and disabled rule");
            ck(xp==((mode==0||mode==3)?5:0),"credit XP");items+=total;++cases;
        }
        ck(mode==2?items==0:mask==127,"all seven common types if enabled");
        ck(mode==0?potions>0:potions==0,"only active credited sip");
        all_potion+=potions;std::cout<<"mode "<<mode<<" common "<<items<<" potions "<<potions<<'\n';
    }
    std::cout<<"PASS "<<cases<<" resident actual kills including "<<all_potion<<" legitimate healing drinks.\n";
}
int main(int argc,char**argv)try{
    ck(argc==3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];fs::path root=argv[2];World_File f(root/"world.json");auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        std::ifstream wi(root/"wild_mobs.txt"),di(root/"dropped_items.txt");ck(bool(wi)&&bool(di),"saved owners");W::Store s;s.load(wi);int alive=0;s.each([&](auto& x){if(x.custom_name.starts_with("Witch farm"))++alive;});ck(!alive,"all farm witches dead");
        Dropped_Item_Manager d;ck(d.load(di),"drops");int sum=0,mask=0;
        for(const auto& i:d.get_items()){ck(!i.experience,"no XP environmental farm");const int k=idx(i.stack.type);ck(k>=0,"farm only common ingredients");sum+=i.stack.count;mask|=1<<k;}
        ck(sum>0&&sum<=16*6&&std::popcount(unsigned(mask))>=3,"actual weighted farm common variety");std::cout<<"PASS actual farm "<<sum<<" ingredients across "<<std::popcount(unsigned(mask))<<" types; no potions/XP.\n";return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");World_Settings s;s.name="Witch loot";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.difficulty=1;s.day_time=.75f;s.has_player_position=true;s.player_x=player.x;s.player_y=mode=="seed"?705.f:7.f;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Daylight,false);ck(f.save(s),"world");
    Chunk_Block_Grid g;int floor=mode=="seed"?0:6;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,floor,z,B::Stone);
    if(mode=="seed")for(int n=0;n<16;++n){int x=10+3*(n%4),z=n<4?10:n<8?13:n<12?19:22;for(auto q:{glm::ivec2(1,0),glm::ivec2(-1,0),glm::ivec2(0,1),glm::ivec2(0,-1)})for(int y:{1,2})g.set(x+q.x,y,z+q.y,B::Stone);g.set(x,6,z,B::Anvil);}
    ck(f.save_chunk(0,mode=="seed"?22:0,0,key,g)&&f.flush_chunks(key),"floor");
    if(mode=="seed"){std::ofstream out(root/"wild_mobs.txt");out<<W::magic<<'\n';for(int n=0;n<16;++n)W::write(out,record({10.5f+3*(n%4),705.f,n<4?10.5f:n<8?13.5f:n<12?19.5f:22.5f},"Witch farm "+std::to_string(n)));ck(bool(out),"seed");return 0;}
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
