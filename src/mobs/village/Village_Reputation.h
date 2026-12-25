#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <istream>
#include <ostream>
#include <limits>
namespace Village {
// The single-player trading reputation of one resident. Values are separated
// so curing cannot accumulate permanent discounts beyond its cap and ordinary
// trading can decay without losing long-term gratitude.
struct Reputation {
    enum Type:unsigned {Major_Negative,Minor_Negative,Minor_Positive,Major_Positive,Trading,Count};
    inline static constexpr std::array<int,Count> weights{-5,-1,1,5,1};
    inline static constexpr std::array<unsigned,Count> caps{100,200,25,20,25};
    inline static constexpr std::array<unsigned,Count> decay{10,20,1,0,2};
    inline static constexpr std::array<unsigned,Count> transfer_decay{10,20,5,20,20};
    std::array<uint16_t,Count> values{};
    double last_decay=0,last_share=-60;
    int score()const noexcept{
        int sum=0;for(unsigned i=0;i<Count;++i)sum+=weights[i]*int(values[i]);return sum;
    }
    bool add(Type t,unsigned amount)noexcept{
        const auto old=values[t];values[t]=uint16_t(std::min(caps[t],unsigned(old)+amount));return old!=values[t];
    }
    void trade()noexcept{add(Trading,2);}
    void hurt()noexcept{add(Minor_Negative,25);}
    void witnessed_death()noexcept{add(Major_Negative,25);}
    void cured()noexcept{add(Major_Positive,20);add(Minor_Positive,25);}
    void step(double now)noexcept{
        if(!std::isfinite(now)||now<0)return;
        if(last_decay==0){last_decay=now;return;}
        if(now<last_decay+1200)return;
        last_decay=now;
        for(unsigned i=0;i<Count;++i){
            const unsigned left=values[i]>decay[i]?values[i]-decay[i]:0;
            values[i]=uint16_t(left>=2?left:0);
        }
    }
    // Weight by strength, select up to ten samples, share a reduced value
    // by maximum rather than adding it repeatedly. Permanent cure gratitude
    // has transfer decay equal to its maximum and cannot spread to neighbors.
    bool can_share(double now)const noexcept{return now>=last_share+60;}
    template<class Draw>
    bool transfer_from(const Reputation& donor,double now,Draw&& draw)noexcept{
        if(!can_share(now)||!donor.can_share(now))return false;
        std::array<unsigned,Count> weight{};
        unsigned total=0;
        for(unsigned i=0;i<Count;++i){weight[i]=unsigned(std::abs(weights[i]))*donor.values[i];total+=weight[i];}
        unsigned chosen=0;
        for(unsigned sample=0;total&&sample<10;++sample){
            unsigned r=draw(total)%total;
            for(unsigned i=0;i<Count;++i){
                if(r<weight[i]){chosen|=1u<<i;break;}r-=weight[i];
            }
        }
        bool changed=false;
        for(unsigned i=0;i<Count;++i)if(chosen&(1u<<i)){
            const int v=int(donor.values[i])-int(transfer_decay[i]);
            if(v>=2&&v>values[i]){values[i]=uint16_t(v);changed=true;}
        }
        last_share=now;
        return changed;
    }
    int special_price(int base,float multiplier,int hero=-1)const noexcept{
        const int rep=-int(std::floor(float(score())*multiplier));
        if(hero<0)return rep;
        return rep-std::max(1,int(std::floor(double(base)*(double(.3f+.0625f*hero)))));
    }
    bool nonempty()const noexcept{return std::any_of(values.begin(),values.end(),[](auto n){return n!=0;});}
    void write(std::ostream& out,uint64_t id)const{
        if(!nonempty()&&last_share<0&&last_decay==0)return;
        out<<"Q "<<id;
        for(auto v:values)out<<' '<<v;
        auto prec=out.precision();out.precision(std::numeric_limits<double>::max_digits10);
        out<<' '<<last_decay<<' '<<last_share<<'\n';out.precision(prec);
    }
    static bool read(std::istream& in,uint64_t& id,Reputation& out){
        Reputation r;
        if(!(in>>id)||!id)return false;
        for(unsigned i=0;i<Count;++i){unsigned n;if(!(in>>n)||n>caps[i]||n==1)return false;r.values[i]=uint16_t(n);}
        if(!(in>>r.last_decay>>r.last_share)||!std::isfinite(r.last_decay)||r.last_decay<0||r.last_decay>1e12||
           !std::isfinite(r.last_share)||r.last_share< -60||r.last_share>1e12)return false;
        if(!in.eof())in>>std::ws;if(!in.eof()||in.bad())return false;
        out=r;return true;
    }
};
}
