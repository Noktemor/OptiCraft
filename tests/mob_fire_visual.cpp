#include "rendering/Mob_Fire_Visual.h"
#include <cassert>
#include <limits>

int main(){
    using namespace Mob_Fire_Visual;
    for(unsigned i=0;i<frames;++i)assert(frame_at((float(i)+.5f)*period/float(frames))==i);
    assert(frame_at(period+.01f)==0&&frame_at(-.01f)==frames-1);
    assert(frame_at(std::numeric_limits<float>::infinity())==0);
    constexpr float height=1.8f,width=.6f,scale=width*1.4f;
    constexpr float repeat=scale*.45f,sheet_height=scale*1.4f;
    assert(layer_count(height,width)==5);
    assert(layer_count(.65f,width)==2);
    assert(layer_count(height,0.f)==0);
    std::array<glm::vec4,frames> tiles{};
    for(unsigned i=0;i<frames;++i)tiles[i]={.10f*float(i),.1f,.10f*float(i)+.05f,.2f};
    std::vector<Chunk_Vertex> p,q;
    const glm::vec3 feet{0,1,0};
    append(p,feet,height,width,{2,2,3},{1,0,0},.04f,tiles);
    append(q,feet,height,width,{2,2,3},{1,0,0},.13f,tiles);
    assert(p.size()==30&&q.size()==p.size());
    bool changed=false;
    const auto close=[](float a,float b){return std::abs(a-b)<.0001f;};
    for(unsigned i=0;i<p.size();++i){
        const auto& a=p[i];const auto& b=q[i];
        assert(a.x==b.x&&a.y==b.y&&a.z==b.z&&a.light==emissive);
        changed|=a.u!=b.u;
    }
    assert(changed);
    for(unsigned j=0;j<5;++j){
        const auto i=j*6;
        assert(close(p[i].x+p[i+1].x,2.f*feet.x));
        assert(close(p[i+1].x-p[i].x,scale*std::pow(.9f,float(j))));
        assert(close(p[i].y,feet.y+float(j)*repeat));
        assert(close(p[i+2].y-p[i].y,sheet_height));
        assert((p[i].u>p[i+1].u)==((j/2u)%2u==0u));
        if(j>0)assert(p[i].z<p[i-6].z&&p[i].y<p[i-4].y);
    }
    q.clear();append(q,feet,height,width,{80,2,0},{1,0,0},.1f,tiles);assert(q.empty());
    append(q,feet,.65f,width,{0,4,0},{1,0,0},.1f,tiles);assert(q.size()==12);
}
