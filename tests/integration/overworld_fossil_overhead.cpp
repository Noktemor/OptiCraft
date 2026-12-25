#include "world/generation/World_Generator.h"
#include "world/generation/Generation_Overlay.h"
#include "rendering/atlas/Atlas_Registry.h"
#include <chrono>
#include <algorithm>
#include <numeric>
#include <vector>
#include <iostream>
int main(){
    if(!Atlas_Registry::get_instance().load_all("assets/atlases",false))return 1;
    World_Generator g("Classic",31337,Dimension_Id::Overworld);
    g.set_generation_algorithm(9);g.set_hydrology_revision(2);
    using Clock=std::chrono::steady_clock;
    for(int r=0;r<2;++r){
        std::vector<double> times;times.reserve(512);size_t writes=0;
        std::vector<uint32_t> out;
        for(int i=0;i<512;++i){
            const int x=i*37-9453,z=(i%17-8)*53+101,y=i%3;
            Generation_Overlay o(x,y,z,out);
            const auto begin=Clock::now();g.place_overworld_fossils_in_chunk(o);
            times.push_back(std::chrono::duration<double,std::micro>(Clock::now()-begin).count());writes+=out.size();
        }
        const double mean=std::accumulate(times.begin(),times.end(),0.)/times.size();
        std::sort(times.begin(),times.end());
        std::cout<<"round "<<r<<" calls "<<times.size()<<" mean_us "<<mean<<" median_us "<<times[times.size()/2]<<" p95_us "<<times[times.size()*95/100]<<" fossil_words "<<writes<<'\n';
    }
    // Separate accepted sites from the ordinary rejection distribution.
    // Roots are real seed-31337 Desert sites verified by the native fixture.
    auto fd=[](int n){return (n>=0?n:n-31)/32;};
    for(auto root:{glm::ivec3{1844,34,-1853},glm::ivec3{416,42,-719},glm::ivec3{456,24,-657}}){
        World_Generator site("Classic",31337,Dimension_Id::Overworld);
        site.set_generation_algorithm(9);site.set_hydrology_revision(2);
        for(int r=0;r<2;++r){
            std::vector<uint32_t> out;
            Generation_Overlay o(fd(root.x),fd(root.y),fd(root.z),out);
            const auto begin=Clock::now();site.place_overworld_fossils_in_chunk(o);
            const double us=std::chrono::duration<double,std::micro>(Clock::now()-begin).count();
            if(out.empty())return 2;
            std::cout<<"accepted "<<root.x<<' '<<root.y<<' '<<root.z<<" round "<<r<<" us "<<us<<" words "<<out.size()<<'\n';
        }
    }
}
