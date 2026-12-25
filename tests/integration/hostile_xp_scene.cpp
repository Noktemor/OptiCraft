#include "mobs/Hostile_Experience.h"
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
#include <bit>
#include <chrono>
#include <thread>
namespace fs=std::filesystem;namespace W=Wild_Mob_Save;using B=Block_Types;using K=Hostile_Kind;using V=glm::vec3;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr V at{8.5f,7,10.5f},player{8.5f,7,13.5f};
struct Case{K kind;unsigned tier;int gear,lo,hi;};
static constexpr Case cases[]={{K::Zombie,2,0,5,5},{K::Zombie,1,0,12,12},{K::Zombie,2,1,7,11},{K::Zombie,1,1,14,18},{K::Zombie,2,2,5,5},{K::Skeleton,2,0,6,8},{K::Skeleton,2,2,6,8},{K::Spider,2,0,5,5},{K::MineSpinner,2,0,5,5},{K::Witch,2,0,5,5},{K::DuneWorn,2,0,5,5},{K::RimeArcher,2,0,6,8},{K::Slime,0,0,1,1},{K::Slime,1,0,2,2},{K::Slime,2,0,4,4}};
static W::Record record(Case c,V p,const char* name){
    W::Record r;r.group=W::Group::Hostile;r.kind=unsigned(c.kind);r.tier=c.tier;r.position=p;r.hp=1;r.custom_name=name;
    Mob_Equipment gear;
    if(c.gear==1){gear.set(Mob_Equipment_Slot::Helmet,{B::Iron_Helmet,1});gear.set(Mob_Equipment_Slot::MainHand,{Zombie_Weapon::iron_sword,1});}
    if(c.gear==2){Item_Stack helmet{B::Iron_Helmet,1,3};helmet.custom_name="Returned helmet";ck(gear.equip_armor_from(helmet),"physical helmet");if(c.kind==K::Zombie){Item_Stack sword{Zombie_Weapon::iron_sword,1,5};sword.custom_name="Returned sword";ck(gear.equip_weapon_from(sword),"physical sword");}}
    W::capture_equipment(r,gear);ck(W::valid(r),"valid seeded hostile");return r;
}
static std::optional<W::Record> actor(Mobs_Update& m){std::ostringstream t;m.save_wild(t);std::istringstream in(t.str());W::Store st;st.load(in);std::optional<W::Record> a;st.each([&](auto& r){if(r.custom_name=="XP fixture")a=r;});return a;}
static int xp(const Dropped_Item_Manager& d){int n=0;for(const auto& i:d.get_items())n+=i.experience;return n;}
static void gear_rules(){
    unsigned cases=0;
    for(K kind:{K::Zombie,K::Skeleton})for(unsigned occupied=0;occupied<64;++occupied)for(unsigned recovered=0;recovered<64;++recovered){
        // Main hand + armor can be recovered; offhand has no pickup bit.
        if((recovered&~occupied)||(recovered&2u))continue;
        Mob_Equipment gear;for(unsigned i=0;i<6;++i)if(occupied&(1u<<i))gear.slots[i]={B::Iron_Helmet,1};
        gear.recoverable_weapon=recovered&1u;gear.recoverable_armor=uint8_t(recovered>>2);
        const unsigned n=std::popcount(occupied&~recovered)+(kind==K::Skeleton&&!(occupied&1u)?1u:0u);
        ck(Hostile_Experience::natural_gear(kind,&gear)==n,"natural gear ownership count");
        ck(Hostile_Experience::reward(kind,false,0,&gear,true,[](int lo,int){return lo;})==5+int(n),"minimum per equipment");
        ck(Hostile_Experience::reward(kind,false,0,&gear,true,[](int,int hi){return hi;})==5+3*int(n),"maximum per equipment");
        int rolls=0;ck(Hostile_Experience::reward(kind,false,0,&gear,false,[&](int lo,int){++rolls;return lo;})==0&&!rolls,"no XP rolls uncredited");++cases;
    }
    std::cout<<"PASS "<<cases<<" equipment masks and credit/min/max checks\n";
}
static void native(Chunk_Manager& w){
    gear_rules();unsigned tests=0;
    for(auto c:cases)for(int mode=0;mode<3;++mode){
        const auto r=record(c,at,"XP fixture");std::stringstream in;in<<W::magic<<'\n';W::write(in,r);
        Mobs_Update m;m.set_hostiles_enabled(true);m.load_wild(in);Dropped_Item_Manager drops;Mob_Player_View v;v.position=player;v.alive=false;v.overworld=false;v.natural_spawning=false;v.night=true;v.sky_brightness=0;v.survival=true;v.mob_loot=mode!=2;v.spawn_radius=16;
        for(int n=0;n<5;++n)m.update_tick(.05f,v,w,drops);
        const auto living=actor(m);ck(bool(living),"real resident");
        Mob_Interact_Input hit;bool aimed=false;
        for(float height:{.2f,.35f,.55f,.8f,1.f,1.35f,1.6f,2.1f}){
            hit.eye=living->position+V(0,height,2);hit.look_dir={0,0,-1};
            if(m.aim(hit.eye,hit.look_dir,4)<0)continue;auto label=m.target_name_label();if(label&&label->text=="XP fixture"){aimed=true;break;}
        }
        ck(aimed,"exact target");hit.left_click=hit.block_targets_entity=true;hit.survival=true;hit.projectile_damage=1000;hit.uncredited_projectile=mode==1;hit.world=&w;hit.player=v;hit.player.alive=true;hit.player.position=hit.eye;
        (void)m.interact(hit,drops);
        const int total=xp(drops);ck(mode==0?total>=c.lo&&total<=c.hi:total==0,"exact XP bounds and credit");
        int returned=0;for(const auto& i:drops.get_items())if(i.stack.custom_name=="Returned helmet"||i.stack.custom_name=="Returned sword")returned+=i.stack.count;
        ck(returned==(c.gear==2?(c.kind==K::Zombie?2:1):0),"recovered gear independent of XP");
        std::cout<<"kind "<<unsigned(c.kind)<<" tier "<<c.tier<<" gear "<<c.gear<<" mode "<<mode<<" xp "<<total<<" recovered "<<returned<<'\n';++tests;
    }
    std::cout<<"PASS "<<tests<<" actual lethal admissions and exact XP/credit bounds\n";
}
int main(int argc,char**argv)try{
    ck(argc>=3&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");std::string mode=argv[1];fs::path root=argv[2];
    const std::string kind=argc>3?argv[3]:"adult";bool young=kind=="young";bool automatic=kind=="auto";
    World_File f(root/"world.json");auto gen=std::make_shared<World_Generator>("Classic",31337,Dimension_Id::Superflat);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);auto key=gen->get_storage_key();
    if(mode=="verify"){
        std::ifstream mobs(root/"wild_mobs_superflat.txt"),di(root/"dropped_items_superflat.txt"),inv(root/"inventory.txt");
        ck(bool(mobs)&&bool(di),"saved owners");W::Store st;st.load(mobs);bool alive=false;st.each([&](auto& r){if(r.custom_name=="XP fixture")alive=true;});ck(!alive,"actual hostile dead");
        Dropped_Item_Manager d;ck(d.load(di),"saved drops");Inventory i;i.set_mode(Game_Mode::Survival);if(inv)i.deserialize(std::string(std::istreambuf_iterator<char>(inv),{}));
        int total=xp(d)+int(i.total_xp());int expected=automatic?0:young?12:5;ck(total==expected,"total physical plus collected exact XP");
        std::cout<<"PASS actual "<<kind<<" total XP "<<total<<'\n';return 0;
    }
    ck((mode=="native"||mode=="seed")&&fs::create_directories(root),"fresh");World_Settings s;s.name="Hostile experience";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="superflat";s.game_mode="survival";s.difficulty=1;s.day_time=.75f;s.has_player_position=true;s.player_x=player.x;s.player_y=player.y;s.player_z=player.z;s.game_rules.set(World_Game_Rules::Rule::Mob_Spawning,false);s.game_rules.set(World_Game_Rules::Rule::Daylight,false);ck(f.save(s),"world");
    Chunk_Block_Grid g;for(int x=0;x<32;++x)for(int z=0;z<32;++z)g.set(x,6,z,B::Stone);
    if(mode=="seed"&&!automatic){for(int z=8;z<=17;++z)for(int y=7;y<=9;++y){g.set(7,y,z,B::Stone);g.set(9,y,z,B::Stone);}for(int y=7;y<=9;++y)g.set(8,y,8,B::Stone);}
    if(mode=="seed"&&automatic){for(int x=6;x<=10;++x)for(int z=9;z<=11;++z)for(int y=7;y<=9;++y)if(x==10||z==9||z==11||y==9)g.set(x,y,z,B::Stone);}
    ck(f.save_chunk(0,0,0,key,g)&&f.flush_chunks(key),"floor");
    if(mode=="seed"){
        std::ofstream out(root/"wild_mobs_superflat.txt");out<<W::magic<<'\n';W::write(out,record({K::Zombie,young?1u:2u,0,0,0},automatic?V(9.5f,7,10.5f):at,"XP fixture"));ck(bool(out),"seed actor");
        if(!automatic)return 0;
    }
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    for(int i=0;i<2000&&!w.is_chunk_loaded(0,0,0);++i){w.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,0,0),"resident");
    if(mode=="seed"){ck(w.set_block_world(7,7,10,B::Copper_Dispenser,1),"dispenser");auto* e=w.get_block_entity(7,7,10);ck(e,"slot");e->slots[0]={B::Arrow,1};ck(w.save_all(),"save container");return 0;}
    native(w);
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
