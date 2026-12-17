#include "mobs/Knight_Axe_Contact.h"
#include "mobs/Knight_Charge_Contact.h"
#include "mobs/Moon_Blade_Contact.h"
#include "mobs/Sun_Hand_Contact.h"
#include "mobs/Sun_Body_Contact.h"
#include "mobs/Boss_Ground_Wave.h"
#include "mobs/Knight_Adaptive_Tactics.h"
#include "mobs/Knight_Visual_Fit.h"
#include "mobs/Mob.h"
#include <cassert>
#include <cstdio>
#include <string>

using namespace Knight_Axe_Contact;
static oa::Vec3 vector(glm::vec3 v) { return {v.x,v.y,v.z}; }
static oa::Translating_Box player(float x,float y,float z,float h=1.8f) {
    return {{x-.30f,y,z-.30f},{x+.30f,y+h,z+.30f},{}};
}
static unsigned trace(Mob& mob,int bone,const char* animation,const Profile& profile,
                      oa::Translating_Box target,bool blocked,bool dedup) {
    if (mob.get_current_animation()==animation) mob.play_animation("Idle",true);
    mob.play_animation(animation,false);
    unsigned combined=0;
    constexpr float dt=1.f/60.f;
    constexpr std::size_t count=blade.size();
    const auto* clip=mob.model_asset()->find_animation(animation);
    assert(clip&&bone>=0);
    std::array<glm::vec3,count> local{},world{};
    for (std::size_t j=0;j<count;++j)
        local[j]={blade[j].local.x,blade[j].local.y,blade[j].local.z};
    for (int i=0;float(i)*dt<clip->duration;++i) {
        const float start=float(i)*dt,end=std::min(start+dt,clip->duration);
        Blade_Paths paths{};
        for (std::size_t j=0;j<sample_count;++j) {
            const float alpha=float(j)/float(sample_count-1);
            assert(mob.sample_joint_points(bone,std::lerp(start,end,alpha),mob.get_position(),
                                           mob.get_yaw_degrees(),local,world));
            for (std::size_t k=0;k<count;++k) paths[k][j]={dt*alpha,vector(world[k])};
        }
        const unsigned actual=hits(profile,start,end,dt,paths,mob.get_scale(),target,
                                   dedup?combined:0,[&](const auto&){return !blocked;});
        if (dedup) assert((actual&combined)==0);
        combined|=actual;
    }
    return combined;
}
static void check_windows_and_motion() {
    Blade_Paths paths{};
    constexpr float dt=.05f;
    for (std::size_t t=0;t<sample_count;++t) {
        const float fraction=float(t)/float(sample_count-1);
        for (auto& path:paths) path[t]={dt*fraction,{0,.9f,.05f}};
    }
    // Игрок пересекает траекторию, но ни в начале, ни в конце тика не касается лезвия.
    auto moving=player(-1.2f,0.f,0.f);
    moving.translation={2.4f,0.f,0.f};
    auto clear=[](const auto&){return true;};
    assert(hits(swipe,.31f,.35f,dt,paths,2.f,moving,0,clear)==1);
    assert(hits(swipe,.31f,.35f,dt,paths,2.f,moving,1,clear)==0);
    assert(hits(swipe,.12f,.18f,dt,paths,2.f,moving,0,clear)==0);
    assert(hits(swipe,.61f,.64f,dt,paths,2.f,moving,0,clear)==0);
    assert(hits(swipe,.31f,.31f,dt,paths,2.f,moving,0,clear)==0);
    unsigned attempts=0;
    assert(hits(swipe,.31f,.35f,dt,paths,2.f,moving,0,[&](const auto&){return ++attempts>1;})==1);
}
static void check_charge() {
    constexpr oa::Vec3 low{-1.75f,.05f,-.86f}, high{1.75f,6.95f,.86f};
    constexpr float dt=.05f;
    auto sweep=[&](oa::Translating_Box target){
        return Knight_Charge_Contact::sweep({0,0,0},{0,0,1.1f},dt,low,high,target);
    };
    auto front=sweep(player(0,0,1.9f));
    assert(front.status==oa::Sweep_Status::Hit && front.update_time>0 && front.update_time<dt);
    assert(sweep(player(0,0,3.f)).status==oa::Sweep_Status::Miss);
    assert(sweep(player(2.3f,0,1.9f)).status==oa::Sweep_Status::Miss);
    auto dodge=player(0,0,1.9f); dodge.translation={3.4f,0,0};
    assert(sweep(dodge).status==oa::Sweep_Status::Miss);
    auto crossing=player(-3.f,0,1.4f); crossing.translation={6.f,0,0};
    assert(sweep(crossing).status==oa::Sweep_Status::Hit);
}
static int check_moon_blade(const char* asset) {
    using namespace Moon_Blade_Contact;
    Mob blade_model;
    assert(blade_model.load(asset,"Wind_Blade"));
    const auto mesh=blade_model.model_asset();
    auto shape=build(std::span(mesh->get_cpu_vertices()),std::span(mesh->get_cpu_indices()),
                     .85f,0.f,[](const Mob_Vertex& vertex){return vector(vertex.position);});
    assert(shape.triangles.size()>100);
    const Vec3 move{0,0,1};
    auto box=[](float x,float y,float z){
        return oa::Translating_Box{{x-.035f,y-.035f,z-.035f},{x+.035f,y+.035f,z+.035f},{}};
    };
    // Та же высота: один тест пересекает остриё, другой проходит через вырез.
    const auto tip=box(-.21f,.48f,.43f);
    const auto cutout=box(.135f,.48f,.43f);
    const float touch=first_contact(shape,{},move,tip);
    assert(touch>=0.f&&touch<1.f);
    assert(!std::isfinite(first_contact(shape,{},move,cutout)));
    auto dodge=tip;
    dodge.translation={1.f,0.f,0.f};
    assert(!std::isfinite(first_contact(shape,{},move,dodge)));
    auto crossing=cutout;
    crossing.translation={-.78f,0.f,0.f};
    assert(std::isfinite(first_contact(shape,{},move,crossing)));
    const oa::Translating_Box wall_before{{-1,-1,.18f},{1,1,.22f},{}};
    const oa::Translating_Box wall_after{{-1,-1,.77f},{1,1,.82f},{}};
    const float near_wall=first_contact(shape,{},move,wall_before),far_wall=first_contact(shape,{},move,wall_after);
    assert(near_wall<touch&&touch<far_wall);
    std::printf("Moon mesh: %zu triangles; near wall %.5f < tip %.5f < far wall %.5f; cutout and dodge miss\n",
                shape.triangles.size(),near_wall,touch,far_wall);
    return 0;
}
static int check_sun_hand(const char* asset) {
    Mob hand_model;
    assert(hand_model.load(asset,"Hand"));
    glm::vec3 low,high;
    assert(hand_model.get_local_bounds(low,high));
    for (const auto& p:Sun_Hand_Contact::hand) {
        assert(p.local.x>=low.x && p.local.x<=high.x);
        assert(p.local.y>=low.y && p.local.y<=high.y);
        assert(p.local.z>=low.z && p.local.z<=high.z);
    }
    const auto front=player(0,0,0);
    const oa::Vec3 start{0,.86f,-1.3f},end{0,.86f,.4f};
    auto clear=[](const auto&){return true;};
    auto sweep=[&](oa::Translating_Box target,float first,float last,auto allow){
        return Sun_Hand_Contact::first_contact(start,end,0,.02f,1.f,.05f,first,last,target,allow);
    };
    assert(sweep(front,0,.05f,clear).status==oa::Sweep_Status::Hit);
    assert(sweep(front,0,.01f,clear).status==oa::Sweep_Status::Miss);
    assert(sweep(front,0,.05f,[](const auto&){return false;}).status==oa::Sweep_Status::Miss);
    auto dodge=front;dodge.translation={2.f,0,0};
    assert(sweep(dodge,0,.05f,clear).status==oa::Sweep_Status::Miss);
    printf("Sun Hand: probes within authored mesh; contact, window, dodge and obstacle checks passed\n");
    return 0;
}
static int check_sun_body(const std::string& path) {
    using namespace Sun_Body_Contact;
    using enum Boss_Choreography::Sun_Move;
    for (const char* costume:{"Normal","Fire"}) {
        Mob mob;
        assert(mob.load(path,costume));
        for (const auto& [move,clip]:std::array{
            std::pair{Sun_Dash,"Sun_Sun_Dash"},std::pair{Air_Step,"Sun_Air_Step"},
            std::pair{Rising_Kick,"Sun_Rising_Kick"},std::pair{Crown_Dance,"Sun_Crown_Dance"},
            std::pair{Delayed_Palm,"Sun_Delayed_Palm"}}) {
            mob.play_animation(clip,false);
            assert(mob.get_current_animation()==clip);
            const auto spec=Boss_Choreography::sun_spec(move);
            for (int strike=0;strike<3;++strike) {
                if (spec.strikes[strike]<0.f) continue;
                const float center=spec.tell+spec.strikes[strike];
                constexpr float dt=.05f;
                const auto points=probes(move,strike);
                Paths paths{};
                for (std::size_t i=0;i<points.size();++i) {
                    if (!points[i].joint) continue;
                    const std::array<glm::vec3,1> local{glm::vec3(points[i].local.x,points[i].local.y,points[i].local.z)};
                    for (std::size_t j=0;j<3;++j) {
                        const float a=float(j)*.5f;
                        std::array<glm::vec3,1> pos{};
                        assert(mob.sample_joint_points(mob.bone_index(points[i].joint),center-dt+dt*a,
                           {0,0,0},0.f,local,pos,std::lerp(-2.f,2.f,a)));
                        paths[i][j]={dt*a,vector(pos[0])};
                    }
                }
                const auto center_point=paths[0][1].center;
                // Замах не должен целиком идти над стоящим игроком.
                if (move==Crown_Dance || move==Delayed_Palm)
                    assert(center_point.y<1.80f && center_point.z>.50f);
                const auto target=player(center_point.x,center_point.y-.65f,center_point.z);
                const auto allowed=[](const auto&,const auto&){return true;};
                const auto blocked=[](const auto&,const auto&){return false;};
                const auto span=window(move,spec,strike,center-dt,center,dt);
                assert(first_contact(points,paths,span,dt,1.f,target,allowed).status==oa::Sweep_Status::Hit);
                assert(first_contact(points,paths,span,dt,1.f,target,blocked).status==oa::Sweep_Status::Miss);
                assert(first_contact(points,paths,span,dt,1.f,player(7,0,2),allowed).status==oa::Sweep_Status::Miss);
                const auto tell=window(move,spec,strike,0,dt,dt);
                assert(first_contact(points,paths,tell,dt,1.f,target,allowed).status==oa::Sweep_Status::Miss);
                const auto recover=window(move,spec,strike,spec.tell+spec.active+.06f,spec.tell+spec.active+.11f,dt);
                assert(first_contact(points,paths,recover,dt,1.f,target,allowed).status==oa::Sweep_Status::Miss);
            }
        }
    }
    printf("Sun core: five authored moves, both costumes, contact / dodge / barrier / non-damaging phases passed\n");
    return 0;
}
static int check_ground_wave(const std::string& path) {
    using namespace Boss_Ground_Wave;
    for (const auto* scene:{"Knight","Sun"}) {
        Mob tile;
        glm::vec3 lo{},hi{};
        assert(tile.load(path,scene) && tile.get_local_bounds(lo,hi));
        assert(glm::length(lo-glm::vec3(tile_min.x,tile_min.y,tile_min.z))<.001f);
        assert(glm::length(hi-glm::vec3(tile_max.x,tile_max.y,tile_max.z))<.001f);
    }
    const auto open=[](oa::Vec3){return true;};
    const auto wall=[](oa::Vec3 p){return p.x+tile_max.x<3.f;};
    const auto station=player(5,0,0);
    const auto jumping=player(5,.9f,0);
    const auto run=[&](const auto& box, const auto& pass) {
        Front wave;
        wave.start({0,.04f,0},8.f,10.f,1);
        int count=0;
        for (int tick=0;tick<18;++tick) {
            const bool hit=wave.advance(.05f,&box,pass);
            if (hit) assert(tick>=7&&tick<=10);
            count+=hit;
        }
        assert(wave.tiles().empty());
        return count;
    };
    assert(run(station,open)==1);
    Front gated;
    gated.start({0,.04f,0},8.f,10.f,1);
    int rejections=0;
    for (int tick=0;tick<10;++tick) {
        assert(!gated.advance(.05f,&station,open,[&](float at) {
            assert(at>=0.f&&at<=1.f);
            ++rejections;
            return false;
        }));
    }
    assert(rejections>0&&!gated.connected());
    // То же пересечение осталось доступно, когда сектор разрешил контакт.
    assert(gated.advance(.05f,&station,open));
    assert(gated.connected());

    assert(run(station,wall)==0);
    assert(run(jumping,open)==0);
    assert(run(player(9,0,0),open)==0);
    assert(run(player(5,0,1.5f),open)==0); // Видимый зазор между плитками безопасен.
    Front wave;
    wave.start({0,.04f,0},8.f,10.f,4);
    for (int i=0;i<10;++i) wave.advance(.05f,nullptr,wall);
    assert(wave.tiles().size()==4);
    assert(!wave.tiles()[0].visible && wave.tiles()[1].visible);
    wave.cancel();
    assert(wave.tiles().empty());
    puts("Boss wave: visual bounds, travel time, wall, jump, gap and one hit passed");
    return 0;
}
int main(int argc,char** argv) {
    if (argc==3 && std::string(argv[1])=="wave") return check_ground_wave(argv[2]);
    if (argc==3 && std::string(argv[1])=="sun_body") return check_sun_body(argv[2]);
    if (argc==3 && std::string(argv[1])=="moon") return check_moon_blade(argv[2]);
    if (argc==3 && std::string(argv[1])=="sun") return check_sun_hand(argv[2]);
    assert(argc==2);
    check_windows_and_motion();
    check_charge();
    const std::string asset=argv[1];
    Knight_Adaptive_Tactics trained_hit,trained_miss;
    for (auto scene:{"Armor","Cracked","Fur"}) {
        Mob mob;
        assert(mob.load(asset,scene));
        const int bone=mob.bone_index("Prop_Axe");
        glm::vec3 low,high;
        assert(mob.get_local_bounds(low,high));
        auto fit=Knight_Visual_Fit::from_idle_bounds(low.y,high.y,7.f);
        assert(fit);
        mob.set_scale(fit->scale);
        mob.set_position({0,fit->origin_y,0});
        unsigned count=0;
        float nearest=10.f,farthest=0.f;
        for(int i=16;i<=46;++i) {
            const float distance=i*.1f;
            if (trace(mob,bone,"Attack_Slash",swipe,player(0,0,distance),false,true)) {
                ++count;nearest=std::min(nearest,distance);farthest=distance;
            }
        }
        const unsigned hit=trace(mob,bone,"Attack_Slash",swipe,player(0,0,2.5f),false,true);
        const unsigned miss=trace(mob,bone,"Attack_Slash",swipe,player(0,0,6.f),false,true);
        const unsigned blocked=trace(mob,bone,"Attack_Slash",swipe,player(0,0,2.5f),true,true);
        const unsigned crouch=trace(mob,bone,"Attack_Slash",swipe,player(0,0,2.5f,1.4f),false,true);
        unsigned double_first=0,double_second=0;
        // У двойного взмаха окна проверяются независимо. Игрок не обязан
        // оставаться на месте между взмахами, поэтому ищем цели каждого окна.
        for (int x=-8;x<=8;++x) {
            const auto mask=trace(mob,bone,"Attack_Double",double_swipe,player(x*.25f,0,2.6f),false,true);
            double_first|=mask&1; double_second|=mask&2;
        }
        unsigned rage_hit=0;
        for (int distance=22;distance<=35;++distance)
            rage_hit|=trace(mob,bone,"Attack_Rage",rage,player(0,0,distance*.1f),false,true);
        const unsigned rage_miss=trace(mob,bone,"Attack_Rage",rage,player(0,0,6.f),false,true);
        const unsigned rage_wall=trace(mob,bone,"Attack_Rage",rage,player(0,0,2.7f),true,true);
        std::printf("%s rage contact/miss/wall %u/%u/%u\n",scene,rage_hit,rage_miss,rage_wall);
        const unsigned spin_hit=trace(mob,bone,"Spin",spin,player(0,0,2.5f),false,true);
        std::printf("%s scale %.3f; front %.2f..%.2f (%u poses); hit/miss/blocked/crouch %u/%u/%u/%u; double %u/%u; spin %u\n",
                    scene,fit->scale,nearest,farthest,count,hit,miss,blocked,crouch,double_first,double_second,spin_hit);
        std::fflush(stdout);
        assert(hit==1 && miss==0 && blocked==0);
        assert(double_first==1 && double_second==2 && spin_hit==1);
        assert(rage_hit==1 && rage_miss==0 && rage_wall==0);
        trained_hit.complete_attack(1,hit!=0);
        trained_miss.complete_attack(1,miss!=0);
    }
    assert(trained_hit.preference(1)>trained_miss.preference(1));
    std::printf("AI preference: actual hits %.3f, actual misses %.3f\n",
                trained_hit.preference(1),trained_miss.preference(1));
}
