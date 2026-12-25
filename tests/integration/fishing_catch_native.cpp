#include "world/fishing/Fishing_Catch.h"
#include "world/storage/Inventory_Codec.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/player/Item_Stack_Transfer.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>
using B=Block_Types;
using namespace Fishing_Loot;
static void ck(bool good,const char* why){if(!good)throw std::runtime_error(why);}
static bool same(const Item_Stack& a,const Item_Stack& b){
    return a.count==b.count&&a.type==b.type&&a.damage==b.damage&&Enchanting::same_ranks(a,b);
}
int main(int argc,char**argv)try{
    ck(Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    if(argc==3){
        const auto seed=unsigned(std::stoul(argv[1]));
        std::mt19937 rng(seed);
        const auto roll=std::uniform_int_distribution<unsigned>(0,99)(rng);
        const auto type=select(roll,rng(),true,Habitat::Ocean);
        const auto expected=materialize(type,group(roll,true),needs_quality(type)?rng():0u);
        std::ifstream in(std::filesystem::path(argv[2])/"inventory.txt");ck(bool(in),"saved inventory");
        std::string bytes{std::istreambuf_iterator<char>(in),{}};
        Inventory inv;inv.set_mode(Game_Mode::Survival);inv.deserialize(bytes);
        unsigned found=0,plain_rod=0;
        for(size_t i=0;i<inv.get_panel_slot_count();++i){
            auto s=inv.get_panel_slot(i);
            found+=same(s,expected);
            plain_rod+=s.type==B::Fishing_Rod&&!Enchanting::has_rank_data(s)&&s.damage==1;
        }
        ck(found==1&&plain_rod==1,"one expected catch and exactly one wear on used rod");
        std::cout<<"PASS saved "<<get_block_props(type).name<<" damage="<<expected.damage<<" ranks="<<Enchanting::hud_rank_total(expected)<<" original rod damage=1.\n";
        return 0;
    }
    std::mt19937 rnd(1029837);
    unsigned total=0;
    for(auto h:{Habitat::Inland,Habitat::Ocean,Habitat::Marsh})
        for(bool open:{false,true})
            for(unsigned roll:{0u,84u,85u,94u,95u,99u})
                for(unsigned v=0;v<24;++v){
                    const auto category=group(roll,open);
                    const auto type=select(roll,v,open,h);
                    const auto item=materialize(type,category,rnd());
                    ck(World_Transaction::item_codec_detail::valid(item),"valid actual codec");
                    ck(Fish_Food::raw(type)==(category==Group::Fish),"fish category unchanged");
                    if(category==Group::Junk){
                        ck(!Enchanting::has_rank_data(item),"junk not enchanted");
                        if(type==B::Fishing_Rod||type==B::Leather_Boots)
                            ck(item.damage>=effective_max_durability(item)*60/100&&item.damage<effective_max_durability(item),"worn ordinary gear");
                    }
                    if(category==Group::Treasure&&(type==B::Bow||type==B::Fishing_Rod)){
                        ck(item.damage>0&&item.damage<effective_max_durability(item),"usable treasure gear");
                        ck(type==B::Bow?item.enchant_bow_force>=1:item.enchant_water_call>=1,"guaranteed appropriate enchantment");
                    }
                    Inventory inv;inv.set_mode(Game_Mode::Survival);*inv.get_panel_slot_mutable(0)=item;
                    Inventory copy;copy.set_mode(Game_Mode::Survival);copy.deserialize(inv.serialize());
                    ck(same(item,copy.get_panel_slot(0)),"damage and enchantment roundtrip");
                    ++total;
                }
    ck(total==864,"all cases");
    std::cout<<"PASS "<<total<<" actual catalog/codec/round-trip cases, worn gear and legal treasure ranks.\n";
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
