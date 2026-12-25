#include "mobs/village/Village_System.h"
#include "mobs/village/Village_Offer_Value.h"
#include "entities/player/Item_Stack_Transfer.h"
#include "entities/items/Dropped_Item.h"
#include "world/storage/World_File.h"
#include "world/generation/World_Generator.h"
#include "world/chunks/Chunk.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iostream>
#include <stdexcept>
#include <set>
using B=Block_Types;using P=Village::Profession;
static void ck(bool b,const char*m){if(!b)throw std::runtime_error(m);}
static int count(const Inventory& inv,B t){int n=0;for(size_t k=0;k<inv.get_panel_slot_count();++k){const auto s=inv.get_panel_slot(k);if(s.type==t)n+=s.count;}return n;}
static int exact(const Inventory& inv,const Item_Stack& t){int n=0;for(size_t k=0;k<inv.get_panel_slot_count();++k){const auto s=inv.get_panel_slot(k);if(Item_Stack_Transfer::same(s,t))n+=s.count;}return n;}
static std::string seed(P p,unsigned rank,uint64_t key){
    std::ostringstream out;
    out<<"VILLAGE_1 2\nR 1 16.5 705 14.5 "<<int(p)<<" 0 0 0 0 17 705 14 1 600 20 0\nT 1 M4 "<<key<<' '<<(rank>1?50:0)<<' '<<Village::rank_xp[rank-1]<<" 0 0 -2147483648 0";
    for(int n=0;n<20;++n)out<<" 0";out<<'\n';return out.str();
}
static void open(Village_System& v){
    std::string feedback;const glm::vec3 eye{16.5f,706,16.5f};
    ck(v.aim(eye,{0,0,-1},5)>=0&&v.interact(true,false,eye,{},true,feedback)&&v.trade_open(),"actual resident owner");
}
int main(int argc,char**argv)try{
    ck((argc==2||argc==3||argc==4)&&Atlas_Registry::get_instance().load_all("assets/atlases",false)>0,"assets");
    if(argc==2&&std::string(argv[1])=="native"){
        unsigned tested=0,charts=0,enchanted_books=0,gear=0,dyed=0,tipped=0,dual=0,one=0;
        for(unsigned p=1;p<=8;++p)for(unsigned rank=1;rank<=5;++rank){
            const auto profession=P(p);const auto pool=Village::career_pool(profession,rank);
            ck(!pool.empty(),"nonempty actual adapted pool");
            if(pool.size()==1)++one;
            std::set<unsigned> seen;
            for(uint64_t key=1;key<=4096&&seen.size()<pool.size();++key)for(unsigned n=0;n<2;++n){
                const unsigned slot=2*(rank-1)+n;
                const unsigned selected=Village::offer_choice(profession,slot,key);
                auto o=Village::offer_value(profession,slot,key);
                if(selected>=pool.size()){ck(!o.offer.cost,"no repeated offer when pool only one");continue;}
                if(!seen.insert(selected).second)continue;
                ck(o.offer.cost&&o.offer.result&&o.offer.cost_count>0&&o.output.count>0&&o.offer.max_uses&&o.offer.merchant_xp&&
                    Block_Registry::get_instance().is_known(o.offer.cost)&&Block_Registry::get_instance().is_known(o.offer.result),"registered offer and valid amount");
                const auto same=Village::offer_value(profession,slot,key);
                ck(Item_Stack_Transfer::same(o.output,same.output)&&o.offer.cost_count==same.offer.cost_count,"stable per-resident modified offer");
                using M=Village::Offer_Modifier;
                if(o.offer.modifier==M::Book){++enchanted_books;ck(Enchanting::has_rank_data(o.output)&&Enchanting::valid_registered_ranks(o.output)&&o.extra_cost==B::Book,"book with persistent enchant and payment");}
                if(o.offer.modifier==M::Equipment){++gear;ck(Enchanting::has_rank_data(o.output)&&Enchanting::valid_registered_ranks(o.output)&&o.offer.cost_count>=pool[selected].cost_count+pool[selected].modifier_min&&o.offer.cost_count<=std::min(64,pool[selected].cost_count+pool[selected].modifier_max),"gear with valid enchants and price surcharge");}
                if(o.offer.modifier==M::Dye){++dyed;ck(o.output.leather_color&&valid_leather_color(o.output),"original dyed equipment");}
                if(o.offer.modifier==M::Tipped){++tipped;ck(Arrow_Ammo::tipped(o.output.type)&&o.extra_cost==B::Arrow&&o.extra_count==5,"actual tipped ammunition and extra payment");}
                Village_System v;v.deserialize(seed(profession,rank,key));open(v);
                if(Village::chart_modifier(o.offer.modifier)){
                    Inventory bag;bag.set_mode(Game_Mode::Survival);std::string feedback;
                    ck(bag.add_resource(B(o.offer.cost),o.offer.cost_count)&&bag.add_resource(o.extra_cost,o.extra_count),"chart offer funds");
                    const auto before=bag.serialize();ck(!v.trade(slot,bag,feedback)&&before==bag.serialize()&&!v.trader()->stock.uses[slot],"no generic mint for chart placeholder");
                    ++charts;continue;
                }
                const auto paid=v.trader()->stock.price(slot,o.offer,max_stack_for(B(o.offer.cost)));
                Inventory bag;bag.set_mode(Game_Mode::Survival);
                ck(bag.add_resource(B(o.offer.cost),paid),"primary input");std::string feedback;
                if(o.extra_count){
                    ++dual;const auto before=bag.serialize();
                    ck(!v.trade(slot,bag,feedback)&&bag.serialize()==before&&!v.trader()->stock.uses[slot],"missing second input no debit");
                    ck(bag.add_resource(o.extra_cost,o.extra_count),"second input");
                }
                ck(v.trade(slot,bag,feedback)&&v.trader()->stock.uses[slot]==1&&exact(bag,o.output)==o.output.count,"real selected exchange");
                Village_System reload;reload.deserialize(v.serialize());open(reload);
                const auto after=Village::offer_value(profession,slot,reload.trader()->stock.key);
                ck(reload.trader()->stock.uses[slot]==1&&exact(bag,after.output)==after.output.count&&after.offer.cost_count==o.offer.cost_count,"modified offer reload");
                ++tested;
            }
            ck(seen.size()==pool.size(),"every mapped candidate selectable");
        }
        ck(tested==106&&charts==2&&enchanted_books&&gear&&dyed&&tipped&&dual&&one,"full catalog coverage");
        std::cout<<"PASS "<<tested<<" independently transacted mapped candidates and "<<charts<<" chart entries requiring map-store allocation; "<<one<<" single-item pools; "<<enchanted_books<<" books, "<<gear<<" enchanted gear, "<<dyed<<" dyed armor, "<<tipped<<" tipped trade, "<<dual<<" dual payments.\n";return 0;
    }
    const std::filesystem::path root=argv[1];const std::string mode=argv[2];
    if(mode=="verify"){
        std::ifstream inv(root/"inventory.txt"),residents(root/"villagers.txt"),drops(root/"dropped_items.txt");ck(bool(inv)&&bool(residents)&&bool(drops),"saved trade");
        Inventory bag;bag.deserialize(std::string(std::istreambuf_iterator<char>(inv),{}));
        Village_System v;v.deserialize(std::string(std::istreambuf_iterator<char>(residents),{}));open(v);
        ck(count(bag,B::Gravel)==0&&count(bag,B::Emerald)==0&&count(bag,B(1300))==10&&v.trader()->stock.uses[0]==1&&v.trader()->stock.xp==1,"10 gravel+one emerald for ten flint");
        Dropped_Item_Manager reward;ck(reward.load(drops),"orbs");int xp=bag.total_xp();for(const auto& d:reward.get_items())xp+=d.experience;
        ck(xp>=3&&xp<=6&&(argc==3||xp==std::stoi(argv[3])),"single reward");
        std::cout<<"PASS actual fletcher 10 gravel + 1 emerald -> 10 flint.\n";return 0;
    }
    ck(mode=="seed"&&std::filesystem::create_directories(root),"fresh world");
    World_Settings s;s.name="Fletcher double payment";s.seed=31337;s.generation_algorithm=9;s.hydrology_revision=2;s.dimension="overworld";s.game_mode="survival";s.has_player_position=true;s.player_x=16.5;s.player_y=705;s.player_z=16.5;
    World_File file(root/"world.json");ck(file.save(s),"world");
    World_Generator g("Classic",s.seed,Dimension_Id::Overworld);g.set_generation_algorithm(9);g.set_hydrology_revision(2);const auto key=g.get_storage_key();
    for(int cx=-1;cx<=1;++cx)for(int cz=-1;cz<=1;++cz){
        Chunk_Block_Grid b;for(int x=0;x<32;++x)for(int z=0;z<32;++z)b.set(x,0,z,B::Stone);
        if(cx==0&&cz==0){b.set(17,1,14,B(530));for(int h=1;h<=2;++h){b.set(15,h,14,B::Stone);b.set(16,h,13,B::Stone);}}
        ck(file.save_chunk(cx,22,cz,key,b),"platform");
    }ck(file.flush_chunks(key),"flush");
    std::ofstream out(root/"villagers.txt");out<<seed(P::Archer,1,1);ck(bool(out),"trade seed");return 0;
}catch(const std::exception&e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
