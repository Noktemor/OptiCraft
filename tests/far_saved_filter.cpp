#include "rendering/atlas/Atlas_Registry.h"
#include "world/chunks/Orgasm_Far_Saved_Producer.h"
#include <array>
#include <random>
#include <iostream>
using namespace Chunk_Residency;
static auto signature(const std::vector<Far_Saved_Box>& boxes){
    std::vector<uint64_t> v;for(auto b:boxes){
        v.push_back(b.x|(uint64_t(b.y)<<8)|(uint64_t(b.z)<<16)|(uint64_t(b.X)<<24)|(uint64_t(b.Y)<<32)|(uint64_t(b.Z)<<40)|(uint64_t(b.material)<<48));
    }return v;
}
int main(){
    if(!Atlas_Registry::get_instance().load_all("assets/atlases",false))return 99;
    std::mt19937 rng(31337);size_t checked=0;uint64_t hash=1469598103934665603ULL;
    for(int n=0;n<512;++n){
        std::array<Block_ID,32768> ids{};std::array<int,1024> h{};
        const int cy=n%11-5,cx=n%17-8,cz=9-n%19;
        Visual_Record r{cx,cy,cz,0,0,0,0};
        for(int i=0;i<1024;++i)h[i]=cy*32+int(rng()%64)-16;
        if(n%8==0)h.fill(cy*32+33);
        if(n%8==1)h.fill(cy*32-8);
        for(size_t i=0;i<ids.size();++i){
            if(n%7==0)ids[i]=Block_ID(Block_Types::Stone);
            else if(n%7==1)ids[i]=0;
            else if(n%7==2)ids[i]=(i/1024<12)?Block_ID(Block_Types::Stone):0;
            else ids[i]=Block_ID(rng()%4);
        }
        Chunk_Block_Grid grid;grid.assign_flat(ids.data());
        auto height=[&](int x,int z){return h[size_t(z-cz*32)*32+x-cx*32];};
        auto solid=[](Block_ID id,int y){return id!=0&&id!=2&&(y%11!=0||id==1);};
        size_t limit=n%4==0?0:n%4==1?1:n%4==2?256:32768;
        std::vector<Far_Saved_Box> a{{1,2,3,4,5,6,7}},b=a;
        bool ca=false,cb=false;
        bool aa=extract_saved_boxes(grid,r,height,solid,a,limit,{},&ca,false);
        bool bb=extract_saved_boxes(grid,r,height,solid,b,limit,{},&cb,true);
        auto sa=signature(a),sb=signature(b);
        if(aa!=bb||ca!=cb||sa!=sb){std::cerr<<"FAIL "<<n<<'\n';return 1;}
        for(auto word:sa)hash=(hash^word)*1099511628211ULL;
        ++checked;
    }
    std::cout<<"FAR SAVED FILTER "<<checked<<" exact outcomes, "<<checked*32768ULL<<" voxels/candidate, hash "<<hash<<" PASS\n";
}
