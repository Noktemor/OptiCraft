#include "rendering/opengl/GL_State_Guard.h"
#include <array>
#include <iostream>
#include <stdexcept>
#include <algorithm>
using namespace OptiCraft::GL;
struct State {
    GLint draw=11,read=22,rb=33,pbo=44,align=8,row=15,skipr=2,skipp=3;
    std::array<GLint,4> vp{1,2,300,400};
    bool operator==(const State&) const=default;
};
State gls; unsigned calls=0,errors=0; GLenum persistent=GL_NO_ERROR; unsigned begins=0,ends=0; bool active=false,inject_buffer_error=false;
static GLenum GLAD_API_PTR fake_error(){++calls;if(errors){--errors;return GL_INVALID_OPERATION;}return persistent;}
static void GLAD_API_PTR fake_get(GLenum e,GLint* v){switch(e){case GL_DRAW_FRAMEBUFFER_BINDING:*v=gls.draw;break;case GL_READ_FRAMEBUFFER_BINDING:*v=gls.read;break;case GL_RENDERBUFFER_BINDING:*v=gls.rb;break;case GL_PIXEL_PACK_BUFFER_BINDING:*v=gls.pbo;break;case GL_PACK_ALIGNMENT:*v=gls.align;break;case GL_PACK_ROW_LENGTH:*v=gls.row;break;case GL_PACK_SKIP_ROWS:*v=gls.skipr;break;case GL_PACK_SKIP_PIXELS:*v=gls.skipp;break;case GL_VIEWPORT:std::copy(gls.vp.begin(),gls.vp.end(),v);break;}}
static void GLAD_API_PTR fake_fbo(GLenum e,GLuint v){if(e==GL_FRAMEBUFFER||e==GL_DRAW_FRAMEBUFFER)gls.draw=v;if(e==GL_FRAMEBUFFER||e==GL_READ_FRAMEBUFFER)gls.read=v;}
static void GLAD_API_PTR fake_rb(GLenum,GLuint v){gls.rb=v;}
static void GLAD_API_PTR fake_buffer(GLenum,GLuint v){gls.pbo=v;if(inject_buffer_error)errors=1;}
static void GLAD_API_PTR fake_viewport(GLint x,GLint y,GLsizei w,GLsizei h){gls.vp={x,y,w,h};}
static void GLAD_API_PTR fake_pack(GLenum e,GLint v){switch(e){case GL_PACK_ALIGNMENT:gls.align=v;break;case GL_PACK_ROW_LENGTH:gls.row=v;break;case GL_PACK_SKIP_ROWS:gls.skipr=v;break;case GL_PACK_SKIP_PIXELS:gls.skipp=v;break;}}
static void GLAD_API_PTR fake_begin(GLenum,GLuint){++begins;active=true;}
static void GLAD_API_PTR fake_end(GLenum){++ends;active=false;}
struct Renderer {bool occlusion=true,sync=false; bool is_occlusion_enabled() const{return occlusion;}bool is_gpu_sync_residency_enabled()const{return sync;}void set_occlusion_enabled(bool v){occlusion=v;}void set_gpu_sync_residency(bool v){sync=v;}};
int main(){
    glad_glGetError=fake_error;glad_glGetIntegerv=fake_get;glad_glBindFramebuffer=fake_fbo;glad_glBindRenderbuffer=fake_rb;glad_glBindBuffer=fake_buffer;glad_glViewport=fake_viewport;glad_glPixelStorei=fake_pack;glad_glBeginQuery=fake_begin;glad_glEndQuery=fake_end;
    unsigned n=0,ok=0;auto check=[&](bool b,const char* name){++n;ok+=b;std::cout<<(b?"PASS ":"FAIL ")<<name<<'\n';};
    // The generated loader itself reproduces the old error swallowing. The
    // fake buffer operation reports an error through the real GLAD wrapper.
    inject_buffer_error=true;glBindBuffer(GL_PIXEL_PACK_BUFFER,44);check(glGetError()==GL_NO_ERROR,"baseline GLAD wrapper swallowed the buffer error");
    gladUninstallGLDebug();glBindBuffer(GL_PIXEL_PACK_BUFFER,44);check(glGetError()==GL_INVALID_OPERATION,"raw dispatch preserves buffer error");inject_buffer_error=false;calls=0;
    check(clear_errors_bounded()&&calls==1,"clean error queue");calls=0;errors=3;check(clear_errors_bounded()&&calls==4,"finite stale errors drained");calls=0;persistent=GL_INVALID_OPERATION;check(!clear_errors_bounded()&&calls==16,"persistent error bounded");calls=0;persistent=0x0507;check(!clear_errors_bounded()&&calls==1,"context loss immediate refusal");persistent=GL_NO_ERROR;
    const auto original=gls;{Capture_State_Guard g;glBindFramebuffer(GL_FRAMEBUFFER,99);glBindRenderbuffer(GL_RENDERBUFFER,66);glViewport(0,0,128,128);g.tight_cpu_pack();check(gls.pbo==0&&gls.align==1&&gls.row==0&&gls.skipr==0&&gls.skipp==0,"tight CPU readback, no PBO offsets");}check(gls==original,"all context state restored on success");
    try{Capture_State_Guard g;glBindFramebuffer(GL_FRAMEBUFFER,99);g.tight_cpu_pack();glViewport(0,0,1,1);throw std::bad_alloc();}catch(const std::bad_alloc&){}check(gls==original,"context state restored on exception");
    Renderer r;try{Capture_Render_Guard g(r);check(!r.occlusion&&r.sync,"capture renderer mode");throw std::runtime_error("render");}catch(...){}check(r.occlusion&&!r.sync,"renderer mode restored on exception");r.occlusion=false;r.sync=true;{Capture_Render_Guard g(r);}check(!r.occlusion&&r.sync,"original nondefault renderer mode restored");
    bool pending=false;std::size_t write=0;try{Elapsed_Query_Guard q(pending,write,3);q.begin(7);check(active,"query opened");throw std::bad_alloc();}catch(...){}check(!active&&pending&&write==1&&begins==1&&ends==1,"query closed and reserved on exception");{Elapsed_Query_Guard q(pending,write,3);q.begin(7);}check(begins==1&&ends==1&&write==1,"pending query never reused");pending=false;{Elapsed_Query_Guard q(pending,write,3);q.begin(0);}check(!pending&&write==1&&ends==1,"missing query does not end another query");
    bool stress=true;for(unsigned i=0;i<100000;++i){pending=false;try{Capture_State_Guard g;g.tight_cpu_pack();Elapsed_Query_Guard q(pending,write,3);q.begin(5);throw 1;}catch(...){}stress&=gls==original&&!active&&pending&&write<3;}check(stress&&begins==ends,"100000 exception paths restore state and close query");
    std::cout<<ok<<'/'<<n<<'\n';return ok==n?0:1;
}
