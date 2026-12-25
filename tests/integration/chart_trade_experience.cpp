#include "mobs/village/Village_Trade_Reward.h"
#include "mobs/village/Village_System.h"
#include "world/survey/Ocean_Chart.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
using B=Block_Types;using R=Inventory::Exchange_Result;using K=Survey_Map::Landmark_Kind;using Reward=Village_Trade_Reward::Reward;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static Ocean_Chart::Reward_Hook hook(Reward& r){return {Reward::prepare_callback,Reward::commit_callback,&r};}
static int xp(const Dropped_Item_Manager& d){int count=0;for(const auto&i:d.get_items()){ck(i.experience>=3&&i.experience<=6,"trade orb range");count+=i.experience;}return count;}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3||argc==4)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    if(argc==2&&std::string(argv[1])=="native"){
        using namespace Ocean_Chart;Survey_Map::Store maps;Dropped_Item_Manager drops;
        Inventory bag;bag.set_mode(Game_Mode::Survival);std::mt19937 rng{12345};const auto before=rng;
        auto buy_at=[&](bool forest,int x,int z,Dropped_Item_Manager* owner){
            Reward r{owner,{0,8,0},rng};
            return forest?Heathwatch_Chart::buy(bag,maps,x,z,nullptr,nullptr,hook(r)):
                Ocean_Chart::buy(bag,maps,x,z,nullptr,nullptr,hook(r));
        };
        ck(buy_at(false,100,200,&drops)==R::Insufficient&&maps.stage_id()==1&&drops.size()==0&&rng==before,"lack currency");
        for(size_t k=0;k<bag.get_panel_slot_count();++k)*bag.get_panel_slot_mutable(k)={B::Stone,64};
        *bag.get_panel_slot_mutable(0)={currency,64};
        *bag.get_panel_slot_mutable(3)={Ocean_Chart::compass,2};
        ck(buy_at(true,400,500,&drops)==R::Full&&maps.stage_id()==1&&drops.size()==0&&rng==before,"full dest");
        *bag.get_panel_slot_mutable(1)={};*bag.get_panel_slot_mutable(2)={};
        ck(buy_at(true,1000000000,0,&drops)==R::Rejected&&maps.stage_id()==1&&drops.size()==0&&rng==before&&bag.get_panel_slot(0).count==64,"invalid landmark leaves RNG, payment and reward untouched");
        Ocean_Chart::Reward_Hook denied{+[](void*)noexcept{return false;},nullptr,nullptr};
        ck(Ocean_Chart::buy(bag,maps,200,100,nullptr,nullptr,denied)==R::Rejected&&maps.stage_id()==1&&drops.size()==0,"denied reward preflight prevents chart");
        ck(buy_at(false,100,200,&drops)==R::Success&&maps.stage_id()==2&&drops.size()==1,"ocean map and orb");
        ck(buy_at(true,-400,300,&drops)==R::Success&&maps.stage_id()==3&&drops.size()==2&&maps.find(1)->landmark_kind==K::Ocean&&maps.find(2)->landmark_kind==K::Heathwatch,"heathwatch map and orb");
        ck(bag.get_panel_slot(0).count==64-Ocean_Chart::price-Heathwatch_Chart::price,"actual currency debit");
        int sum=xp(drops);ck(sum>=6&&sum<=12,"two rewards");
        std::stringstream save;ck(maps.save(save),"map save");Survey_Map::Store restored;ck(restored.open(save)&&restored.size()==2&&restored.find(2)->landmark_world()==std::pair{-400,300},"map markers persist");
        Inventory loaded;loaded.deserialize(bag.serialize());ck(loaded.has_resource(k_filled_survey_map,2),"two durable maps");
        Inventory creative;creative.set_mode(Game_Mode::Creative);ck(creative.add_resource(currency,Ocean_Chart::price)&&creative.add_resource(Ocean_Chart::compass,1),"creative currency and compass");
        Reward creative_hook{&drops,{0,8,0},rng};ck(Ocean_Chart::buy(creative,maps,0,0,nullptr,nullptr,hook(creative_hook))==R::Success&&drops.size()==2,"creative no reward even if offered hook");
        Survey_Map::Store selected;Inventory input;input.set_mode(Game_Mode::Survival);
        ck(input.add_resource(currency,27)&&input.prepare_trade_inputs(currency,compass),"physical emerald input");
        const auto missing=input.serialize();
        ck(Ocean_Chart::exchange_chart(input,selected,100,200,13,K::Ocean,nullptr,nullptr,{},true,false)==R::Insufficient&&input.serialize()==missing&&selected.stage_id()==1,"missing compass is atomic");
        ck(input.add_resource(compass,2)&&input.prepare_trade_inputs(currency,compass),"both physical items");
        input.set_carried_stack({B::Stone,1});const auto blocked=input.serialize();
        ck(Ocean_Chart::exchange_chart(input,selected,100,200,13,K::Ocean,nullptr,nullptr,{},true,false)==R::Full&&input.serialize()==blocked&&selected.stage_id()==1,"occupied cursor cannot spend or allocate a map");
        input.set_carried_stack({});
        ck(Ocean_Chart::exchange_chart(input,selected,100,200,13,K::Ocean,nullptr,nullptr,{},true,false)==R::Success&&input.get_carried_stack().survey_id==1&&selected.stage_id()==2,"physical output cursor holds actual map");
        input.drop_carried_into_inventory();ck(input.prepare_trade_inputs(currency,compass),"refill physical inputs for second selection");
        ck(Ocean_Chart::exchange_chart(input,selected,-400,300,14,K::Heathwatch,nullptr,nullptr,{},true,true)==R::Success&&selected.stage_id()==3&&input.has_resource(k_filled_survey_map,2),"shift output holds second real map");
        ck(input.get_craft_slot(0).is_empty()&&input.get_craft_slot(1).is_empty(),"exact 27 emeralds and two compasses spent");
        std::cout<<"PASS both chart purchases, XP "<<sum<<", rejected/full/invalid/no-reward/creative unchanged and exact map save.\n";return 0;
    }
    const std::filesystem::path path=argv[1];const std::string mode=argv[2];
    if(mode=="verify"){
        std::ifstream chart(path/"survey_maps.bin",std::ios::binary),inv(path/"inventory.txt"),drop(path/"dropped_items.txt");
        ck(bool(chart)&&bool(inv)&&bool(drop),"durable maps, bag, drops");
        Inventory b;b.deserialize(std::string(std::istreambuf_iterator<char>(inv),{}));
        Survey_Map::Store store;ck(store.open(chart)&&store.size()==2,"two durable map IDs");
        ck(store.find(1)->landmark_kind==K::Ocean&&store.find(2)->landmark_kind==K::Heathwatch,"both landmark kinds");
        ck(b.has_resource(k_filled_survey_map,2)&&!b.has_resource(Ocean_Chart::currency),"exact payment and two maps");
        Dropped_Item_Manager d;ck(d.load(drop),"physical XP");const int total=b.total_xp()+xp(d);
        ck(total>=6&&total<=12&&(argc==3||total==std::stoi(argv[3])),"exact two purchased rewards");
        std::ifstream residents(path/"villagers.txt");Village_System v;v.deserialize(std::string(std::istreambuf_iterator<char>(residents),{}));
        ck(v.boat_resident(1)&&v.boat_resident(1)->stock.xp==250&&v.boat_resident(1)->stock.uses[5]==1&&v.boat_resident(1)->stock.uses[9]==1&&v.boat_resident(1)->reputation.score()==4,"both charts consume stock and grant trade reputation");
        ck(!b.has_resource(Ocean_Chart::compass),"both compasses consumed");
        std::cout<<"PASS real ocean and heathwatch charts, saved exact XP "<<total<<".\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(path),"fresh world");
    World_Settings s;s.name="Chart trade";s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=705;s.player_z=16.5f;s.classic_landmarks=true;s.heathwatch_landmarks=true;
    std::unique_ptr<World_Generator> g;
    for(uint32_t seed:{31337u,12095u,777u,12345u,1u,17u}){
        auto candidate=std::make_unique<World_Generator>("Classic",seed,Dimension_Id::Overworld);
        candidate->set_generation_algorithm(9);candidate->set_hydrology_revision(2);candidate->set_classic_landmarks(true);candidate->set_heathwatch_landmarks(true);
        const auto ocean=candidate->locate_ocean_landmark(16,14),forest=candidate->locate_heathwatch_landmark(16,14);
        if(ocean&&forest){g=std::move(candidate);s.seed=seed;std::cout<<"World seed "<<seed<<" chart sites "<<ocean->x<<","<<ocean->z<<" and "<<forest->x<<","<<forest->z<<'\n';break;}
    }ck(bool(g),"both natural landmarks found");
    World_File file(path/"world.json");ck(file.save(s),"settings");
    const auto key=g->get_storage_key();for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        if(cx==0&&cz==0){b.set(17,1,14,B(1175));for(int h=1;h<=2;++h){b.set(15,h,14,B::Stone);b.set(16,h,13,B::Stone);}}
        ck(file.save_chunk(cx,22,cz,key,b),"platform");
    }ck(file.flush_chunks(key),"flush");
    std::ofstream out(path/"villagers.txt");out<<"VILLAGE_1 2\nR 1 16.5 705 14.5 7 0 0 0 0 17 705 14 1 600 20 0\nT 1 M4 1 50 250 0 0 -2147483648 0";for(int n=0;n<20;++n)out<<" 0";out<<'\n';ck(bool(out),"surveyor");
    return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
