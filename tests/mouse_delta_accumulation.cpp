#include "input/Input_Manager.h"
#include "utils/configs/Config_Camera.h"
#include <cmath>
#include <iostream>
struct GLFWwindow {};
extern "C" int glfwGetKey(GLFWwindow*,int){return 0;}
extern "C" int glfwGetMouseButton(GLFWwindow*,int){return 0;}
extern "C" void glfwGetCursorPos(GLFWwindow*,double* x,double* y){*x=50.0;*y=60.0;}
int pass=0,total=0;
void check(const char* label,bool ok) {++total;pass+=ok;std::cout<<(ok?"PASS ":"FAIL ")<<label<<'\n';}
bool near(float a,float b){return std::abs(a-b)<0.0001f;}
int main(){
    GLFWwindow window;
    Input_Manager input(&window);
    input.update_mouse(10,10);
    auto a=input.get_mouse_delta();
    check("first callback calibrates cursor without movement",near(a.x,0)&&near(a.y,0));
    input.update_mouse(20,8);
    a=input.get_mouse_delta();
    check("single callback retains x sensitivity",near(a.x,10*Config::mouse_sensitivity));
    check("single callback retains inverted y sense",near(a.y,2*Config::mouse_sensitivity));
    input.update_mouse(25,3);
    a=input.get_mouse_delta();
    check("two cursor callbacks accumulate x",near(a.x,15*Config::mouse_sensitivity));
    check("two cursor callbacks accumulate y",near(a.y,7*Config::mouse_sensitivity));
    input.update_mouse(12,6);
    a=input.get_mouse_delta();
    check("reverse movement combines signed deltas",near(a.x,2*Config::mouse_sensitivity)&&near(a.y,4*Config::mouse_sensitivity));
    input.reset_mouse_delta();
    a=input.get_mouse_delta();
    check("frame reset clears both axes",near(a.x,0)&&near(a.y,0));
    input.update_mouse(14,9);
    a=input.get_mouse_delta();
    check("post-reset callback uses last physical cursor",near(a.x,2*Config::mouse_sensitivity)&&near(a.y,-3*Config::mouse_sensitivity));
    input.reset_mouse_tracking();
    a=input.get_mouse_delta();
    check("UI focus transition clears accumulated mouse movement",near(a.x,0)&&near(a.y,0));
    input.update_mouse(51,58);
    a=input.get_mouse_delta();
    check("new cursor tracking starts from current window cursor",near(a.x,Config::mouse_sensitivity)&&near(a.y,2*Config::mouse_sensitivity));
    std::cout<<"RESULT "<<pass<<'/'<<total<<'\n';
    return pass==total?0:1;
}
