// Optional limited software GL stand (EGL pbuffer, no display server).
#include <EGL/egl.h>
#include "rendering/opengl/GL_State_Guard.h"
#include <array>
#include <iostream>
#include <stdexcept>
using namespace OptiCraft::GL;
int main(){
    EGLDisplay d=eglGetDisplay(EGL_DEFAULT_DISPLAY);EGLint major=0,minor=0;
    if(d==EGL_NO_DISPLAY||!eglInitialize(d,&major,&minor)){std::cerr<<"EGL unavailable\n";return 77;}
    if(!eglBindAPI(EGL_OPENGL_API))return 77;
    EGLint cfg_attrs[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_BIT,EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_NONE};
    EGLConfig cfg{};EGLint n=0;if(!eglChooseConfig(d,cfg_attrs,&cfg,1,&n)||!n)return 77;
    EGLint surf_attrs[]={EGL_WIDTH,16,EGL_HEIGHT,16,EGL_NONE};auto surf=eglCreatePbufferSurface(d,cfg,surf_attrs);
    EGLint ctx_attrs[]={EGL_CONTEXT_MAJOR_VERSION,4,EGL_CONTEXT_MINOR_VERSION,3,EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
    auto ctx=eglCreateContext(d,cfg,EGL_NO_CONTEXT,ctx_attrs);
    if(ctx==EGL_NO_CONTEXT||surf==EGL_NO_SURFACE||!eglMakeCurrent(d,surf,surf,ctx))return 77;
    if(!gladLoadGL(reinterpret_cast<GLADloadfunc>(eglGetProcAddress)))return 77;
    std::cout<<"GL_RENDERER="<<glGetString(GL_RENDERER)<<'\n';
    unsigned total=0,pass=0;auto check=[&](bool b,const char* name){++total;pass+=b;std::cout<<(b?"PASS ":"FAIL ")<<name<<'\n';};
    glBindBuffer(0xFFFFFFFFu,0);check(glGetError()==GL_NO_ERROR,"old GLAD wrapper consumes genuine GL_INVALID_ENUM");
    gladUninstallGLDebug();glBindBuffer(0xFFFFFFFFu,0);check(glGetError()==GL_INVALID_ENUM,"raw GL dispatch exposes genuine GL_INVALID_ENUM");
    GLuint fbos[2]{},pbo=0;glGenFramebuffers(2,fbos);glBindFramebuffer(GL_DRAW_FRAMEBUFFER,fbos[0]);glBindFramebuffer(GL_READ_FRAMEBUFFER,fbos[1]);
    glGenBuffers(1,&pbo);glBindBuffer(GL_PIXEL_PACK_BUFFER,pbo);glBufferData(GL_PIXEL_PACK_BUFFER,4096,nullptr,GL_STREAM_READ);glPixelStorei(GL_PACK_ALIGNMENT,8);glPixelStorei(GL_PACK_ROW_LENGTH,20);glPixelStorei(GL_PACK_SKIP_ROWS,1);glPixelStorei(GL_PACK_SKIP_PIXELS,2);glViewport(1,2,10,11);
    try{Capture_State_Guard g;glBindFramebuffer(GL_FRAMEBUFFER,0);glViewport(0,0,16,16);g.tight_cpu_pack();std::array<unsigned char,3> pixel{};glReadPixels(0,0,1,1,GL_RGB,GL_UNSIGNED_BYTE,pixel.data());check(glGetError()==GL_NO_ERROR,"real CPU RGB readback despite previous PBO and packing");throw std::runtime_error("test");}catch(const std::runtime_error&){}
    GLint draw=0,read=0,pack=0,row=0,skipr=0,skipp=0,align=0,vp[4]{};glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&draw);glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING,&read);glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&pack);glGetIntegerv(GL_PACK_ROW_LENGTH,&row);glGetIntegerv(GL_PACK_SKIP_ROWS,&skipr);glGetIntegerv(GL_PACK_SKIP_PIXELS,&skipp);glGetIntegerv(GL_PACK_ALIGNMENT,&align);glGetIntegerv(GL_VIEWPORT,vp);
    check(draw==GLint(fbos[0])&&read==GLint(fbos[1])&&pack==GLint(pbo)&&row==20&&skipr==1&&skipp==2&&align==8&&vp[0]==1&&vp[1]==2&&vp[2]==10&&vp[3]==11,"real GL state restored after exception");
    GLuint query=0;glGenQueries(1,&query);bool pending=false;std::size_t index=0;
    try{Elapsed_Query_Guard g(pending,index,2);g.begin(query);throw 1;}catch(...){}
    GLint current=-1;glGetQueryiv(GL_TIME_ELAPSED,GL_CURRENT_QUERY,&current);check(pending&&index==1&&current==0&&glGetError()==GL_NO_ERROR,"real GL query closed on exception");
    glDeleteQueries(1,&query);glDeleteBuffers(1,&pbo);glDeleteFramebuffers(2,fbos);eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);eglDestroyContext(d,ctx);eglDestroySurface(d,surf);eglTerminate(d);std::cout<<pass<<'/'<<total<<'\n';return pass==total?0:1;
}
