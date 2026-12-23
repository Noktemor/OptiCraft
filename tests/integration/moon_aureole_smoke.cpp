// Real OpenGL sky controls. Run from an assets directory with an active display.
// Link with the OptiCraft game objects instead of main. Argument: PPM prefix.
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <array>
#include <cassert>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"

int main(int argc,char** argv){
    assert(argc==2&&glfwInit());
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    constexpr int W=1024,H=576;
    auto* win=glfwCreateWindow(W,H,"OptiCraft lunar aureole",nullptr,nullptr);assert(win);
    glfwMakeContextCurrent(win);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",true)>0);
    Renderer renderer;assert(renderer.initialize());
    glViewport(0,0,W,H);
    const glm::vec3 eye(16.f,110.f,29.f);
    const auto front=glm::normalize(glm::vec3(.04f,.30f,-1.f));
    const auto moon=glm::normalize(glm::vec3(.16f,.40f,-1.f));
    const auto right=glm::normalize(glm::cross(front,glm::vec3(0,1,0)));
    const auto up=glm::cross(right,front);
    const auto view=glm::lookAt(eye,eye+front,up);
    const auto projection=glm::perspective(glm::radians(64.f),float(W)/H,.1f,700.f);
    for(int mode=0;mode<4;++mode){
        const bool day=mode==2;
        renderer.clear_screen(day?.55f:.030f,day?.72f:.046f,day?.90f:.112f);
        renderer.draw_sky(eye,right,up,view,projection,day?moon:-moon,day?-moon:moon,
                          mode==1?-1.f:.84f,0.f,0.f,30.f,day?1.f:0.f,mode==3?.85f:.18f);
        glFinish();
        std::vector<uint8_t> pixels(size_t(W)*H*3);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
        assert(glGetError()==GL_NO_ERROR);
        std::ofstream out(std::string(argv[1])+std::to_string(mode)+".ppm",std::ios::binary);
        out<<"P6\n"<<W<<' '<<H<<"\n255\n";
        for(int y=H-1;y>=0;--y)out.write(reinterpret_cast<const char*>(pixels.data()+size_t(y)*W*3),W*3);
    }
    std::cout<<"PASS captured clear night, new moon, daylight and storm.\n";
}
