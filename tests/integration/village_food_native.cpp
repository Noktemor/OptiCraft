#include "mobs/village/Village_System.h"
#include "mobs/village/Village_Food.h"
#include "mobs/navigation/Navigation_System.h"
#include "entities/items/Dropped_Item.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/blocks/Bed_Mechanics.h"
#include "world/crafting/Crop_Manager.h"
#include <chrono>
#include <filesystem>
#include <iostream>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <map>
using B=Block_Types;using namespace std::chrono_literals;namespace F=Village_Food;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
struct State{unsigned residents=0;std::map<uint64_t,uint8_t> food,wheat;std::map<uint64_t,float> cooldown;};
static State state(const Village_System& v){
    std::istringstream in(v.serialize());std::string line;State s;
    while(std::getline(in,line)){if(line.starts_with("R ")){++s.residents;std::istringstream row(line.substr(2));uint64_t id;float x,y,z,age,hp,cooldown;int profession,hx,hy,hz,has_home,jx,jy,jz,has_job;ck(bool(row>>id>>x>>y>>z>>profession>>hx>>hy>>hz>>has_home>>jx>>jy>>jz>>has_job>>age>>hp>>cooldown),"resident row");s.cooldown[id]=cooldown;}else if(line.starts_with("F ")){std::istringstream row(line.substr(2));uint64_t id;uint8_t points;ck(F::read(row,id,points),"valid stored food");s.food[id]=points;}else if(line.starts_with("W ")){std::istringstream row(line.substr(2));uint64_t id;uint8_t n;ck(F::read_wheat(row,id,n),"valid wheat row");s.wheat[id]=n;}}
    return s;
}
static void rules(){
    using namespace F;uint8_t p=0;Item_Stack bread{B::Bread,7};
    ck(take(p,bread)&&p==24&&bread.count==1,"cap and leftover");ck(!take(p,bread)&&bread.count==1,"full no consumption");
    spend(p);ck(p==12&&willing(p),"first birth cost");spend(p);ck(p==0&&!willing(p),"second birth cost");
    Item_Stack carrot{B::Carrot,12},potato{B::Potato,5},beet{B::Beetroot,14},baked{B::Baked_Potato,7};
    ck(take(p,carrot)&&carrot.is_empty()&&p==12,"12 carrots");ck(take(p,potato)&&p==17&&potato.is_empty(),"potatoes");
    ck(take(p,beet)&&p==24&&beet.count==7,"beet partial");uint8_t empty=0;ck(!take(empty,baked)&&empty==0&&baked.count==7,"not edible to villager");
    for(unsigned n=1;n<=24;++n){std::ostringstream out;write(out,7,uint8_t(n));std::istringstream in(out.str().substr(2));uint64_t owner;uint8_t points=0;ck(read(in,owner,points)&&owner==7&&points==n,"food record");}
    for(const char* line:{"0 5","1 0","1 25","1 -1","1 2 3","1 x"}){std::istringstream in(line);uint64_t owner=0;uint8_t points=11;ck(!read(in,owner,points)&&points==11,"invalid row rejected");}
    for(unsigned d=0;d<=24;++d)for(unsigned r=0;r<=24;++r){
        uint8_t donor=uint8_t(d),receiver=uint8_t(r);const unsigned moved=F::share(donor,receiver);
        ck(moved==(d==24&&r<12?12-r:0)&&unsigned(donor)+unsigned(receiver)==d+r,"conservative sharing");
    }
    for(unsigned points=0;points<=24;++points)for(unsigned wheat=0;wheat<=2;++wheat)for(int count=1;count<=64;++count){
        uint8_t p=points,w=wheat;Item_Stack stack{B::Wheat,count};
        const bool took=take_wheat(p,w,stack);const int left=stack.is_empty()?0:stack.count;
        ck(p>=points&&p<=24&&w<=2&&(p-points)%4==0&&w+3*(p-points)/4+left==wheat+count&&took==(left<count),"exact wheat conservation");
    }
    std::cout<<"PASS 4800 wheat conversion balances, cap and partial stacks.\n";
    std::cout<<"PASS food values, charge/cap, 24 exact rows, 625 share cases and invalid controls.\n";
}
static constexpr glm::vec3 a{7.5f,705,10.5f},b{12.5f,705,10.5f},player{10.5f,705,13.5f};
static const char* base="VILLAGE_1 3\nR 1 7.5 705 10.5 0 0 0 0 0 0 0 0 0 600 20 0\nR 2 12.5 705 10.5 0 0 0 0 0 0 0 0 0 600 20 0\n";
static const char* farm_base="VILLAGE_1 3\nR 1 9.0 705 10.5 1 0 0 0 0 8 705 10 1 600 20 0\nR 2 10.7 705 10.5 0 0 0 0 0 0 0 0 0 600 20 0\n";
static const char* share_base="VILLAGE_1 3\nR 1 9.0 705 10.5 0 0 0 0 0 0 0 0 0 600 20 0\nR 2 10.7 705 10.5 0 0 0 0 0 0 0 0 0 600 20 0\n";
static void drop(Dropped_Item_Manager& d,glm::vec3 at,B type,int count,float delay=0.f){
    std::array<Item_Stack,1> items={Item_Stack{type,count}};
    std::function<void()> publish;
    ck(d.prepare_stack_batch(items,at,{0,0,0},delay,publish)&&bool(publish),"actual drop owner");publish();
}
static int quantity(Dropped_Item_Manager& d,B type){int n=0;for(const auto& i:d.get_items())if(i.stack.type==type)n+=i.stack.count;return n;}
static void advance(Village_System& v,Chunk_Manager& world,unsigned count){
    Mob_Nav::System nav;
    for(unsigned i=0;i<count;++i)v.tick(.05f,player,false,world,nav,{},[](glm::vec3,float,float){return false;});
}
static void setup(const std::filesystem::path& root,bool vacant,bool scene=false,bool sharing=false,bool farm=false){
    ck(std::filesystem::create_directory(root),"fresh world");
    World_File file(root/"world.json");World_Settings settings;settings.name="Village food";settings.seed=31337;settings.generation_algorithm=9;settings.hydrology_revision=2;settings.dimension="overworld";settings.game_mode="survival";settings.has_player_position=true;settings.player_x=player.x;settings.player_y=player.y;settings.player_z=player.z;ck(file.save(settings),"world settings");
    auto gen=std::make_shared<World_Generator>("Classic",settings.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    Chunk_Block_Grid room;for(int x=0;x<32;++x)for(int z=0;z<32;++z)room.set(x,0,z,B::Stone);
    for(int x=4;x<=16;++x)for(int z=4;z<=16;++z){
        if(x==4||x==16||z==4||z==16)for(int y=1;y<=2;++y)room.set(x,y,z,B::Stone);
        room.set(x,3,z,B::Stone);
    }
    room.set(4,1,10,B(299));room.set(4,2,10,B(299));room.set_meta(4,1,10,Block_Meta::facing_east);room.set_meta(4,2,10,Block_Meta::facing_east|8u);
    if(farm)room.set(8,1,10,B::Composter);
    room.set(8,1,14,B::Torch);for(int x:{9,10})for(int z:{12,13})room.set(x,1,z,B::Wheat_Crop_3); // all coordinate parities of the old farm scan
    // Actual matched bed halves; the existing house owner decides capacity.
    for(int x:{7,11,14}){if(!vacant&&x!=7)continue;
        room.set(x,1,7,B(420));room.set(x,1,8,B(420));
        room.set_meta(x,1,7,Block_Meta::facing_south);room.set_meta(x,1,8,Block_Meta::facing_south|Bed_Mechanics::kHead);
    }
    ck(file.save_chunk(0,22,0,key,room)&&file.flush_chunks(key),"room");
    if(scene){
        std::ofstream villagers(root/"villagers.txt");villagers<<(farm?std::string(farm_base)+"W 1 2\n":sharing?share_base:base);ck(bool(villagers),"seed actual villagers");
        Dropped_Item_Manager physical;if(farm)drop(physical,{9.0f,705,10.5f},B::Wheat,16);else if(sharing)drop(physical,{9.0f,705,10.5f},B::Bread,6);else{drop(physical,a,B::Bread,3);drop(physical,b,B::Carrot,12);}
        std::ofstream out(root/"dropped_items.txt");physical.save(out);ck(bool(out),"seed physical food");
        std::cout<<"PASS fresh game world with two residents and physical food.\n";return;
    }
    Chunk_Manager world(1,false);world.set_world_generator(gen);world.set_world_storage(file,key);world.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));world.set_load_radius(1);world.set_vertical_radius(1);
    const auto deadline=std::chrono::steady_clock::now()+30s;
    while(!world.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<deadline){world.update_player_position(player.x,player.y,player.z);std::this_thread::sleep_for(8ms);}
    ck(world.is_chunk_loaded(0,22,0)&&world.get_block_world(7,705,7)==B(420),"room loaded");
    // The same two owners can become willing from a single fully fed
    // donor; sharing conserves points even when no housing is available.
    Village_System shared;shared.deserialize(std::string(share_base)+"F 1 24\n");
    advance(shared,world,262);
    const auto exchanged=state(shared);
    if(vacant)ck(exchanged.residents==3&&exchanged.food.empty(),"single donor shared 12 and pair paid for child");
    else ck(exchanged.residents==2&&exchanged.food.at(1)==12&&exchanged.food.at(2)==12,"no housing, share preserved all 24 points");
    std::cout<<"PASS actual conservative sharing, "<<(vacant?"then birth":"without housing")<<".\n";
    if(!vacant){
        Village_System v;v.deserialize(std::string(base)+"F 1 12\nF 2 12\n");
        advance(v,world,262);
        const auto s=state(v);ck(s.residents==2&&s.food.at(1)==12&&s.food.at(2)==12,"no empty home, no food spent");
        std::cout<<"PASS no vacant bed no manual birth or food loss.\n";return;
    }
    Village_System hungry;hungry.deserialize(base);advance(hungry,world,262);
    ck(state(hungry).residents==2&&state(hungry).food.empty(),"no food means no birth");
    Village_System hungry_farmer;hungry_farmer.deserialize("VILLAGE_1 3\nR 1 7.5 705 10.5 1 0 0 0 0 0 0 0 0 600 20 0\nR 2 12.5 705 10.5 0 0 0 0 0 0 0 0 0 600 20 0\n");
    ck(world.get_block_world(9,705,12)==B::Wheat_Crop_3&&world.get_block_world(10,705,13)==B::Wheat_Crop_3,"mature crop controls resident");
        advance(hungry_farmer,world,262);ck(state(hungry_farmer).residents==2&&state(hungry_farmer).food.empty(),"farmer and mature crop cannot bypass real food");
    Village_System v;v.deserialize(base);Dropped_Item_Manager drops;
    drop(drops,a,B::Bread,7);drop(drops,b,B::Carrot,12);drop(drops,a,B::Stone,2);drop(drops,a,B::Bread,2,100.f);
    ck(v.collect_food(player,world,drops)==2,"both actual residents collect");
    auto s=state(v);ck(s.residents==2&&s.food.at(1)==24&&s.food.at(2)==12,"exact two resident stocks");
    ck(quantity(drops,B::Bread)==3&&quantity(drops,B::Carrot)==0&&quantity(drops,B::Stone)==2,"leftover plus delayed and nonfood untouched");
    const auto saved=v.serialize();
    Village_System restored;restored.deserialize(saved+"F 1 1\nF 2 25\nF 999 12\n");
    s=state(restored);ck(s.food.size()==2&&s.food.at(1)==24&&s.food.at(2)==12,"durable and duplicate/malformed ignored");
    advance(restored,world,262);
    s=state(restored);
    ck(s.residents==3&&s.food.at(1)==12&&!s.food.contains(2),"actual furnished home birth paid by both adults");
    ck(s.cooldown.at(1)>286.f&&s.cooldown.at(1)<=300.f&&s.cooldown.at(2)>286.f&&s.cooldown.at(2)<=300.f,"five-minute cooldown of real parents");
    Village_System rep;rep.deserialize(restored.serialize());ck(state(rep).cooldown==s.cooldown,"cooldown saved exactly");
    advance(restored,world,262);ck(state(restored).residents==3&&state(restored).food.at(1)==12,"cooldown and insufficient pair block second");
    // A child alone cannot claim thrown food.
    Village_System baby;baby.deserialize("VILLAGE_1 2\nR 1 7.5 705 10.5 0 0 0 0 0 0 0 0 0 0 20 0\n");
    Dropped_Item_Manager child_drop;drop(child_drop,a,B::Bread,3);
    ck(!baby.collect_food(player,world,child_drop)&&quantity(child_drop,B::Bread)==3,"child does not collect breeding food");
    std::cout<<"PASS actual physical food, persistence, manual furnished-home birth without farmer, exact spend and controls.\n";
    // Two real harvested crops leave a durable remainder, and the third
    // converts it to bread without publishing a second physical wheat item.
    ck(world.set_block_world(8,705,10,B::Composter),"composter");
    for(int x:{9,10,11}){ck(world.set_block_world(x,704,12,B::Farmland_Wet),"farm soil");ck(world.get_block_world(x,705,12)==B::Wheat_Crop_3||world.set_block_world(x,705,12,B::Wheat_Crop_3),"mature wheat");}
    Village_System farmer;farmer.deserialize(farm_base);Mob_Nav::System nav;Crop_Manager crops;
    auto tick=[&](Village_System& owner){return owner.tick(.05f,player,false,world,nav,{},[](glm::vec3,float,float){return false;},1.f,&crops);};
    const auto first=tick(farmer);ck(first.farm_drops.empty()&&state(farmer).wheat.at(1)==1,"first real harvest");
    for(int i=0;i<161;++i)tick(farmer);
    auto fs=state(farmer);ck(fs.wheat.at(1)==2&&fs.food.empty(),"second real harvest");
    Village_System farm_reloaded;farm_reloaded.deserialize(farmer.serialize()+"W 1 1\nW 2 3\nW 999 2\n");
    ck(state(farm_reloaded).wheat==fs.wheat,"wheat durable and malformed/duplicate ignored");
    const auto third=tick(farm_reloaded);fs=state(farm_reloaded);
    ck(third.farm_drops.empty()&&fs.wheat.empty()&&fs.food.at(1)==4,"third harvest makes exactly one bread");
    // Existing ground owner accepts wheat only for farmers, not a nearby resident.
    Village_System pickup;pickup.deserialize(farm_base);Dropped_Item_Manager wheat_drops;
    drop(wheat_drops,{9.f,705,10.5f},B::Wheat,24);drop(wheat_drops,{10.7f,705,10.5f},B::Wheat,2);
    ck(pickup.collect_food(player,world,wheat_drops)==1,"farmer takes physical wheat");
    fs=state(pickup);ck(fs.food.at(1)==24&&fs.wheat.at(1)==2&&quantity(wheat_drops,B::Wheat)==6&&!fs.food.contains(2),"capacity surplus and nonfarmer control");
    std::cout<<"PASS actual 3 harvests, reload 2 wheat, bread credit, pickup cap/leftover/nonfarmer.\n";
}
int main(int argc,char**argv)try{
    rules();ck((argc==2||argc==3)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    if(argc==3){
        const std::filesystem::path root=argv[2];
        if(std::string(argv[1])=="--seed"||std::string(argv[1])=="--seed-share"||std::string(argv[1])=="--seed-farm"){setup(root,true,true,std::string(argv[1])=="--seed-share",std::string(argv[1])=="--seed-farm");return 0;}
        ck(std::string(argv[1])=="--verify","known mode");
        std::ifstream in(root/"villagers.txt"),items(root/"dropped_items.txt");ck(bool(in)&&bool(items),"actual checkpoint owners");
        Village_System v;v.deserialize(std::string(std::istreambuf_iterator<char>(in),{}));
        const auto s=state(v);ck(s.residents==3&&s.food.empty()&&s.wheat.empty(),"actual child and both stocks spent");
        Dropped_Item_Manager d;ck(d.load(items)&&quantity(d,B::Bread)==0&&quantity(d,B::Carrot)==0&&quantity(d,B::Wheat)==0,"food not duplicated as physical item");
        std::cout<<"PASS actual game birth durably recorded and food consumed.\n";return 0;
    }
    const std::filesystem::path root=argv[1];ck(std::filesystem::create_directory(root),"fresh root");
    setup(root/"available",true);setup(root/"full",false);
    std::cout<<"PASS resident-food and actual birth ownership.\n";
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
