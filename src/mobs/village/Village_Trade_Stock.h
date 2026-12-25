#pragma once
#include "mobs/village/Village_Rules.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <istream>
#include <limits>
#include <ostream>
#include <sstream>
#include <string>

namespace Village {
struct Trade_Stock {
    static constexpr double work_probe_seconds=15.0;
    static constexpr double restock_spacing_seconds=120.0;
    static constexpr double quota_reset_seconds=600.0;
    static constexpr int32_t no_day=std::numeric_limits<int32_t>::min();
    static constexpr int32_t demand_limit=1000000;
    std::array<uint8_t,trade_offer_count> uses{};
    uint16_t trades=0; // actual completed exchanges; never used as rank XP
    uint16_t xp=0;
    uint64_t key=0; // assigned from world and resident identity
    std::array<int32_t,trade_offer_count> demand{};
    double last_probe=-work_probe_seconds,last_restock=0;
    int32_t last_day=no_day;
    uint8_t restocks_today=0;
    // Old M2 rows had an accumulated work timer, now read only for migration.
    float work=0.f;

    unsigned level()const noexcept{return merchant_level(xp);}
    bool advanced()const noexcept{return level()>=2;}
    bool expert()const noexcept{return level()>=4;}
    bool locked_profession()const noexcept{return trades!=0;}
    bool available(unsigned slot)const noexcept{
        return slot<trade_offer_count&&offer_rank(slot)<=level();
    }
    unsigned capacity(Profession p,unsigned slot)const noexcept{return offer_at(p,slot,key).max_uses;}
    unsigned remaining(Profession p,unsigned slot)const noexcept{
        unsigned cap=capacity(p,slot);
        return available(slot)&&cap>uses[slot]?cap-uses[slot]:0;
    }
    bool any_used()const noexcept{return std::any_of(uses.begin(),uses.end(),[](auto n){return n!=0;});}
    bool consume(Profession p,unsigned slot)noexcept{
        if(!remaining(p,slot))return false;
        const auto offer=offer_at(p,slot,key);
        ++uses[slot];
        record_trade(offer.merchant_xp);
        return true;
    }
    void record_trade(unsigned merchant_xp)noexcept{
        if(trades<UINT16_MAX)++trades;
        xp=uint16_t(std::min(rank_xp.back(),unsigned(xp)+merchant_xp));
    }
    // A job can be rerolled only before the first transaction.
    bool reroll()noexcept{
        if(locked_profession())return false;
        key=trade_mix(key);if(!key)key=1;
        uses={};demand={};work=0.f;last_probe=-work_probe_seconds;last_restock=0;last_day=no_day;restocks_today=0;xp=0;return true;
    }
    static int adjusted_price(const Offer& offer,int32_t d,int special,int max_stack) noexcept {
        // Evaluate with the same single-precision multiplier as the reference;
        // signed demand can lower premiums to zero but never below base.
        const float raw=float(int64_t(offer.cost_count)*d)*offer.price_multiplier;
        const int64_t premium=std::max<int64_t>(0,int64_t(std::floor(raw)));
        return int(std::clamp(int64_t(offer.cost_count)+premium+special,int64_t(1),int64_t(std::max(1,max_stack))));
    }
    int price(unsigned slot,const Offer& offer,int max_stack,int special=0)const noexcept {
        return adjusted_price(offer,slot<demand.size()?demand[slot]:0,special,max_stack);
    }
    void update_demand(Profession p)noexcept{
        for(unsigned i=0;i<trade_offer_count;++i){
            if(!available(i))continue;
            demand[i]=int32_t(std::clamp(int64_t(demand[i])+2*int(uses[i])-int(capacity(p,i)),
                -int64_t(demand_limit),int64_t(demand_limit)));
        }
    }
    // The shared simulation clock is monotonic, unlike /time set. Missing a
    // work period does not make inventory refresh while the resident is away.
    bool tick(Profession p,double now,int32_t day,bool at_work)noexcept{
        if(!at_work||!std::isfinite(now)||now<0||now<last_probe+work_probe_seconds)return false;
        last_probe=now;
        bool restored=false;
        const bool reset=now>last_restock+quota_reset_seconds||(last_day!=no_day&&day>last_day);
        last_day=day;
        if(reset){
            const unsigned missed=2-restocks_today;
            if(missed){restored=any_used();uses={};for(unsigned n=0;n<missed;++n)update_demand(p);}
            restocks_today=0;last_restock=now;
        }
        if(any_used()&&(restocks_today==0||(restocks_today<2&&now>last_restock+restock_spacing_seconds))){
            update_demand(p);uses={};last_restock=now;++restocks_today;restored=true;
        }
        return restored;
    }
    bool valid(Profession p)const noexcept{
        if(xp>rank_xp.back()||(!trades&&xp)||restocks_today>2||
           !std::isfinite(last_probe)||last_probe < -work_probe_seconds||last_probe>1e12||
           !std::isfinite(last_restock)||last_restock<0||last_restock>1e12||
           (restocks_today&&last_day==no_day))return false;
        unsigned sum=0;
        for(unsigned i=0;i<uses.size();++i){
            if((uses[i]||demand[i])&&!available(i))return false;
            if(uses[i]>capacity(p,i)||demand[i]<-demand_limit||demand[i]>demand_limit)return false;
            sum+=uses[i];
        }
        return sum<=trades;
    }
    void write(std::ostream& out,uint64_t id)const{
        if(!key&&!trades&&!any_used())return;
        out<<"T "<<id<<" M4 "<<key<<' '<<trades<<' '<<xp<<' ';
        const auto precision=out.precision();out.precision(std::numeric_limits<double>::max_digits10);
        out<<last_probe<<' '<<last_restock<<' '<<last_day<<' '<<unsigned(restocks_today);
        out.precision(precision);
        for(auto u:uses)out<<' '<<unsigned(u);
        for(auto d:demand)out<<' '<<d;
        out<<'\n';
    }
    static bool read(std::istream& in,uint64_t& id,Trade_Stock& out){
        std::string marker;if(!(in>>id>>marker)||!id)return false;
        Trade_Stock candidate;
        if(marker=="M2"||marker=="M3"||marker=="M4"){
            unsigned n,x;
            if(!(in>>candidate.key>>n>>x)||!candidate.key||n>UINT16_MAX||x>rank_xp.back()||(!n&&x))return false;
            if(marker!="M2"){
                unsigned count;
                if(!(in>>candidate.last_probe>>candidate.last_restock>>candidate.last_day>>count)||count>2||
                   !std::isfinite(candidate.last_probe)||candidate.last_probe< -work_probe_seconds||candidate.last_probe>1e12||
                   !std::isfinite(candidate.last_restock)||candidate.last_restock<0||candidate.last_restock>1e12||
                   (count&&candidate.last_day==no_day))return false;
                candidate.restocks_today=uint8_t(count);
            }else if(!(in>>candidate.work)||!std::isfinite(candidate.work)||candidate.work<0||candidate.work>=30.f)return false;
            candidate.trades=uint16_t(n);candidate.xp=uint16_t(x);
            unsigned used=0;
            for(unsigned i=0;i<trade_offer_count;++i){
                unsigned v;if(!(in>>v)||v>16||(v&&!candidate.available(i)))return false;
                candidate.uses[i]=uint8_t(v);used+=v;
            }
            if(used>n||(!used&&candidate.work!=0))return false;
            if(marker!="M2")for(unsigned i=0;i<trade_offer_count;++i){
                if(!(in>>candidate.demand[i])||candidate.demand[i]<-demand_limit||candidate.demand[i]>demand_limit||
                   (candidate.demand[i]&&!candidate.available(i)))return false;
            }
            candidate.work=0;
            // A prior catalog used different candidates at the same ordinal.
            // Preserve proven career progress, not the unrelated stock/demand.
            if(marker!="M4"){candidate.uses={};candidate.demand={};candidate.restocks_today=0;candidate.last_probe=-work_probe_seconds;candidate.last_restock=0;candidate.last_day=no_day;}
        }else{
            // The former fixed 3-tier catalog is retired. The proven old
            // progress migrates to a rank; consumed slots cannot refer to
            // the new randomized goods and are deliberately reset.
            unsigned a,b,c,d=0,e=0,f=0,g=0,h=0,i=0,done=0;float progress;
            std::istringstream first(marker);
            if(!(first>>a)||!first.eof()||!(in>>b>>c>>progress)||a>8||b>8||c>8||
               !std::isfinite(progress)||progress<0||progress>=30.f)return false;
            if(!in.eof())in>>std::ws;
            if(!in.eof()){
                if(!(in>>d>>e>>f>>done)||d>8||e>8||f>8||done>10)return false;
                if(!in.eof())in>>std::ws;
                if(!in.eof()){
                    if(!(in>>g>>h>>i)||g>8||h>8||i>8)return false;
                }
            }else done=std::min(4u,a+b+c);
            const unsigned total=a+b+c+d+e+f+g+h+i;
            if((!total&&!done)||done<std::min(4u,total)||(done<4&&(d||e||f))||(done<10&&(g||h||i)))return false;
            candidate.trades=uint16_t(std::max(done,total));
            candidate.xp=done>=10?70:done>=4?10:uint16_t(done*2);
        }
        if(!in.eof())in>>std::ws;
        if(!in.eof()||in.bad())return false;
        out=candidate;return true;
    }
};
}
