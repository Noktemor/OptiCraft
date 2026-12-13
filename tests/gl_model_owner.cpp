// Real glTF parser and texture decoder, with recorded GL calls instead of a driver.
#include "mobs/Mob_Model.h"
#include <atomic>
#include <iostream>
#include <thread>
#include <vector>
#include <stdexcept>
static const auto main_thread=std::this_thread::get_id();
static std::atomic<int> gl_calls=0, bad_thread=0, generated=0, deleted=0, textures=0, fail_gen=0;
static int passed=0,total=0;
static void check(const char* msg,bool ok){++total;passed+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<msg<<'\n';}
static void call(){++gl_calls;if(std::this_thread::get_id()!=main_thread)++bad_thread;}
static void GLAD_API_PTR gen(GLsizei n,GLuint* p){call();for(int i=0;i<n;++i){if(fail_gen.exchange(0)){p[i]=0;continue;}p[i]=++generated;}}
static void GLAD_API_PTR del(GLsizei n,const GLuint* p){call();for(int i=0;i<n;++i)if(p[i])++deleted;}
static void GLAD_API_PTR bind_vao(GLuint){call();}
static void GLAD_API_PTR bind_buf(GLenum,GLuint){call();}
static void GLAD_API_PTR buf_data(GLenum,GLsizeiptr,const void*,GLenum){call();}
static void GLAD_API_PTR enable(GLuint){call();}
static void GLAD_API_PTR attr(GLuint,GLint,GLenum,GLboolean,GLsizei,const void*){call();}
static void GLAD_API_PTR attr_i(GLuint,GLint,GLenum,GLsizei,const void*){call();}
static void GLAD_API_PTR tex_param(GLenum,GLenum,GLint){call();}
static void GLAD_API_PTR tex_image(GLenum,GLint,GLint,GLsizei w,GLsizei h,GLint,GLenum,GLenum,const void* pixels){call();if(w>0&&h>0&&pixels)++textures;}
static void GLAD_API_PTR mipmap(GLenum){call();}
static void install(){
    glad_glGenVertexArrays=gen;glad_glGenBuffers=gen;glad_glGenTextures=gen;
    glad_glDeleteVertexArrays=del;glad_glDeleteBuffers=del;glad_glDeleteTextures=del;
    glad_glBindVertexArray=bind_vao;glad_glBindBuffer=bind_buf;glad_glBufferData=buf_data;
    glad_glEnableVertexAttribArray=enable;glad_glVertexAttribPointer=attr;glad_glVertexAttribIPointer=attr_i;
    glad_glBindTexture=bind_buf;glad_glTexParameteri=tex_param;glad_glTexImage2D=tex_image;glad_glGenerateMipmap=mipmap;
    gladUninstallGLDebug();
}
int main(){
    install();Mob_Model::open_gl_owner();
    std::shared_ptr<Mob_Model> m;
    bool loaded=false, off_thread_upload=true,asset_ok=false;
    std::thread worker([&]{m=Mob_Model::create();loaded=m->load_from_file("assets/mobs/sheep.glb");off_thread_upload=m->ensure_gl_uploaded();const auto a=m->vulkan_asset();asset_ok=a&&!a->vertices.empty()&&a->textures.size()>1;});worker.join();
    check("real glTF CPU decode on worker",loaded&&m->get_index_count()>0&&!m->get_cpu_vertices().empty());
    check("zero GL during load and Vulkan asset conversion",gl_calls==0&&asset_ok);
    check("worker upload rejected",!off_thread_upload&&m->get_vao()==0);
    auto tex=m->get_texture("albedo");check("decoded texture exists before GL upload",tex&&tex->is_loaded()&&!tex->model_rgba().empty()&&tex->get_id()==0);
    fail_gen=1;check("partial GL allocation does not publish ready mesh",!m->ensure_gl_uploaded());
    check("retry uploads real mesh and textures",m->ensure_gl_uploaded()&&m->get_vao()!=0&&textures>0&&tex->get_id()!=0);
    auto calls=gl_calls.load();check("second draw does not upload again",m->ensure_gl_uploaded()&&gl_calls==calls);
    const auto before=m->vulkan_asset();check("Vulkan asset unchanged after upload",before&&before->textures.size()>1);
    std::thread release([p=std::move(m)]() mutable {p.reset();});release.join();
    check("last release on worker makes no GL call",gl_calls==calls);
    std::thread wrong_drain([]{Mob_Model::drain_gl_retired();});wrong_drain.join();check("wrong thread cannot drain",gl_calls==calls);
    Mob_Model::drain_gl_retired();check("owner drains all names including partial retry",deleted==generated&&bad_thread==0);
    calls=gl_calls.load();Mob_Model::drain_gl_retired();check("drain twice does not double delete",gl_calls==calls);
    auto cpu=Mob_Model::create();check("second real asset loads",cpu->load_from_file("assets/mobs/cat.glb"));cpu.reset();check("never drawn model destruction has no GL",gl_calls==calls);
    auto old=Mob_Model::create();check("old context model loads and uploads",old->load_from_file("assets/mobs/sheep.glb")&&old->ensure_gl_uploaded());
    Mob_Model::close_gl_owner();calls=gl_calls.load();Mob_Model::open_gl_owner();check("old context names cannot be drawn in new epoch",!old->ensure_gl_uploaded());
    std::thread late([p=std::move(old)]() mutable {p.reset();});late.join();Mob_Model::drain_gl_retired();check("late release cannot delete old names in new context",gl_calls==calls);
    auto next=Mob_Model::create();check("new context accepts newly loaded model",next->load_from_file("assets/mobs/cat.glb")&&next->ensure_gl_uploaded());
    next.reset();Mob_Model::close_gl_owner();check("shutdown drains accepted retirements",bad_thread==0&&gl_calls>calls);
    std::cout<<"RESULT "<<passed<<'/'<<total<<'\n';return passed!=total;
}
