#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// Fixed-size, per-knight combat model. No world queries, heap or player inputs.
namespace Knight_Planning {
constexpr int attacks = 9, motions = 6;
enum Motion : int { Still, Rush, Retreat, Left, Right, Air };
inline Motion classify(float radial, float lateral, float vertical) {
    if (std::abs(vertical)>2.2f) return Air;
    if (radial>2.0f && radial>=std::abs(lateral)) return Retreat;
    if (radial<-2.0f && -radial>=std::abs(lateral)) return Rush;
    if (std::abs(lateral)>2.0f) return lateral<0 ? Left : Right;
    return Still;
}
struct Observation { float distance=0, height=0, radial=0, lateral=0, vertical=0; Motion motion=Still; };
struct Move { float range=0, damage=0, windup=0, seconds=1, closing=0; int phase=1; bool wide=false; };
struct Plan { int first=0, next=0; float score=0; };
class Model {
    struct Stat { float n=0, hits=0, dealt=0, received=0, distance=0, visible=0; std::array<float,motions> transitions{}; };
    std::array<std::array<Stat,motions>,attacks> stats{};
    // Transition-conditioned reward, separated by whether the previous move hit.
    struct Pair { float n=0, dealt=0; };
    std::array<std::array<std::array<Pair,attacks>,2>,attacks> pairs{};
    unsigned completed=0;
    static float mean(float sum,float n,float prior,float strength) { return (sum+prior*strength)/(n+strength); }
    static float radial_for(Motion m) { return m==Retreat ? 4.f : m==Rush ? -4.f : 0.f; }
    float value(int id, const Move& move, Observation o, int prev, bool hit) const {
        const auto& s=stats[id][o.motion];
        const float predicted=std::max(0.f,o.distance+std::clamp(o.radial,-10.f,10.f)*move.windup-move.closing);
        const float reach=move.closing>0 ? (id==4?4.2f:8.f) : move.range;
        float p=std::clamp(1.f-(predicted-reach*.70f)/std::max(1.f,reach*.75f),.08f,.90f);
        if (!move.wide) p*=1.f/(1.f+std::abs(o.lateral)*.08f);
        if (std::abs(o.height)>3.8f || o.motion==Air) p*=.65f;
        float dealt=mean(s.dealt,s.n,move.damage*p,3.f);
        if(prev>0) { const auto& pair=pairs[prev][hit][id]; dealt=mean(pair.dealt,pair.n,dealt,5.f); }
        const float risk=mean(s.received,s.n,2.f,3.f);
        // Geometry always remains relevant even after learning on a different distance.
        return (dealt*(.45f+.55f*p/.90f)-.38f*risk)/std::max(.5f,move.seconds);
    }
public:
    unsigned observations() const { return completed; }
    void record(int id, Observation start, float dealt, float received, bool end_visible, Observation end, int prev, bool prev_hit) {
        if(id<=0 || id>=attacks) return;
        auto& s=stats[id][start.motion];
        if(s.n>=24.f) { s.n*=.75f; s.hits*=.75f; s.dealt*=.75f; s.received*=.75f; s.distance*=.75f; s.visible*=.75f; for(auto& n:s.transitions)n*=.75f; }
        s.n+=1; s.hits+=dealt>0?1.f:0.f; s.dealt+=std::clamp(dealt,0.f,100.f); s.received+=std::clamp(received,0.f,100.f);
        if(end_visible) { s.distance+=std::clamp(end.distance,0.f,64.f); s.visible+=1; s.transitions[end.motion]+=1; }
        if(prev>0 && prev<attacks) { auto& p=pairs[prev][prev_hit][id]; if(p.n>=16){p.n*=.75f;p.dealt*=.75f;} p.n+=1; p.dealt+=std::clamp(dealt,0.f,100.f); }
        if(completed<1000000) ++completed;
    }
    void decay(float factor) {
        for(auto& row:stats) for(auto& s:row) {s.n*=factor;s.hits*=factor;s.dealt*=factor;s.received*=factor;s.distance*=factor;s.visible*=factor;for(auto& n:s.transitions)n*=factor;}
        for(auto& row:pairs) for(auto& outcome:row) for(auto& p:outcome) {p.n*=factor;p.dealt*=factor;}
    }
    Plan choose(const std::array<Move,attacks>& moves, Observation o, int phase, int prev, bool prev_hit,
                const std::array<float,attacks>& bias, uint32_t sequence) const {
        Plan best{0,0,-1e9f};
        bool has_alternative=false;
        for(int a=1;a<attacks;++a) if(a!=prev && phase>=moves[a].phase && o.distance<=moves[a].range) has_alternative=true;
        for(int a=1;a<attacks;++a) {
            const auto& m=moves[a];
            if((a==prev && has_alternative) || phase<m.phase || o.distance>m.range) continue;
            const auto& s=stats[a][o.motion];
            // Predict a distribution of next maneuvers from actual outcomes; prior retains current motion.
            const float next_dist=mean(s.distance,s.visible,std::clamp(o.distance+o.radial*m.windup-m.closing,3.f,24.f),3.f);
            const float hit_p=std::clamp(mean(s.hits,s.n,.5f,3.f),0.f,1.f);
            int follow=0; float future=0;
            for(int b=1;b<attacks;++b) {
                if(b==a || phase<moves[b].phase || next_dist>moves[b].range) continue;
                float expected=0;
                for(int k=0;k<motions;++k) {
                    const float prob=(s.transitions[k]+(k==o.motion?3.f:0.f))/(s.visible+3.f);
                    if(prob==0) continue;
                    Observation next{next_dist,0,radial_for(static_cast<Motion>(k)),k==Left?-4.f:k==Right?4.f:0.f,0,static_cast<Motion>(k)};
                    expected+=prob*(hit_p*value(b,moves[b],next,a,true)+(1-hit_p)*value(b,moves[b],next,a,false));
                }
                if(expected>future) {future=expected;follow=b;}
            }
            // Limited deterministic exploration prevents a single early success locking the policy.
            const float explore=(sequence%5==4 ? 3.0f : .20f)/std::sqrt(1.f+s.n);
            const float score=value(a,m,o,prev,prev_hit)*std::clamp(bias[a],.75f,1.45f)+.55f*future+explore;
            if(score>best.score) best={a,follow,score};
        }
        if(!best.first) best.score=0;
        return best;
    }
};
}
