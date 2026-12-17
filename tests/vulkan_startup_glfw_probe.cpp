#include <vulkan/vulkan.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <dlfcn.h>
#include <cstdio>
#include <cstdlib>
static int api=GLFW_OPENGL_API;
extern "C" void glfwDefaultWindowHints() {
  api=GLFW_OPENGL_API;
  reinterpret_cast<void(*)()>(dlsym(RTLD_NEXT,"glfwDefaultWindowHints"))();
}
extern "C" void glfwWindowHint(int k,int v) {
  if(k==GLFW_CLIENT_API) api=v;
  reinterpret_cast<void(*)(int,int)>(dlsym(RTLD_NEXT,"glfwWindowHint"))(k,v);
}
extern "C" GLFWwindow* glfwCreateWindow(int w,int h,const char* title,GLFWmonitor* m,GLFWwindow* share) {
  std::fprintf(stderr,"[api-guard] Create %s\n",api==GLFW_NO_API?"Vulkan":"OpenGL");
  if(api!=GLFW_NO_API && std::getenv("TEST_REFUSE_OPENGL")) return nullptr;
  return reinterpret_cast<decltype(&glfwCreateWindow)>(dlsym(RTLD_NEXT,"glfwCreateWindow"))(w,h,title,m,share);
}
extern "C" VkResult glfwCreateWindowSurface(VkInstance i,GLFWwindow* w,const VkAllocationCallbacks* a,VkSurfaceKHR* s) {
  if(std::getenv("TEST_REFUSE_VULKAN_SURFACE")) return VK_ERROR_INITIALIZATION_FAILED;
  return reinterpret_cast<decltype(&glfwCreateWindowSurface)>(dlsym(RTLD_NEXT,"glfwCreateWindowSurface"))(i,w,a,s);
}
