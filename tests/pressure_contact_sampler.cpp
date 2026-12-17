#include "world/logic/Pressure_Contact_Sampler.h"

#include <cassert>
#include <iostream>
#include <limits>
#include <random>
#include <set>

using Kind = Pressure_Plate::Kind;
using Probe = Pressure_Plate::Probe;
using Body = Pressure_Contact_Sampler::Body;
struct Contact { glm::vec3 feet; float radius; Body body; };

// Дифференциальный эталон: бывший алгоритм Game::tick_copper_logic,
// без обработки мира. Здесь намеренно оставлены отдельные счётчики
// и исходный поиск, чтобы сравнивать, а не проверять реализацию ею же.
static std::vector<uint8_t> old_sample(std::span<const Probe> probes, std::span<const Contact> bodies) {
    std::vector<uint8_t> signals(probes.size());
    if(probes.empty())return signals;
    using Key=std::array<int,3>;
    struct Contact_Count {unsigned living=0,all=0;};
    std::vector<Contact_Count> counts(probes.size());
    glm::ivec3 lo=probes.front().cell,hi=lo;
    bool accepts_items=false,has_threads=false;
    for(size_t i=0;i<probes.size();++i){
        const auto& sample=probes[i];
        const auto p=sample.cell;
        lo=glm::min(lo,p);hi=glm::max(hi,p);
        accepts_items|=sample.kind!=Kind::Living;
        has_threads|=sample.thread;
    }
    const auto sample=[&](glm::vec3 feet,float radius,bool living){
        if(feet.x+radius<lo.x||feet.x-radius>=hi.x+1||
           feet.z+radius<lo.z||feet.z-radius>=hi.z+1||
           feet.y<lo.y-.015f||feet.y>hi.y+.25f)return;
        Pressure_Plate::contacts(feet,radius,[&](glm::ivec3 p){
            const Key key={p.x,p.y,p.z};
            const auto it=std::lower_bound(probes.begin(),probes.end(),key,
                [](const auto& probe,const Key& needle){
                    return Key{probe.cell.x,probe.cell.y,probe.cell.z}<needle;
                });
            if(it==probes.end()||it->cell!=p)return;
            if(has_threads&&!Pressure_Plate::overlaps(p,feet,radius,
                it->thread?0.f:.125f,it->thread?(5.f/32.f):.25f))return;
            const auto i=static_cast<size_t>(it-probes.begin());
            if(!living&&probes[i].kind==Kind::Living)return;
            auto& n=counts[i];
            if(n.all<150u)++n.all;
            if(living&&n.living<150u)++n.living;
        },has_threads?0.f:.125f);
    };
    // Game посещал живые тела до предметов; на лимит порядок не влияет.
    for (const auto& body:bodies) if(body.body==Body::Living)
        sample(body.feet,body.radius,true);
    if(accepts_items) for (const auto& body:bodies) if(body.body==Body::Other)
        sample(body.feet,body.radius,false);
    for(size_t i=0;i<signals.size();++i)
        signals[i]=Pressure_Plate::level(probes[i].kind,counts[i].living,counts[i].all);
    return signals;
}

static std::vector<uint8_t> sample(Pressure_Contact_Sampler& sampler,
                                   std::span<const Probe> probes, std::span<const Contact> bodies) {
    std::vector<uint8_t> signals(probes.size(),255);
    bool enumerated=false;
    sampler.sample(probes,signals,[&](const auto& contact, bool accepts_items) {
        assert(!enumerated);
        enumerated=true;
        assert(accepts_items==std::any_of(probes.begin(),probes.end(),
            [](const auto& p){return p.kind!=Kind::Living;}));
        for (const auto& body:bodies)
            if (body.body==Body::Living||accepts_items) contact(body.feet,body.radius,body.body);
    });
    assert(enumerated==!probes.empty());
    return signals;
}

static void edge_checks(Pressure_Contact_Sampler& sampler) {
    const std::array weighted{Probe{{0,0,0},Kind::Light}, Probe{{1,0,0},Kind::Heavy}};
    const Contact item{{1.f,.125f,.5f},.2f,Body::Other}; // оба внутренних края
    std::vector<Contact> bodies(220,item);
    for (const auto& [count, expected]:std::array<std::pair<int,std::vector<uint8_t>>,8>{{
            std::pair{0,std::vector<uint8_t>{0,0}}, {1,{1,1}}, {10,{10,1}},
            {11,{11,2}}, {15,{15,2}}, {16,{15,2}}, {149,{15,15}}, {220,{15,15}}}})
        assert(sample(sampler,weighted,std::span(bodies).first(count))==expected);

    const std::array mixed{Probe{{-33,0,0},Kind::Living},
                           Probe{{-32,0,0},Kind::Everything,true},
                           Probe{{-31,0,0},Kind::Everything}};
    const std::array straddle{Contact{{-32.f,5.f/32.f,.5f},.2f,Body::Living}};
    assert((sample(sampler,mixed,straddle)==std::vector<uint8_t>{15,15,0}));
    const std::array item_only{Contact{{-32.f,.14f,.5f},.2f,Body::Other}};
    assert((sample(sampler,mixed,item_only)==std::vector<uint8_t>{0,15,0}));
    const std::array above_thread{Contact{{-32.f,5.f/32.f+.001f,.5f},.2f,Body::Living}};
    assert((sample(sampler,mixed,above_thread)==std::vector<uint8_t>{15,0,0}));
    const std::array edge_without_inset{Contact{{-32.05f,.01f,.5f},.1f,Body::Living}};
    assert((sample(sampler,mixed,edge_without_inset)==std::vector<uint8_t>{15,15,0}));
    const std::array outside_everything_inset{Contact{{-31.01f,.01f,.5f},.1f,Body::Other}};
    assert((sample(sampler,mixed,outside_everything_inset)==std::vector<uint8_t>{0,15,0}));

    // Смена позиции и вида набора датчиков не должна читать счётчики
    // предыдущих вызовов, в том числе после пустой пачки.
    const std::array moved{Probe{{160,0,0},Kind::Heavy}};
    assert(sample(sampler,{},item_only).empty());
    assert((sample(sampler,moved,item_only)==std::vector<uint8_t>{0}));
    assert((sample(sampler,mixed,{})==std::vector<uint8_t>{0,0,0}));
    assert((sample(sampler,std::span(mixed).first(1),item_only)==std::vector<uint8_t>{0}));
}

static void differential(Pressure_Contact_Sampler& sampler) {
    std::mt19937 generator(0x4350'5432);
    auto roll=[&](int lo,int hi){return std::uniform_int_distribution<int>(lo,hi)(generator);};
    constexpr int rounds=4096;
    size_t comparisons=0;
    constexpr float radii[]={-.2f,0.f,.01f,.125f,.2f,.5f,1.f,4.f,7.f};
    constexpr float heights[]={-.013f,-.0125f,0.f,.125f,5.f/32.f,.157f,.25f,.251f,.99f};
    for(int round=0;round<rounds;++round) {
        const int x0=round%2?-32:16;
        const int z0=round%3?-16:32;
        const int y0=round%4?-3:0;
        std::set<std::array<int,3>> cells;
        const int wanted=roll(0,64);
        while(int(cells.size())<wanted)
            cells.insert({x0+roll(-3,3),y0+roll(-1,1),z0+roll(-3,3)});
        std::vector<Probe> probes;
        for(const auto& p:cells) {
            const bool thread=round%4 && roll(0,5)==0;
            const auto kind=thread?Kind::Everything:round%5?static_cast<Kind>(roll(0,3)):Kind::Living;
            probes.push_back({{p[0],p[1],p[2]},kind,thread});
        }
        std::vector<Contact> bodies;
        const int body_count=roll(0,230);
        for(int i=0;i<body_count;++i) {
            const float x=x0+roll(-56,56)*.125f;
            const float z=z0+roll(-56,56)*.125f;
            const float y=y0+roll(-1,1)+heights[roll(0,8)];
            bodies.push_back({{x,y,z},radii[roll(0,8)],roll(0,1)?Body::Living:Body::Other});
        }
        if(round%64==0) {
            const auto nonfinite=std::numeric_limits<float>::infinity();
            bodies.push_back({{nonfinite,0.f,0.f},.5f,Body::Living});
            bodies.push_back({{float(x0),float(y0),float(z0)},nonfinite,Body::Living});
            bodies.push_back({{float(x0),std::numeric_limits<float>::quiet_NaN(),float(z0)},.5f,Body::Other});
        }
        const auto actual=sample(sampler,probes,bodies);
        assert(actual==old_sample(probes,bodies));
        comparisons+=actual.size();
    }
    std::cout << rounds << " deterministic differential batches, " << comparisons << " matching signals\n";
}

int main() {
    Pressure_Contact_Sampler sampler;
    edge_checks(sampler);
    differential(sampler);
    std::cout << "Pressure contact plate/thread/weight/seam/reset checks passed\n";
}
