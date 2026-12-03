#include "audio/WorldAudio.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <string_view>
#ifndef _WIN32
#include <dlfcn.h>
#endif
using namespace Audio;
struct Mock {
    unsigned reads=0;
    int mode=0;
    static int read(void* self,glm::ivec3 p){auto& m=*static_cast<Mock*>(self);++m.reads;
        if(m.mode==1)return p.x==2?1:0;
        if(m.mode==2)return p.x>=2&&p.x<=4?1:0;
        if(m.mode==3)return -1;
        if(m.mode==4)return p.x!=p.y?1:0;
        if(m.mode==5)return p.x==-2?1:0;
        return 0;
    }
};
int main(int argc,char** argv){
    Mock m;
    auto check=[&](int mode,glm::vec3 from,glm::vec3 to,float expected){m.mode=mode;m.reads=0;float v=traceObstruction(from,to,&m,Mock::read);assert(std::abs(v-expected)<1e-6f);assert(m.reads<=88);};
    glm::vec3 eye(.5f),target(6.5f,.5f,.5f);
    check(0,eye,target,0);check(1,eye,target,1.f/3);check(2,eye,target,1);check(3,eye,target,0);
    check(4,eye,{6.5f,6.5f,.5f},0);check(5,eye,{-6.5f,.5f,.5f},1.f/3);
    check(1,eye,{2.5f,.5f,.5f},0);check(1,eye,{100.f,.5f,.5f},0);check(1,eye,eye,0);
    std::cout<<"DDA: clear, wall, thick wall, missing, diagonal, negative, endpoint, distant, zero length passed\n";
    WorldAudio a;
    assert(a.initialize());
    bool fallback=argc>1&&std::string_view(argv[1])=="noefx";
    if(fallback)assert(!a.effectsAvailable());else assert(a.effectsAvailable());
    a.listener(eye,{1,0,0},{0,1,0});a.setWorldProbe(&m,Mock::read);m.mode=1;m.reads=0;
    a.beginTick();for(int i=0;i<1000;++i)a.play(Sound::Hit,target,.6f,3);
    assert(a.played()==8);assert(m.reads>0&&m.reads<=8*88);unsigned reads=m.reads;
    a.acoustics(true,1.f,.05f);assert(m.reads==reads); // shared exhausted budget
    a.beginTick();a.acoustics(false,0.f,.05f);assert(m.reads>reads&&m.reads-reads<=4*88);
    for(int i=0;i<60;++i){a.beginTick();a.acoustics(i<30, i<30?1.f:0.f,.05f);}
    a.reset();a.beginTick();a.play(Sound::Hit,glm::vec3(0),.6f,3,true);
#ifndef _WIN32
    void* lib=dlopen("libopenal.so.1",RTLD_NOW);assert(lib);auto error=reinterpret_cast<int(*)()>(dlsym(lib,"alGetError"));assert(error&&error()==0);dlclose(lib);
#endif
    std::cout<<"OpenAL effects="<<a.effectsAvailable()<<": 8-ray quota, active refresh, room/water transitions, relative playback passed\n";
}
