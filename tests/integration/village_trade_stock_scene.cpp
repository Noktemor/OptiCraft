#include "mobs/village/Village_System.h"
#include "mobs/village/Village_Offer_Value.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "entities/items/Dropped_Item.h"
#include "mobs/navigation/Navigation_System.h"
#include "world/chunks/Chunk_Manager.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "utils/text/Localization.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <chrono>
#include <map>
using B=Block_Types;using P=Village::Profession;namespace fs=std::filesystem;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static int count(const Inventory& i,B b){int n=0;for(size_t k=0;k<i.get_panel_slot_count();++k){auto s=i.get_panel_slot(k);if(s.type==b)n+=s.count;}return n;}
static int exact(const Inventory& i,const Item_Stack& a){int n=0;for(size_t k=0;k<i.get_panel_slot_count();++k){auto s=i.get_panel_slot(k);if(Item_Stack_Transfer::same(s,a))n+=s.count;}return n;}
static std::string read(fs::path p){std::ifstream f(p);ck(bool(f),"save exists");return {std::istreambuf_iterator<char>(f),{}};}
static std::string resident(unsigned p=8,unsigned xp=0,uint64_t key=10,unsigned done=0,unsigned used=0,float work=0){
    std::ostringstream o;
    o<<"VILLAGE_1 3\nR 1 16.5 705 14.5 "<<p<<" 0 0 0 0 17 705 14 1 600 20 0\n";
    o<<"T 1 M4 "<<key<<' '<<done<<' '<<xp<<' '<<(work>0?-15:0)<<" 0 -2147483648 0 "<<used<<" 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n";
    return o.str();
}
static void open(Village_System& v){
    const glm::vec3 eye{16.5f,706.f,16.5f};std::string f;
    ck(v.aim(eye,{0,0,-1},5.f)>=0&&v.interact(true,false,eye,{},true,f)&&v.trade_open()&&v.trader()->id==1,"actual trade owner");
}
static void pay(Inventory& bag,const Village::Offer_Value& o){
    ck(bag.add_resource(B(o.offer.cost),std::min(o.offer.cost_count,max_stack_for(B(o.offer.cost)))),"primary payment");
    if(o.extra_count)ck(bag.add_resource(o.extra_cost,o.extra_count),"extra payment");
}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3||argc==4)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    auto root=fs::path(argv[1]);const std::string mode=argc>=3?argv[2]:"seed";
    if(mode=="--verify"||mode=="--verify-ui"||mode=="--verify-master-ui"||mode=="--verify-demand-ui"||mode=="--verify-rep-good"||mode=="--verify-rep-bad"||mode=="--verify-shift-ui"){
        Village_System v;v.deserialize(read(root/"villagers.txt"));
        const auto* r=v.boat_resident(1);ck(r&&r->stock.key==10,"same resident and stable key");
        if(mode=="--verify"){
            const auto* other=v.boat_resident(2);
            ck(!r->stock.any_used()&&r->stock.xp==10&&other&&other->stock.uses[0]==1&&r->stock.restocks_today==1,"only actual workstation restocks");
            std::cout<<"PASS actual work restores stock not XP.\n";return 0;
        }
        if(mode=="--verify-shift-ui"){
            Inventory bag;bag.deserialize(read(root/"inventory.txt"));
            ck(r->stock.uses[0]==12&&r->stock.xp==12&&r->stock.trades==12&&r->stock.level()==2&&r->reputation.score()==24&&
               count(bag,B::Emerald)==8&&count(bag,B(156))==24&&bag.get_craft_slot(0).is_empty()&&bag.get_craft_slot(1).is_empty(),"real bulk bounded by stock, leftover returned");
            std::ifstream drops(root/"dropped_items.txt");Dropped_Item_Manager d;ck(bool(drops)&&d.load(drops),"XP save");int xp=bag.total_xp();for(const auto& orb:d.get_items())xp+=orb.experience;
            ck(xp>=41&&xp<=77&&(argc==3||xp==std::stoi(argv[3])),"twelve rewards plus promotion");
            std::cout<<"PASS actual shift traded 12 times, 24 copper wire, 8 emeralds returned, inventory closed cleanly.\n";return 0;
        }
        if(mode=="--verify-rep-good"||mode=="--verify-rep-bad"){
            const bool good=mode=="--verify-rep-good";Inventory bag;bag.deserialize(read(root/"inventory.txt"));
            ck(r->reputation.score()==(good?127:-23)&&r->stock.uses[1]==1&&r->stock.xp==72&&
               count(bag,B(1120))==(good?38:30)&&count(bag,B::Emerald)==1,"actual reputation price and durable first-trade gossip");
            std::cout<<"PASS actual reputation price "<<(good?26:34)<<"; base 32, exact payment and saved score "<<r->reputation.score()<<".\n";return 0;
        }
        if(mode=="--verify-demand-ui"){
            const auto o=Village::offer_at(P::Cleric,1,10);
            Inventory b;b.deserialize(read(root/"inventory.txt"));
            ck(r->stock.demand[1]==16&&r->stock.price(1,o,64)==57&&r->stock.restocks_today==1&&r->stock.uses[1]==1&&r->stock.xp==72&&count(b,B(1120))==7&&count(b,B::Emerald)==1,"actual replenished price and paid amount");
            std::cout<<"PASS actual base32 -> 57, one purchase, remaining7, persisted demand16.\n";return 0;
        }
        const bool master=mode=="--verify-master-ui";const unsigned n=master?9:2;
        ck(r->stock.level()==(master?5:2)&&r->stock.uses[0]==1&&r->stock.uses[n]==1&&r->stock.trades==7&&r->stock.xp==(master?250:15),"actual unlock and chosen stock");
        const auto a=Village::offer_value(P::Cleric,0,10),b=Village::offer_value(P::Cleric,n,10);
        Inventory bag;bag.deserialize(read(root/"inventory.txt"));
        ck(count(bag,B::Emerald)==10-a.offer.cost_count-b.offer.cost_count&&exact(bag,a.output)==a.output.count&&exact(bag,b.output)==b.output.count,"exact actual exchange");
        std::ifstream drops(root/"dropped_items.txt");Dropped_Item_Manager rewards;ck(bool(drops)&&rewards.load(drops),"saved XP orbs");
        int xp=bag.total_xp();for(const auto& d:rewards.get_items())xp+=d.experience;
        ck(xp>=11&&xp<=17&&(argc==3||xp==std::stoi(argv[3])),"two physical rewards");
        std::cout<<"PASS persistent rank "<<r->stock.level()<<" XP "<<r->stock.xp<<", two actual exchanges and player XP "<<xp<<".\n";return 0;
    }
    const bool ui=mode=="--seed-ui"||mode=="--seed-master-ui"||mode=="--seed-demand-ui"||mode=="--seed-rep-good"||mode=="--seed-rep-bad"||mode=="--seed-shift-ui";
    ck(!fs::exists(root)&&fs::create_directories(root),"fresh world");
    World_Settings s;s.name="Village stock";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=705.f;s.player_z=ui?16.5f:18.5f;
    World_File f(root/"world.json");ck(f.save(s),"world");
    auto gen=std::make_shared<World_Generator>("Classic",s.seed,Dimension_Id::Overworld);gen->set_generation_algorithm(9);gen->set_hydrology_revision(2);const auto key=gen->get_storage_key();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        if(cx==0&&cz==0){
            b.set(17,1,14,B::Alchemy_Station);
            if(ui){for(int h=1;h<=2;++h){b.set(15,h,14,B::Stone);b.set(16,h,13,B::Stone);}}
        }
        ck(f.save_chunk(cx,22,cz,key,b),"platform");
    }
    ck(f.flush_chunks(key),"flush");
    const auto scenario=resident(8,10,10,5,1,29.9f)+
        "R 2 22.5 705 14.5 8 0 0 0 0 23 705 14 1 600 20 0\nT 2 M4 10 5 10 -15 0 -2147483648 0 1 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n";
    {std::ofstream out(root/"villagers.txt");if(mode=="--seed-demand-ui")
        out<<"VILLAGE_1 3\nR 1 16.5 705 14.5 8 0 0 0 0 17 705 14 1 600 20 0\nT 1 M4 10 16 70 -15 0 -2147483648 0 0 16 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n";
      else if(mode=="--seed-shift-ui")out<<resident(8,0,10,0);
      else if(mode=="--seed-rep-good"||mode=="--seed-rep-bad")
        out<<resident(8,70,10,16)<<(mode=="--seed-rep-good"?"Q 1 0 0 25 20 0 0 -60\n":"Q 1 0 25 0 0 0 0 -60\n");
      else out<<(ui?resident(8,mode=="--seed-master-ui"?249:9,10,5):scenario);ck(bool(out),"seed stock");}
    if(mode!="--native"){std::cout<<"PASS fresh trade scene.\n";return 0;}
    Localization::get().set_language("en");
    // Actual inventory exchange at every rank and all 80 selected slots.
    unsigned checked=0;
    for(unsigned p=1;p<=8;++p){
        for(unsigned target=2;target<=5;++target){
            const unsigned at=Village::rank_xp[target-1]-1;const unsigned slot=(target-2)*2;
            Village_System v;v.deserialize(resident(p,at,5,5));open(v);
            ck(v.trader()->stock.level()==target-1,"starting rank");
            Inventory bag;bag.set_mode(Game_Mode::Survival);std::string msg;
            const auto offer=Village::offer_value(P(p),slot,5);
            const auto locked=Village::offer_value(P(p),(target-1)*2,5);pay(bag,locked);
            const auto before=bag.serialize();
            ck(!v.trade((target-1)*2,bag,msg)&&bag.serialize()==before&&v.trader()->stock.xp==at,"locked exchange not charged");
            bag=Inventory{};bag.set_mode(Game_Mode::Survival);pay(bag,offer);
            Dropped_Item_Manager rewarded;const auto token=v.trade_token();
            ck(v.trade(slot,bag,msg,nullptr,nullptr,&rewarded)&&v.trade_token()!=token&&v.trader()->effects.has(Status_Effect::Regeneration)&&v.trader()->stock.level()==target&&v.trader()->stock.uses[slot]==1&&exact(bag,offer.output)==offer.output.count,"actual XP unlock");
            int award=0;for(const auto& orb:rewarded.get_items())award+=orb.experience;ck(award>=8&&award<=11,"promotion XP bonus");
            Village_System again;again.deserialize(v.serialize());open(again);
            ck(again.trader()->stock.level()==target&&again.trader()->stock.key==5&&again.trader()->stock.uses[slot]==1&&again.trade_token()==v.trade_token(),"rank and selection reload");
        }
        for(unsigned slot=0;slot<Village::trade_offer_count;++slot){
            Village_System v;v.deserialize(resident(p,250,7,50));open(v);
            const auto offer=Village::offer_value(P(p),slot,7);if(!offer.offer.cost)continue;Inventory bag;bag.set_mode(Game_Mode::Survival);pay(bag,offer);std::string msg;
            ck(v.trade(slot,bag,msg)&&exact(bag,offer.output)==offer.output.count&&v.trader()->stock.uses[slot]==1,"actual candidate exchange");++checked;
        }
    }
    std::cout<<"PASS 32 rank transitions and "<<checked<<" purchases across eight careers.\n";
    Village_System v;v.deserialize(resident(8,9,10,5));open(v);
    const auto listing=Village::offer_value(P::Cleric,0,10);
    Inventory full;full.set_mode(Game_Mode::Survival);for(size_t i=0;i<full.get_panel_slot_count();++i)*full.get_panel_slot_mutable(i)={B::Stone,64};
    *full.get_panel_slot_mutable(0)={B::Emerald,64};std::string msg;Dropped_Item_Manager rewards;
    ck(!v.trade(0,full,msg,nullptr,nullptr,&rewards)&&v.trader()->stock.xp==9&&rewards.size()==0&&count(full,B::Emerald)==64,"atomic failed exchange");
    // World owner: contracted resident retains profession when workstation is
    // replaced; a novice gets the new job and a different durable selection.
    Chunk_Manager w(1,false);w.set_texture_atlas(*Atlas_Registry::get_instance().get_atlas("blocks_main"));w.set_world_generator(gen);w.set_world_storage(f,key);w.set_vertical_radius(1);
    const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(25);
    while(!w.is_chunk_loaded(0,22,0)&&std::chrono::steady_clock::now()<deadline){w.update_player_position(16.5f,705,18.5f);std::this_thread::sleep_for(std::chrono::milliseconds(5));}
    ck(w.is_chunk_loaded(0,22,0)&&w.get_block_world(17,705,14)==B::Alchemy_Station,"worksite");
    Mob_Nav::System nav;
    auto tick=[&](Village_System& vs,bool night){vs.tick(.1f,{16.5f,705,18.5f},night,w,nav,{},[](glm::vec3,float,float){return false;});};
    Village_System restock;restock.deserialize(scenario);tick(restock,true);tick(restock,false);
    ck(!restock.boat_resident(1)->stock.any_used()&&restock.boat_resident(1)->stock.xp==10&&restock.boat_resident(1)->stock.restocks_today==1&&restock.boat_resident(2)->stock.uses[0]==1,"independent actual work");
    Village_System violence;violence.deserialize(scenario);
    const glm::vec3 eye{16.5f,706.f,16.5f};
    ck(violence.aim(eye,{0,0,-1},5.f)>=0,"actual villager target");
    ck(violence.interact(false,true,eye,{},true,msg,1.f,{},nullptr,{},false,&w,false)&&violence.boat_resident(1)->reputation.score()==0,"uncredited injury has no player penalty");
    ck(violence.interact(false,true,eye,{},true,msg,1.f,{},nullptr,{},false,&w,true)&&violence.boat_resident(1)->reputation.score()==-25,"credited injury creates negative gossip");
    ck(violence.interact(false,true,eye,{},true,msg,100.f,{},nullptr,{},false,&w,true)&&violence.boat_resident(2)->reputation.score()==-125,"visible witness observes credited death");
    Village_System saved_violence;saved_violence.deserialize(violence.serialize());
    ck(saved_violence.boat_resident(2)->reputation.score()==-125,"witness state durable");
    Village_System gossip;gossip.deserialize(resident(8,10,10,5)+"Q 1 0 0 25 0 0 0 -60\nR 2 16.5 705 15.1 8 0 0 0 0 23 705 14 0 600 20 0\n");
    for(int n=0;n<12;++n)tick(gossip,false);
    ck(gossip.boat_resident(2)->reputation.values[Village::Reputation::Minor_Positive]==20&&gossip.boat_resident(2)->reputation.last_share>=0,"actual near resident transfers reduced gossip");
    const auto shared=gossip.boat_resident(2)->reputation.last_share;
    for(int n=0;n<25;++n)tick(gossip,false);
    ck(gossip.boat_resident(2)->reputation.score()==20&&gossip.boat_resident(2)->reputation.last_share==shared,"social cooldown avoids stacking");
    ck(w.set_block_world(17,705,14,B(533)),"replace worksite");
    Village_System locked;locked.deserialize(resident(8,10,10,5));Village_System novice;novice.deserialize(resident(8,0,10,0));
    for(int n=0;n<15;++n){tick(locked,false);tick(novice,false);}
    ck(locked.boat_resident(1)->profession==P::Cleric&&!locked.boat_resident(1)->has_job&&locked.boat_resident(1)->stock.key==10,"traded career fixed despite replaced worksite");
    ck(novice.boat_resident(1)->profession==P::Farmer&&novice.boat_resident(1)->has_job&&novice.boat_resident(1)->stock.key!=10,"novice changed profession and rolled selection");
    Village_System recovered;recovered.deserialize(novice.serialize());
    ck(recovered.boat_resident(1)->stock.key==novice.boat_resident(1)->stock.key,"untraded reroll saved");
    std::cout<<"PASS rejected exchange no XP/stock, genuine restock, profession lock, direct/witnessed reputation and social transfer.\n";
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
