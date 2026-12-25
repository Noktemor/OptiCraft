#include "entities/player/Item_Stack_Transfer.h"
#include "mobs/village/Village_System.h"
#include "mobs/village/Village_Offer_Value.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/Inventory_Codec.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <iostream>
using B=Block_Types;using R=Inventory::Exchange_Result;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static constexpr const char* resident="VILLAGE_1 2\nR 1 16.5 705 14.5 3 0 0 0 0 17 705 14 1 600 20 0\nT 1 M4 3 0 0 0 0 -2147483648 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n";
static int qty(const Inventory& inv,B type){
    int n=0;for(size_t k=0;k<inv.get_panel_slot_count();++k){auto s=inv.get_panel_slot(k);if(s.type==type)n+=s.count;}return n;
}
static int exact(const Inventory& inv,const Item_Stack& target){
    int n=0;for(size_t k=0;k<inv.get_panel_slot_count();++k){auto s=inv.get_panel_slot(k);if(Item_Stack_Transfer::same(s,target))n+=s.count;}return n;
}
static void open(Village_System& v){
    const glm::vec3 eye{16.5f,706.f,16.5f};std::string f;
    ck(v.aim(eye,{0,0,-1},5.f)>=0&&v.interact(true,false,eye,{},true,f)&&v.trade_open()&&v.trader()->profession==Village::Profession::Librarian,"open exact librarian");
}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3||argc==4)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    const auto listing=Village::offer_value(Village::Profession::Librarian,1,3);
    const auto price=listing.offer.cost_count;
    ck(listing.output.type==B::Enchanted_Book&&listing.extra_cost==B::Book&&listing.extra_count==1,"book and emeralds");
    if(argc==2&&std::string(argv[1])=="native"){
        std::array<unsigned,Enchanting::kind_count> distribution{};
        for(uint64_t i=1;i<=4096;++i){
            auto a=Village::offer_value(Village::Profession::Librarian,1,i),b=Village::offer_value(Village::Profession::Librarian,1,i);
            if(a.output.type!=B::Enchanted_Book)continue;
            ck(Item_Stack_Transfer::same(a.output,b.output)&&a.offer.cost_count==b.offer.cost_count&&Enchanting::valid_registered_ranks(a.output),"stable valid listing");
            int found=0;for(const auto& def:Enchanting::catalog)if(const int rank=Enchanting::level(a.output,def.id);rank){
                ++found;++distribution[unsigned(def.id)];const int f=def.table?1:2;ck(a.offer.cost_count>=std::min(64,(2+3*rank)*f)&&a.offer.cost_count<=std::min(64,(6+13*rank)*f),"reference book price band");
            }
            ck(found==1,"one rank");
        }
        for(auto n:distribution)ck(n>0,"whole catalog reachable");
        Village_System v;v.deserialize(resident);open(v);
        Inventory bag;bag.set_mode(Game_Mode::Survival);Dropped_Item_Manager rewards;std::string f;
        ck(bag.add_resource(B::Emerald,price*2),"emeralds");
        ck(!v.trade(1,bag,f,nullptr,nullptr,&rewards)&&qty(bag,B::Emerald)==price*2&&rewards.size()==0&&v.trader()->stock.remaining(Village::Profession::Librarian,1)==listing.offer.max_uses,"no ordinary book no debit");
        Item_Stack named{B::Book,1};named.custom_name="Keep my book";ck(bag.try_add_stack_exact(named),"named book");
        ck(!v.trade(1,bag,f,nullptr,nullptr,&rewards)&&exact(bag,named)==1&&qty(bag,B::Emerald)==price*2,"name protected");
        ck(bag.add_resource(B::Book,1),"plain book");
        ck(v.trade(1,bag,f,nullptr,nullptr,&rewards)&&qty(bag,B::Emerald)==price&&qty(bag,B::Book)==1&&exact(bag,named)==1&&exact(bag,listing.output)==1&&rewards.size()==1&&v.trader()->stock.remaining(Village::Profession::Librarian,1)==listing.offer.max_uses-1,"actual double cost exact result");
        const auto saved=v.serialize();Village_System reopened;reopened.deserialize(saved);open(reopened);
        ck(reopened.trader()->stock.remaining(Village::Profession::Librarian,1)==listing.offer.max_uses-1&&Item_Stack_Transfer::same(Village::offer_value(reopened.trader()->profession,1,reopened.trader()->stock.key).output,listing.output),"stable reload offer");
        Inventory full;full.set_mode(Game_Mode::Survival);
        for(size_t k=0;k<full.get_panel_slot_count();++k)*full.get_panel_slot_mutable(k)={B::Stone,64};
        *full.get_panel_slot_mutable(0)={B::Emerald,64};*full.get_panel_slot_mutable(1)={B::Book,64};
        ck(!reopened.trade(1,full,f,nullptr,nullptr,&rewards)&&qty(full,B::Emerald)==64&&qty(full,B::Book)==64&&rewards.size()==1,"full result rollback");
        *full.get_panel_slot_mutable(1)={B::Book,1};
        ck(reopened.trade(1,full,f,nullptr,nullptr,&rewards)&&qty(full,B::Emerald)==64-price&&qty(full,B::Book)==0&&exact(full,listing.output)==1&&rewards.size()==2,"freed extra payment slot receives book");
        Inventory again;again.deserialize(full.serialize());ck(exact(again,listing.output)==1,"enchanted output codec");
        std::cout<<"PASS 4096 resident offers, every enchant, named book protection, two payments, full inventory, XP and reload. Price "<<price<<".\n";return 0;
    }
    const std::filesystem::path root=argv[1];const std::string mode=argv[2];
    if(mode=="verify"){
        std::ifstream inv(root/"inventory.txt"),villagers(root/"villagers.txt"),drops(root/"dropped_items.txt");
        ck(bool(inv)&&bool(villagers)&&bool(drops),"saved owners");
        Inventory b;b.deserialize(std::string(std::istreambuf_iterator<char>(inv),{}));
        ck(qty(b,B::Emerald)==64-price&&qty(b,B::Book)==0&&exact(b,listing.output)==1,"real exact two payments and book rank");
        Village_System v;v.deserialize(std::string(std::istreambuf_iterator<char>(villagers),{}));open(v);ck(v.trader()->stock.remaining(Village::Profession::Librarian,1)==listing.offer.max_uses-1,"one stock");
        Dropped_Item_Manager d;ck(d.load(drops),"physical XP");
        int xp=b.total_xp();for(const auto& item:d.get_items())xp+=item.experience;
        ck(xp>=3&&xp<=6&&(argc==3||xp==std::stoi(argv[3])),"exact experience");
        std::cout<<"PASS live librarian book, price "<<price<<" plus book, rank exact, XP "<<xp<<".\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Librarian books";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5f;s.player_y=705;s.player_z=16.5f;
    World_File file(root/"world.json");ck(file.save(s),"settings");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        if(cx==0&&cz==0){b.set(17,1,14,B(427));for(int h=1;h<=2;++h){b.set(15,h,14,B::Stone);b.set(16,h,13,B::Stone);}}
        ck(file.save_chunk(cx,22,cz,key,b),"platform");
    }ck(file.flush_chunks(key),"flush");
    std::ofstream out(root/"villagers.txt");out<<resident;ck(bool(out),"resident");
    std::cout<<"PASS actual seeded librarian.\n";return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
