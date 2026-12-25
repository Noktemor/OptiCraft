#include "mobs/village/Village_Trade_Stock.h"
#include <cassert>
#include <sstream>
#include <iostream>
int main(){
    using namespace Village;
    for(unsigned x=0;x<=250;++x){
        unsigned expected=1+(x>=10)+(x>=70)+(x>=150)+(x>=250);
        assert(merchant_level(x)==expected);
    }
    unsigned valid=0; 
    for(unsigned p=1;p<=8;++p)for(uint64_t key=1;key<=512;++key){
        auto profession=Profession(p);
        Trade_Stock s;s.key=key;
        for(unsigned level=1;level<=5;++level){
            const unsigned a=2*(level-1),b=a+1;
            assert(career_pool(profession,level).size()>0);
            if(career_pool(profession,level).size()>1)assert(offer_choice(profession,a,key)!=offer_choice(profession,b,key));
            else assert(!offer_at(profession,b,key).cost);
            assert(trade_slot(trade_output_id(a))==int(a)&&trade_slot(trade_output_id(b))==int(b));
            const auto offer=offer_at(profession,a,key);
            assert(offer.cost&&offer.result&&offer.max_uses&&offer.merchant_xp);
            assert(s.level()==1&&!s.available(2));
            valid+=std::min<size_t>(2,career_pool(profession,level).size());
        }
        assert(s.reroll()&&s.key!=key);
        s.key=key;
        for(unsigned level=1;level<=5;++level){
            s.xp=rank_xp[level-1];s.trades=uint16_t(level-1);
            if(level==1)assert(!s.locked_profession());
            unsigned slot=(level-1)*2;
            assert(s.available(slot)&&s.available(slot+1)&&!s.available(slot+2));
            const auto cap=s.capacity(profession,slot);
            const auto before=s.xp;
            const auto offer=offer_at(profession,slot,key);
            for(unsigned n=0;n<cap;++n)assert(s.consume(profession,slot));
            unsigned obtained=std::min(rank_xp.back(),unsigned(before)+cap*offer.merchant_xp);
            assert(s.xp==obtained&&s.locked_profession()&&!s.reroll()&&!s.consume(profession,slot));
            assert(!s.remaining(profession,slot)&&s.remaining(profession,slot+1)==s.capacity(profession,slot+1));
            std::ostringstream out;s.write(out,7);std::istringstream in(out.str().substr(2));
            uint64_t id=0;Trade_Stock read;
            assert(Trade_Stock::read(in,id,read)&&id==7&&read.valid(profession)&&read.xp==s.xp&&read.key==key&&read.uses==s.uses);
            assert(read.tick(profession,15,0,true));
            assert(!read.any_used()&&read.xp==s.xp);
            read.demand={};read.last_probe=-Trade_Stock::work_probe_seconds;read.last_day=Trade_Stock::no_day;read.last_restock=0;read.restocks_today=0;
            s=read;
        }
    }
    Trade_Stock s;s.key=17;uint64_t id=0;
    for(const char* malformed:{"1 M2 0 1 1 0 0 0 0 0 0 0 0 0 0 0","1 M2 1 0 1 0 0 0 0 0 0 0 0 0 0 0","1 M2 1 5 9 0 0 0 1 0 0 0 0 0 0 0","1 M2 1 5 251 0 0 0 0 0 0 0 0 0 0 0","1 M2 1 5 9 -1 0 0 0 0 0 0 0 0 0 0"}){
        std::istringstream in(malformed);assert(!Trade_Stock::read(in,id,s)&&s.key==17);
    }
    for(const auto& [row,xp]:std::array<std::pair<const char*,unsigned>,3>{{{"1 3 0 0 0",6},{"1 0 0 0 0 0 0 0 4",10},{"1 0 0 0 0 0 0 0 10 0 0 0",70}}}){
        std::istringstream in(row);assert(Trade_Stock::read(in,id,s)&&s.xp==xp&&s.locked_profession()&&!s.any_used());
    }
    // Chart contracts occupy the prior vacant second slots at ranks 3/5.
    for(uint64_t key=1;key<=512;++key){
        Trade_Stock chart;chart.key=key;chart.xp=10;chart.trades=10;
        assert(!chart.available(5)&&!chart.available(9));
        chart.xp=70;
        const auto ocean=offer_at(Profession::Surveyor,5,key);
        const auto forest=offer_at(Profession::Surveyor,9,key);
        assert(ocean.modifier==Offer_Modifier::Ocean_Map&&ocean.cost_count==13&&ocean.extra_cost==1179&&ocean.extra_count==1&&ocean.max_uses==12&&ocean.merchant_xp==10);
        assert(forest.modifier==Offer_Modifier::Heathwatch_Map&&forest.cost_count==14&&forest.extra_count==1&&forest.max_uses==12&&forest.merchant_xp==30);
        assert(chart.available(5)&&!chart.available(9));
        for(unsigned n=0;n<12;++n)assert(chart.consume(Profession::Surveyor,5));
        assert(!chart.remaining(Profession::Surveyor,5)&&!chart.consume(Profession::Surveyor,5));
        chart.xp=250;assert(chart.remaining(Profession::Surveyor,9)==12);
    }
    assert(trade_slot(703)<0&&trade_slot(704)<0);
    std::cout<<"PASS 251 XP boundaries, "<<valid<<" selected offers across 4096 careers, per-offer capacities, durable keys and rank, migration, invalid rows.\n";
}
