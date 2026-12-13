#include "core/game/Game_Frame_Exchange.h"
#include "entities/player/Camera.h"
#include <atomic>
#include <cmath>
#include <limits>
#include <iostream>
#include <thread>
#include <type_traits>
#include <vector>
static int pass=0,total=0;
static void check(const char* name,bool ok){++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
static bool equal(const glm::mat4& a,const glm::mat4& b){for(int i=0;i<4;++i)for(int j=0;j<4;++j)if(std::abs(a[i][j]-b[i][j])>1.e-6f)return false;return true;}
static Game_Frame_View make(unsigned i){
    Game_Frame_View f;f.simulation_tick=i;f.player.selected_index=i%9;
    f.fov=float(60+i%40);f.near_clip=.1f;f.far_clip=float(1000+i);
    f.environment.dimension_id=i%8;f.environment.overworld=i%8==0;f.environment.ambient=float(i%100)/100;
    f.environment.cloudiness=float(i%10)/10;f.environment.sky_color={float(i),2,3};
    f.target.hit.hit=true;f.target.hit.block_x=i;f.target.copper_signal=int(i%16);f.target.break_progress=float(i%10)/10;
    f.minimap_allowed=i%2==0;
    for(unsigned k=0;k<9;++k){auto& h=f.hotbar[k];h.name="Named enchanted item "+std::to_string(i)+"/"+std::to_string(k);h.count=i+k;h.empty=false;h.enchanted=true;h.durability=.75f;}
    return f;
}
static bool coherent(const Game_Frame_View& f){const unsigned i=f.simulation_tick;
    if(f.player.selected_index!=int(i%9)||f.fov!=float(60+i%40)||f.far_clip!=float(1000+i)||f.environment.dimension_id!=int(i%8)||f.environment.sky_color.x!=float(i)||f.environment.cloudiness!=float(i%10)/10||f.target.hit.block_x!=int(i)||f.target.copper_signal!=int(i%16)||f.minimap_allowed!=(i%2==0))return false;
    for(unsigned k=0;k<9;++k)if(f.hotbar[k].count!=int(i+k)||f.hotbar[k].name!="Named enchanted item "+std::to_string(i)+"/"+std::to_string(k)||!f.hotbar[k].enchanted||f.hotbar[k].durability!=.75f)return false;
    return true;
}
template<class Frame> static void setup_pose(Frame& f,std::chrono::steady_clock::time_point time,double remaining) {
    f.visual_feet={2.f,4.f,6.f}; f.visual_eye_height=1.f;
    f.logical_feet={10.f,8.f,2.f}; f.logical_eye={10.f,10.f,2.f};
    if constexpr(requires {f.visual_sample_time; f.visual_remaining_seconds; f.logical_eye_height;}) {
        f.visual_sample_time=time; f.visual_remaining_seconds=remaining; f.logical_eye_height=2.f;
    }
}
template<class Frame> static Player_Visual_Pose sample_pose(const Frame& f,std::chrono::steady_clock::time_point time) {
    if constexpr(requires {f.visual_pose_at(time);}) return f.visual_pose_at(time);
    else return {Frame::vector3(f.visual_feet),f.visual_eye_height}; // old renderer
}
static bool near_pose(Player_Visual_Pose p,glm::vec3 feet,float height) {
    return glm::length(p.feet-feet)<1.e-5f && std::abs(p.eye_height-height)<1.e-5f;
}
static void interpolation_test() {
    using namespace std::chrono;
    const auto start=steady_clock::time_point{}+seconds(100);
    Game_Frame_View pose; setup_pose(pose,start,.04);
    check("sample at capture",near_pose(sample_pose(pose,start),{2,4,6},1));
    check("sample before capture clamps",near_pose(sample_pose(pose,start-milliseconds(10)),{2,4,6},1));
    check("quarter phase",near_pose(sample_pose(pose,start+milliseconds(10)),{4,5,5},1.25f));
    check("midpoint feet and eye height",near_pose(sample_pose(pose,start+milliseconds(20)),{6,6,4},1.5f));
    check("completed endpoint",near_pose(sample_pose(pose,start+milliseconds(40)),{10,8,2},2));
    check("long simulation stall cannot extrapolate",near_pose(sample_pose(pose,start+seconds(5)),{10,8,2},2));
    check("authoritative logical fields unchanged",pose.logical_feet[0]==10&&pose.logical_eye[1]==10);
    Game_Frame_Exchange ex; ex.publish(pose);auto held=ex.acquire();
    Game_Frame_View reset;setup_pose(reset,start,0);reset.visual_feet={100,50,-20};reset.logical_feet=reset.visual_feet;
    ex.invalidate();ex.publish(reset);
    check("new world/teleport stays at reset pose",near_pose(sample_pose(*ex.acquire(),start+seconds(1)),{100,50,-20},1));
    check("retained old interval independent of new world",near_pose(sample_pose(*held,start+milliseconds(20)),{6,6,4},1.5f));
    for(double duration:{0.,-1.,std::numeric_limits<double>::quiet_NaN(),std::numeric_limits<double>::infinity()}) {
        setup_pose(pose,start,duration);
        check("paused or invalid interval freezes captured pose",near_pose(sample_pose(pose,start+seconds(1)),{2,4,6},1));
    }
    setup_pose(pose,start,.04); unsigned distinct=0;float previous=-1;
    for(int i=0;i<=40;++i){auto v=sample_pose(pose,start+milliseconds(i));if(v.feet.x!=previous){++distinct;previous=v.feet.x;}}
    check("41 graphics samples on one immutable snapshot yield smooth positions",distinct==41);
    std::cout<<"POSE distinct="<<distinct<<"/41\n";
}
int main(){
    interpolation_test();
    Camera c({1,2,3},{0,1,0},-90,0);Game_Frame_View f;
    bool same_view=true,same_projection=true;
    for(int i=0;i<360;++i){c.rotate(11.f, float(i%3)-1.f);c.set_fov(50+i%65);c.set_far_clip(128+i*5);auto pos=glm::vec3(i*.2f,64.f,-i*.5f);c.set_position(pos);
        auto pack=[](glm::vec3 v){return std::array<float,3>{v.x,v.y,v.z};};f.front=pack(c.get_front());f.up=pack(c.get_up());f.right=pack(c.get_right());f.fov=c.get_fov();f.near_clip=c.get_near_clip();f.far_clip=c.get_far_clip();
        same_view&=equal(c.get_view_matrix(),f.view_matrix(pos));for(float a:{.5f,1.f,1.7777778f,3.f})same_projection&=equal(c.get_projection_matrix(a),f.projection_matrix(a));
    }
    check("360 view matrices match actual Camera",same_view);check("1440 projection matrices match actual Camera",same_projection);
    Game_Frame_Exchange ex;auto source=make(10);ex.publish(source);auto old=ex.acquire();check("initial complete frame",coherent(*old));
    source.hotbar[0].name.clear();source.environment.sky_color.x=0;source.target.hit.block_x=0;check("source mutation cannot change published frame",coherent(*old));
    ex.publish(make(11));check("retained frame survives publication",coherent(*old)&&coherent(*ex.acquire()));
    ex.invalidate();check("reset drops current, retains old names",!ex.acquire()&&coherent(*old));
    ex.publish(make(0));check("new generation after reset",ex.acquire()->world_generation==old->world_generation+1);
    std::atomic<bool> stop=false,failed=false;std::atomic<unsigned> ready=0,reads=0;std::vector<std::thread> readers;
    for(int r=0;r<4;++r)readers.emplace_back([&]{++ready;unsigned last=0;while(!stop.load()){auto v=ex.acquire();if(!v)continue;if(!coherent(*v)||v->simulation_tick<last)failed=true;last=v->simulation_tick;++reads;}});
    while(ready.load()!=4)std::this_thread::yield();for(unsigned i=1;i<=20000;++i)ex.publish(make(i));stop=true;for(auto& t:readers)t.join();
    check("4 readers / 20000 publications: coherent hotbar camera weather target",!failed&&reads>0);
    check("last revision available",ex.acquire()->simulation_tick==20000&&coherent(*ex.acquire()));
    check("empty target and no copper signal on default frame",!Game_Frame_View{}.target.hit.hit&&!Game_Frame_View{}.target.copper_signal);
    std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';return pass!=total;
}
