#include "audio/Precipitation_Audio.h"
#include <cassert>
int main(){
    using namespace Precipitation_Audio;
    Cache c;int queries=0;Kind now=Kind::Rain;
    auto query=[&]{++queries;return now;};
    for(int i=0;i<30;++i)assert(c.update(1.f/60.f,true,query)==Kind::Rain);
    assert(queries==1);
    now=Kind::Snow;
    for(int i=0;i<31;++i)c.update(1.f/60.f,true,query);
    assert(queries>=2&&queries<=3);
    auto snowy=mix(c.update(0.f,true,query),.8f);
    assert(snowy.rain==0.f&&snowy.storm==.8f);
    auto rainy=mix(Kind::Rain,.8f);assert(rainy.rain==.8f&&rainy.storm==.8f);
    auto dry=mix(Kind::None,.8f);assert(dry.rain==0.f&&dry.storm==0.f);
    assert(c.update(.01f,false,query)==Kind::None);
    now=Kind::Rain;assert(c.update(.01f,true,query)==Kind::Rain);
    c.reset();now=Kind::Snow;assert(c.update(0.f,true,query)==Kind::Snow);
}
