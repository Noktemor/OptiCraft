// Real OpenGL sky pass. Link with game objects, then run from the assets directory.
// Output cases: clear, cloudy, rain, night, clear after wind, no cloud layer.
#include <glad/gl.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <glm/gtc/matrix_transform.hpp>
#include <array>
#include <cassert>
#include <fstream>
#include <iostream>
#include <string>
#include "rendering/Renderer.h"
#include "rendering/atlas/Atlas_Registry.h"
int main(int argc,char** argv){
    assert(argc==2&&glfwInit());
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,4);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE);
    constexpr int W=1024,H=576;
    auto* window=glfwCreateWindow(W,H,"OptiCraft clouds",nullptr,nullptr);assert(window);
    glfwMakeContextCurrent(window);assert(gladLoadGL((GLADloadfunc)glfwGetProcAddress));
    assert(Atlas_Registry::get_instance().load_all("assets/atlases",true)>0);
    Renderer r;assert(r.initialize());
    glViewport(0,0,W,H);
    const glm::vec3 eye{41.5f,83.0f,106.f},front=glm::normalize(glm::vec3(.12f,.32f,-1.f));
    const glm::vec3 right=glm::normalize(glm::cross(front,glm::vec3(0,1,0))),up=glm::cross(right,front);
    const auto view=glm::lookAt(eye,eye+front,up);
    const auto projection=glm::perspective(glm::radians(62.f),float(W)/H,.05f,450.f);
    constexpr std::array<float,6> cloudiness{.18f,.62f,.85f,.18f,.18f,0.f};
    for(int i=0;i<int(cloudiness.size());++i){
        const bool night=i==3;
        const glm::vec3 sun=night?glm::normalize(glm::vec3(.40f,-.90f,.63f)):
            glm::normalize(glm::vec3(.65f,.76f,-.42f));
        const glm::vec3 base=night?glm::vec3(.052f,.073f,.161f):glm::vec3(.55f,.75f,.95f);
        r.clear_screen(base.r,base.g,base.b);
        r.draw_sky(eye,right,up,view,projection,sun,-sun,.7f,0.f,0.f,i==4?200.f:6.f,
                   night?0.f:1.f,cloudiness[i]);
        glFinish();
        std::vector<uint8_t> pixels(size_t(W)*H*3);
        glPixelStorei(GL_PACK_ALIGNMENT,1);
        glReadPixels(0,0,W,H,GL_RGB,GL_UNSIGNED_BYTE,pixels.data());
        assert(glGetError()==GL_NO_ERROR);
        std::ofstream out(std::string(argv[1])+std::to_string(i)+".ppm",std::ios::binary);
        out<<"P6\n"<<W<<' '<<H<<"\n255\n";
        for(int y=H-1;y>=0;--y)out.write(reinterpret_cast<const char*>(pixels.data()+size_t(y)*W*3),W*3);
    }
    std::cout<<"PASS six weather and motion cases through the OpenGL sky pass.\n";
}
