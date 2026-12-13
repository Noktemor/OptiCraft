#include "core/game/Gameplay_Step_View.h"
#include "core/game/Tick.h"
#include "entities/player/Camera.h"
#include "rendering/Frustum.h"
#include <iostream>
#include <cmath>
#include <thread>
#include <future>
#include <vector>

struct WindowFixture {
    int width=1280, height=720; bool vk=false;
    int get_width() const {return width;} int get_height() const {return height;}
    bool is_vulkan() const {return vk;}
};
int main(){
    int pass=0,total=0;
    const auto check=[&](bool ok,const char* name){++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';};
    Camera camera({10,20,30}); WindowFixture window;
    camera.set_fov(95);camera.set_far_clip(400);camera.rotate(37,22);
    const auto view=Gameplay_Step_View::capture(camera,window);
    auto vec=[](const std::array<float,3>& v){return glm::vec3(v[0],v[1],v[2]);};
    check(vec(view.look.front)==camera.get_front() && vec(view.look.right)==camera.get_right() && vec(view.look.up)==camera.get_up(),"capture real camera basis");
    check(view.look.yaw==camera.get_yaw() && view.look.pitch==camera.get_pitch(),"capture yaw and pitch");
    check(view.fov==95 && view.near_clip==camera.get_near_clip() && view.far_clip==400,"capture projection");
    check(view.width==1280 && view.height==720 && !view.vulkan,"capture OpenGL viewport");
    const auto old=glm::lookAt(camera.get_position(),camera.get_position()+vec(view.look.front),vec(view.look.up));
    check(old==camera.get_view_matrix(),"equivalent real view matrix");
    check(glm::perspective(glm::radians(view.fov),float(view.width)/view.height,view.near_clip,view.far_clip)==camera.get_projection_matrix(float(view.width)/view.height),"equivalent real projection matrix");
    camera.rotate(100,-45);camera.set_fov(30);camera.set_far_clip(88);window={0,0,true};
    const auto next=Gameplay_Step_View::capture(camera,window);
    check(view.fov==95 && view.width==1280 && !view.vulkan && vec(view.look.front)!=camera.get_front(),"previous capture independent of frontend mutation");
    check(next.width==0 && next.height==0 && next.vulkan,"minimized Vulkan viewport preserved");
    Gameplay_Step_Request request{view,.151,.1f,true,false};
    std::promise<Gameplay_Step_Request> promise;auto future=promise.get_future();
    // Execute real scheduler on a separate test owner, not Game or graphics.
    std::promise<bool> result;auto done=result.get_future();
    std::thread owner([&]{auto step=future.get();Tick_Scheduler scheduler;int calls=0;bool fixed=true;
        scheduler.add("step",Tick_Phase::Simulate,0,[&](float dt){++calls;fixed &= dt==Tick::SECONDS;});
        int n=scheduler.run_frame(step.elapsed);
        result.set_value(n==3 && calls==3 && fixed && step.presentation_delta==.1f && step.view.fov==95 && !step.player_actions);});
    promise.set_value(request);request.view.fov=22;request.elapsed=0;
    owner.join();check(done.get(),"value transfer to test owner and unclamped tick delta");
    Tick_Scheduler sched;int calls=0;sched.add("step",Tick_Phase::Simulate,0,[&](float){++calls;});
    sched.run_frame(.04);sched.pause();check(sched.run_frame(.01)==0 && calls==0,"pause discards fractional debt");
    check(sched.run_frame(.04)==1 && calls==1,"resume retains fixed tick cadence");
    // Cover many combinations without a dependency on OpenGL.
    bool parity=true;int matrices=0;
    for(int yaw=-180;yaw<180;yaw+=10)for(int pitch=-80;pitch<=80;pitch+=20){
        Camera c({3,4,5},{0,1,0},float(yaw),float(pitch));
        for(float fov:{35.f,70.f,100.f}){c.set_fov(fov);WindowFixture w{1920,1080,true};auto v=Gameplay_Step_View::capture(c,w);
            parity &= glm::lookAt(c.get_position(),c.get_position()+vec(v.look.front),vec(v.look.up))==c.get_view_matrix();
            parity &= glm::perspective(glm::radians(v.fov),float(v.width)/v.height,v.near_clip,v.far_clip)==c.get_projection_matrix(float(v.width)/v.height);matrices+=2;}}
    check(parity,"matrix parity across 972 camera/projection combinations");
    // A frozen world snapshot contains immutable mesh membership on both sides
    // of the player. A 180-degree frontend turn needs no simulation update.
    Camera turn({16.f,16.f,16.f},{0,1,0},-90.f,0.f);
    const auto retained=Gameplay_Step_View::capture(turn,WindowFixture{});
    const glm::ivec3 north{0,0,-3}, south{0,0,3};
    const glm::vec3 eye=turn.get_position();
    const float aspect=1280.f/720.f;
    const Frustum before(turn.get_projection_matrix(aspect)*turn.get_view_matrix());
    check(before.intersects_chunk(north,32,32)&&!before.intersects_chunk(south,32,32),"initial camera sees north only");
    turn.rotate(180.f,0.f);
    const Frustum after(turn.get_projection_matrix(aspect)*glm::lookAt(eye,eye+turn.get_front(),turn.get_up()));
    check(!after.intersects_chunk(north,32,32)&&after.intersects_chunk(south,32,32),"retained membership can render south without new tick");
    check(vec(retained.look.front)!=turn.get_front(),"authoritative input view remains unchanged by frontend turn");
    // Identical conservative bounds to the legacy whole-chunk calculation for
    // ordinary coordinates, including negative coordinates.
    bool sameBounds=true;int tested=0;
    for(int x=-20;x<=20;++x)for(int y=-6;y<=6;++y)for(int z=-20;z<=20;++z){
        glm::ivec3 key{x,y,z};glm::vec3 lo(float(x*32)-.12f,float(y*32)-.12f,float(z*32)-.12f);
        glm::vec3 hi(lo.x+32.f+.24f,float(y*32+32)+.12f,lo.z+32.f+.24f);
        sameBounds &= before.intersects_aabb(lo,hi)==before.intersects_chunk(key,32,32);
        sameBounds &= after.intersects_aabb(lo,hi)==after.intersects_chunk(key,32,32);
        tested+=2;
    }
    check(sameBounds,"legacy conservative frustum parity");
    std::cout<<"CHUNK_VISIBILITY_COMPARISONS "<<tested<<'\n';
    std::cout<<"MATRICES "<<matrices<<"\nRESULT "<<pass<<'/'<<total<<'\n';return pass!=total;
}
