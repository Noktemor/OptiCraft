// Restricted stand: production Mob capture/replay and exchange, model fixture
// and recorded GL calls. No actual graphics context or glTF loader exercised.
#include "mobs/Mob.h"
#include "entities/player/Player_Model.h"
#include "core/game/Game_Frame_Exchange.h"
#include "core/game/Game_Entity_Frame_Exchange.h"
#include <atomic>
#include <thread>
#include <iostream>
#include <stdexcept>
#include <limits>
#include <filesystem>
#include <glm/gtc/matrix_transform.hpp>
static int calls=0, elements=0, boxes=0, model_destroyed=0, deletes=0;
static thread_local uint64_t mock_epoch=1;
static bool fail_next_gen=false;
uint64_t Mob_Model::gl_owner_epoch() noexcept{return mock_epoch;}
static std::vector<glm::mat4> transforms,uploaded_bones;
static int passed=0,total=0;
static void check(const char* name,bool ok){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<name<<'\n';}
// Only these symbols from the asset/driver layer are replaced.
Mob_Model::~Mob_Model(){++model_destroyed;}
std::shared_ptr<Mob_Model> Mob_Model::create(){return std::make_shared<Mob_Model>();}
bool Mob_Model::ensure_gl_uploaded() const{return true;}
bool Mob_Model::load_from_file(const std::string&){
    m_is_loaded=true;m_vao=11;m_index_count=12;
    m_primitive_ranges={{0,6,"body","albedo"},{6,6,"fur","albedo"}};
    m_bones.resize(2);m_bones[0].name="root";m_bones[1].name="head";
    m_bones[1].parent_index=0;m_bones[1].bind_translation={0,1,0};m_bone_eval_order={0,1};
    Animation_Clip clip;clip.name="Walk";clip.duration=1;Bone_Animation_Channel channel;channel.bone_index=0;
    channel.translation_keys={{0,{0,0,0}},{1,{1,0,0}}};clip.channels.push_back(channel);m_animations.emplace(clip.name,clip);
    Animation_Clip turn;turn.name="Turn";turn.duration=1.f;Bone_Animation_Channel rot;rot.bone_index=0;
    rot.rotation_keys={{0,glm::quat(1,0,0,0)},{1,glm::angleAxis(glm::radians(90.f),glm::vec3(0,0,1))}};
    turn.channels.push_back(rot);m_animations.emplace(turn.name,turn);
    set_bounds({-.3f,0,-.15f},{.3f,1.8f,.15f});return true;
}
bool Mob_Model::load_from_file(const std::string& path,const std::string&){return load_from_file(path);}
const std::vector<Mob_Model::Hit_Region>& Mob_Model::get_hit_regions() const {static const std::vector<Hit_Region> none;return none;}
const Animation_Clip* Mob_Model::find_animation(const std::string& s)const{auto it=m_animations.find(s);return it==m_animations.end()?nullptr:&it->second;}
Texture* Mob_Model::get_texture(const std::string&)const{return nullptr;}
std::shared_ptr<const OptiCraft::Vulkan::EntityAsset> Mob_Model::vulkan_asset()const{if(!m_vulkan_asset)m_vulkan_asset=std::make_shared<const OptiCraft::Vulkan::EntityAsset>();return m_vulkan_asset;}
Texture::~Texture()=default;
void Texture::bind(unsigned int)const{++calls;}
Shader::~Shader()=default;
void Shader::use()const{++calls;}
void Shader::set_int(const std::string&,int)const{++calls;}
void Shader::set_float(const std::string&,float)const{++calls;}
void Shader::set_vec3(const std::string&,const glm::vec3&)const{++calls;}
void Shader::set_vec4(const std::string&,const glm::vec4&)const{++calls;}
void Shader::set_mat4(const std::string& name,const glm::mat4& m)const{++calls;if(name=="model")transforms.push_back(m);}
void Shader::set_mat4_array(const std::string&,const std::vector<glm::mat4>& v)const{++calls;uploaded_bones=v;}
static void GLAD_API_PTR bind_vao(GLuint){++calls;}
static void GLAD_API_PTR draw_elements(GLenum,GLsizei,GLenum,const void*){++calls;++elements;}
static void GLAD_API_PTR draw_arrays(GLenum,GLint,GLsizei){++calls;++boxes;}
static void GLAD_API_PTR gen(GLsizei n,GLuint* p){++calls;for(int i=0;i<n;++i)p[i]=fail_next_gen?0:GLuint(i+20);fail_next_gen=false;}
static void GLAD_API_PTR del(GLsizei n,const GLuint* p){for(int i=0;i<n;++i)if(p[i])++deletes;}
static void GLAD_API_PTR bind_buffer(GLenum,GLuint){++calls;}
static void GLAD_API_PTR buffer_data(GLenum,GLsizeiptr,const void*,GLenum){++calls;}
static void GLAD_API_PTR enable(GLuint){++calls;}
static void GLAD_API_PTR attrib(GLuint,GLint,GLenum,GLboolean,GLsizei,const void*){++calls;}
static void GLAD_API_PTR bind_texture(GLenum,GLuint){++calls;}
static void GLAD_API_PTR parameter(GLenum,GLenum,GLint){++calls;}
static void GLAD_API_PTR tex_image(GLenum,GLint,GLint,GLsizei,GLsizei,GLint,GLenum,GLenum,const void*){++calls;}
static void GLAD_API_PTR active(GLenum){++calls;}
using Ex=Game_Entity_Frame_Exchange<int,int,int,OptiCraft::Vulkan::EntityDraw,int,int,Mob::GL_Draw>;
int main(){
    glad_glDeleteVertexArrays=del;glad_glDeleteBuffers=del;glad_glDeleteTextures=del;
    glad_glBindVertexArray=bind_vao;glad_glDrawElements=draw_elements;glad_glDrawArrays=draw_arrays;
    glad_glGenVertexArrays=gen;glad_glGenBuffers=gen;glad_glBindBuffer=bind_buffer;glad_glBufferData=buffer_data;
    glad_glEnableVertexAttribArray=enable;glad_glVertexAttribPointer=attrib;glad_glGenTextures=gen;
    glad_glBindTexture=bind_texture;glad_glTexParameteri=parameter;glad_glTexImage2D=tex_image;glad_glActiveTexture=active;
    gladUninstallGLDebug();
    Ex ex; const Shader shader; const glm::mat4 identity(1.f);
    std::weak_ptr<const Mob_Model> weak;
    Ex::Handle retained;
    {
        Mob m;check("fixture asset loaded",m.load("fixture"));m.set_position({1,2,3});m.set_hurt_flash(.5f);
        m.play_animation("Walk");m.update(.25f);m.set_hidden_bones_matching("head");m.set_hidden_material_matching("fur");
        m.set_anthropomorphic(true);m.equip(Mob_Equipment_Slot::Helmet,{Block_Types::Iron_Helmet,1});m.equip(Mob_Equipment_Slot::Boots,{Block_Types::Diamond_Boots,1});
        std::vector<Mob::GL_Draw> draws;
        const Mob::GL_Entity_Sink sink=[&](Mob::GL_Draw&& d){draws.push_back(std::move(d));};
        {Mob::Scoped_GL_Entity_Sink scope(sink);m.render(shader,identity,identity,1);}
        check("capture makes zero GL or shader calls",calls==0);
        check("capture yields one draw",draws.size()==1);
        if(draws.empty())return 1;
        auto& d=draws[0];weak=d.model;
        check("position and hurt flash retained",glm::vec3(d.transform[3])==glm::vec3(1,2,3)&&d.hurt_flash==.5f);
        check("animated bone and hidden child retained",d.has_skin&&d.bones.size()==2&&d.bones[0][3].x==.25f&&d.bones[1][0][0]==0.f);
        check("hidden material retained",d.hidden_material=="fur");
        check("helmet and pair of boots captured",d.armor[0].type==Block_Types::Iron_Helmet&&d.armor[3].type==Block_Types::Diamond_Boots&&d.armor[4].type==Block_Types::Diamond_Boots);
        check("empty armor slots remain empty",d.armor[1].type==Block_Types::Air&&d.armor[2].type==Block_Types::Air);
        ex.publish(1,{1},{1},1,{}, {1},{},false,std::move(draws));retained=ex.acquire();
        m.set_position({4,5,6});m.set_hidden_material_matching("");m.equip(Mob_Equipment_Slot::Helmet,{});m.update(.25f);
        std::vector<Mob::GL_Draw> newer;
        const Mob::GL_Entity_Sink sink2=[&](Mob::GL_Draw&& d){newer.push_back(std::move(d));};
        {Mob::Scoped_GL_Entity_Sink scope(sink2);m.render(shader,identity,identity,1);}
        check("GL capture keeps instance identity between poses",newer[0].motion.id!=0 && newer[0].motion.id==retained->gl_mob_draws[0].motion.id && newer[0].motion.position[0]==4.f);
        check("geometry shared across versions",newer.size()==1&&newer[0].model==retained->gl_mob_draws[0].model);
        check("newer pose and armor independent",newer[0].bones[0][3].x==.5f&&newer[0].armor[0].type==Block_Types::Air&&retained->gl_mob_draws[0].armor[0].type==Block_Types::Iron_Helmet);
        ex.publish(2,{2},{2},2,{}, {2},{},false,std::move(newer));
        check("old snapshot remains coherent",retained->simulation_tick==1&&retained->mob_effects[0]==1&&retained->gl_mob_draws[0].hidden_material=="fur");
        int inner=0,outer=0,vulkan=0;
        const Mob::GL_Entity_Sink s1=[&](Mob::GL_Draw&&){++outer;},s2=[&](Mob::GL_Draw&&){++inner;throw std::runtime_error("fixture");};
        std::uint64_t vk_id=0;
        const Mob::EntitySink vs=[&](OptiCraft::Vulkan::EntityDraw&& d){++vulkan;vk_id=d.motion.id;};
        {Mob::Scoped_GL_Entity_Sink scope(s1);try{Mob::Scoped_GL_Entity_Sink nested(s2);m.render(shader,identity,identity,1);}catch(const std::runtime_error&){}m.render(shader,identity,identity,1);{Mob::ScopedEntitySink vk(vs);m.render(shader,identity,identity,1);}}
        check("both backends use the same stable visual identity",vk_id==retained->gl_mob_draws[0].motion.id);
        check("nested scopes restore capture on exception and Vulkan stays separate",inner==1&&outer==1&&vulkan==1&&calls==0);
    }
    ex.invalidate();
    check("invalidation leaves retained frame usable",!ex.acquire()&&!weak.expired());
    // Cache is deliberately retained until the graphics owner finishes all frames.
    Mob::render_gl_draw(retained->gl_mob_draws[0],shader,identity,identity,.7f);
    check("replay hides fur and draws body",elements==1);
    check("replay draws helmet and both boots",boxes==3&&transforms.size()==4);
    check("replay uses captured transform",glm::vec3(transforms[0][3])==glm::vec3(1,2,3));
    // 4 readers retain model/pose/armor while owner replaces completed frames.
    std::atomic<bool> start=false,stop=false,bad=false;std::atomic<int> ready=0,reads=0;
    std::vector<std::thread> readers;
    for(int i=0;i<4;++i)readers.emplace_back([&]{++ready;while(!start.load())std::this_thread::yield();do{auto f=ex.acquire();if(f){auto n=f->simulation_tick;const auto& d=f->gl_mob_draws[0];if(d.transform[3].x!=float(n)||d.bones[0][3].x!=float(n)||f->mob_effects[0]!=int(n)||d.hurt_flash!=float(n)||!d.model)bad=true;++reads;}}while(!stop.load());});
    while(ready.load()!=4)std::this_thread::yield();start=true;
    for(int n=1;n<=20000;++n){auto d=retained->gl_mob_draws[0];d.transform[3].x=float(n);d.bones[0][3].x=float(n);d.hurt_flash=float(n);ex.publish(n,{n},{n},n,{}, {n},{},false,{std::move(d)});}
    stop=true;for(auto& t:readers)t.join();
    check("20000 publications, four readers, no mixed poses",!bad.load()&&reads.load()>0);
    ex.invalidate();retained.reset();check("cache retains model before graphics shutdown",!weak.expired()&&model_destroyed==0);
    Mob::clear_model_cache();check("model released after readers and cache retire",weak.expired()&&model_destroyed==1);
    // Production uses an asset, but the stand's decoder is mocked.
    Player_Model production;production.ensure_loaded();
    check("player asset presence controls fallback",production.is_loaded()==std::filesystem::exists("assets/mobs/player.glb"));
    check("production capture follows asset presence",bool(production.capture_frame({},0,false))==production.is_loaded());
    production.reset();
    Mob avatar;check("player fixture asset loaded",avatar.load("player-fixture"));
    avatar.set_position({7,8,9});avatar.set_yaw_degrees(40);avatar.set_hidden_bones_matching("head");
    avatar.play_animation("Walk");avatar.update(.25f);
    int before_calls=calls;
    auto pf=Player_Model::capture_pose(avatar,{1,2,3},25,false);
    check("player capture issues no GL calls",calls==before_calls);
    check("world and preview share asset",pf.world.model&&pf.world.model==pf.preview.model);
    check("world and preview positions independent",glm::vec3(pf.world.transform[3])==glm::vec3(1,2,3)&&glm::vec3(pf.preview.transform[3])==glm::vec3(0));
    check("world head hidden and preview head visible",pf.world.bones[1][0][0]==0.f&&pf.preview.bones[1][0][0]==1.f);
    check("capture preserves source transform",avatar.get_position()==glm::vec3(7,8,9)&&avatar.get_yaw_degrees()==40);
    auto vp=Player_Model::capture_pose(avatar,{2,3,4},10,true);
    check("Vulkan capture has no GL pose",vp.vulkan_world.asset&&!vp.world.model&&!vp.preview.model&&vp.vulkan_world.pose.model[12]==2&&vp.vulkan_world.pose.bones[1][0]==0);
    check("Vulkan capture remains CPU only",calls==before_calls);
    int leaked=0;const Mob::EntitySink outer=[&](auto&&){++leaked;};
    {Mob::ScopedEntitySink scope(outer);auto nested=Player_Model::capture_pose(avatar,{},0,false);check("GL capture independent of outer Vulkan sink",nested.world.model&&nested.preview.model&&leaked==0);avatar.render(shader,identity,identity,1);}
    check("outer Vulkan capture restored",leaked==1);
    Game_Frame_Exchange players;Game_Frame_View frame;frame.player_model=std::make_shared<const Player_Model_Frame>(pf);players.publish(std::move(frame));auto old=players.acquire();
    avatar.update(.25f);auto newer=Player_Model::capture_pose(avatar,{4,5,6},0,false);Game_Frame_View next;next.player_model=std::make_shared<const Player_Model_Frame>(newer);players.publish(std::move(next));
    check("old player pose retained after update",old->player_model->world.bones[0][3].x==.25f&&players.acquire()->player_model->world.bones[0][3].x==.5f);
    players.invalidate();check("player snapshot survives world invalidation",!players.acquire()&&old->player_model->world.model);
    auto original=old->player_model->preview.transform;transforms.clear();Player_Model::render_preview(*old->player_model,shader,identity,identity,.7f,35);
    check("preview rotation does not mutate immutable snapshot",old->player_model->preview.transform==original&&!transforms.empty()&&transforms[0]!=original);
    check("world pose unchanged by preview replay",glm::vec3(old->player_model->world.transform[3])==glm::vec3(1,2,3));
    // Armor cache lives on the GL owner and retries a failed first upload.
    const auto old_deletes=deletes;Mob::release_gl_armor();check("armor owner releases nine names (VAO, VBO, seven textures)",deletes-old_deletes==9);
    Mob armored;armored.load("player-fixture");armored.set_anthropomorphic(true);armored.equip(Mob_Equipment_Slot::Helmet,{Block_Types::Iron_Helmet,1});
    auto armor=Player_Model::capture_pose(armored,{},0,false).world;
    fail_next_gen=true;auto old_boxes=boxes;Mob::render_gl_draw(armor,shader,identity,identity,1);check("armor allocation failure skips incomplete draw",boxes==old_boxes);
    Mob::render_gl_draw(armor,shader,identity,identity,1);check("armor retries after allocation failure",boxes==old_boxes+1);
    auto stale_deletes=deletes;mock_epoch=2;Mob::render_gl_draw(armor,shader,identity,identity,1);check("new context does not delete stale names",deletes==stale_deletes&&boxes==old_boxes+2);
    std::thread foreign([]{mock_epoch=0;Mob::release_gl_armor();});foreign.join();check("foreign release cannot delete owner resources",deletes==stale_deletes);
    Mob::release_gl_armor();check("new owner releases its own armor names",deletes-stale_deletes==9);
    Mob::clear_model_cache();
    // Test actual producer, atomic publication and both renderer paths, with
    // a rotating parent and a translated child. Matrix LERP would shorten it.
    {
        Ex animated;
        Mob actor;actor.load("hierarchy-fixture");actor.play_animation("Turn",false);actor.set_yaw_degrees(350.f);
        const auto now=Ex::Clock::time_point{}+std::chrono::seconds(1);
        auto capture=[&](uint64_t tick,uint64_t world=1){
            std::vector<Mob::GL_Draw> gd;std::vector<OptiCraft::Vulkan::EntityDraw> vd;
            const Mob::GL_Entity_Sink gl=[&](auto&& d){gd.push_back(std::move(d));};
            const Mob::EntitySink vk=[&](auto&& d){vd.push_back(std::move(d));};
            {Mob::Scoped_GL_Entity_Sink scope(gl);actor.render(shader,identity,identity,1);}
            {Mob::ScopedEntitySink scope(vk);actor.render(shader,identity,identity,1);}
            animated.publish(tick,{},{},0,std::move(vd),{},{},false,std::move(gd),world,.05,now);
        };
        auto draw_gl=[&](const Mob::GL_Draw& d,float a){transforms.clear();Mob::render_gl_draw(d,shader,identity,identity,1,nullptr,a);};
        auto draw_vk=[](OptiCraft::Vulkan::EntityDraw d,float a){Mob::interpolate_vulkan_draw(d,a);return d;};
        auto close=[](float a,float b){return std::abs(a-b)<2e-5f;};
        auto same_matrix=[&](const glm::mat4& a,const std::array<float,16>& b){for(int c=0;c<4;++c)for(int j=0;j<4;++j)if(!close(a[c][j],b[c*4+j]))return false;return true;};
        capture(1);auto first=animated.acquire();actor.set_yaw_degrees(10.f);actor.set_position({2,0,0});actor.update(1.f);capture(2);
        auto latest=animated.acquire();const auto& gl=latest->gl_mob_draws[0];const auto& vk=latest->mob_draws[0];
        draw_gl(gl,.5f);auto half=draw_vk(vk,.5f);
        check("root rotation follows short arc 350 to 10",close(transforms[0][0][0],1.f)&&close(transforms[0][0][2],0.f)&&close(transforms[0][3].x,1.f));
        const float k=std::sqrt(.5f);
        check("child follows parent rotation along arc",close(uploaded_bones[1][3].x,-k)&&close(uploaded_bones[1][3].y,k));
        check("child limb length is preserved",close(glm::length(glm::vec3(uploaded_bones[1][3])),1.f));
        check("GL and Vulkan share root and bone interpolation",same_matrix(transforms[0],half.pose.model)&&same_matrix(uploaded_bones[0],half.pose.bones[0])&&same_matrix(uploaded_bones[1],half.pose.bones[1]));
        check("current immutable pose unchanged by sampling",gl.bones[1][3].x<-.99f&&vk.pose.bones[1][12]<-.99f);
        draw_gl(gl,0);auto begin=draw_vk(vk,0);
        check("alpha zero matches prior root and hierarchy",same_matrix(transforms[0],first->mob_draws[0].pose.model)&&same_matrix(uploaded_bones[1],first->mob_draws[0].pose.bones[1])&&same_matrix(uploaded_bones[1],begin.pose.bones[1]));
        draw_gl(gl,1);auto end=draw_vk(vk,1);
        check("alpha one is exact published pose",transforms[0]==gl.transform&&uploaded_bones==gl.bones&&end.pose.model==vk.pose.model&&end.pose.bones==vk.pose.bones);
        draw_gl(gl,std::numeric_limits<float>::quiet_NaN());auto nan=draw_vk(vk,std::numeric_limits<float>::quiet_NaN());
        check("invalid alpha snaps",transforms[0]==gl.transform&&uploaded_bones==gl.bones&&nan.pose.bones==vk.pose.bones);
        // Real renderer-side work: replay 192 copies of a two-joint pose, with
        // both translation and rotation changing. Do not claim this is FPS.
        std::array<double,5> costs{};double checksum=0.0;
        constexpr int frames=1000,draw_count=192;
        for(auto& cost:costs) {
            const auto start=std::chrono::steady_clock::now();
            for(int n=0;n<frames;++n) for(int j=0;j<draw_count;++j) {
                auto pose=draw_vk(vk,.5f);
                checksum+=pose.pose.model[12]+pose.pose.bones[1][13];
            }
            cost=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count()/frames;
        }
        std::sort(costs.begin(),costs.end());
        std::cout<<"BENCH 192 two-joint VK draw copies/sample median_us="<<costs[2]<<" checksum="<<checksum<<'\n';
        actor.set_hidden_bones_matching("head");capture(3);auto hidden=animated.acquire();draw_gl(hidden->gl_mob_draws[0],.2f);auto hv=draw_vk(hidden->mob_draws[0],.2f);
        check("current hidden joint stays hidden throughout blend",uploaded_bones[1][0][0]==0.f&&uploaded_bones[1][1][1]==0.f&&hv.pose.bones[1][0]==0.f);
        capture(4);auto still=animated.acquire();draw_gl(still->gl_mob_draws[0],.5f);
        check("unchanged skeleton skips reconstruction",!still->gl_mob_draws[0].interpolate_skeleton&&!still->mob_draws[0].interpolate_skeleton&&uploaded_bones==still->gl_mob_draws[0].bones);
        actor.set_yaw_degrees(90.f);capture(5,2);auto next_world=animated.acquire();draw_gl(next_world->gl_mob_draws[0],.5f);
        check("new world cannot use prior animation sample",!next_world->gl_mob_draws[0].motion.matched&&transforms[0]==next_world->gl_mob_draws[0].transform);
        check("animation retains only neighboring sample, not frame chain",gl.previous_animation==first->gl_mob_draws[0].animation&&still->gl_mob_draws[0].previous_animation==hidden->gl_mob_draws[0].animation);
        Mob::clear_model_cache();
    }
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed==total?0:1;
}
