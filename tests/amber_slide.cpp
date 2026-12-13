#include "physics/Amber_Slide.h"
#include <cassert>
#include <iostream>

int main(){
    using namespace Amber_Slide;
    int reads=0;
    const auto wall=[&](int x,int y,int z){++reads;return x==4 && y>=2&&y<=8 && z==5;};
    assert(face_contact(5.32f,5.5f,.3f,1.8f,8.5f,8.45f,wall)==8.5f);
    reads=0;
    assert(!face_contact(5.5f,5.5f,.3f,1.8f,8.5f,8.45f,wall)&&reads==0);
    assert(!face_contact(5.28f,5.5f,.3f,1.8f,8.5f,8.45f,wall));
    assert(!face_contact(5.32f,6.31f,.3f,1.8f,8.5f,8.45f,wall));
    assert(!face_contact(5.32f,5.5f,.3f,1.8f,8.5f,8.6f,wall));
    assert(!face_contact(5.32f,5.5f,.3f,1.8f,1.95f,1.8f,
        [](int,int,int){return false;})); // unknown chunk or non-resin
    auto contact=face_contact(5.32f,5.5f,.3f,1.8f,9.2f,8.4f,wall);
    assert(contact&&std::abs(*contact-8.999f)<.0002f);
    auto fast=descend(9.2f,*contact,-16.f,.05f);
    assert(std::abs(fast.y-8.962f)<.001f&&fast.velocity==-1.f);
    auto down=descend(8.5f,8.5f,-30.f,.05f);
    assert(std::abs(down.y-8.45f)<.001f&&down.velocity==-1.f);
    assert(face_contact(-.32f,-2.5f,.3f,1.8f,4.1f,4.f,
        [](int x,int y,int z){return x==0&&y==4&&z==-3;})==4.1f);
    std::cout<<"PASS: selective amber contact, swept top crossing, steady slide and air release\n";
}
