#pragma once
#include <cstdint>
namespace glm {
struct ivec3 {int x=0,y=0,z=0;};
struct vec3 {
    float x=0,y=0,z=0;
    vec3()=default;
    explicit vec3(float a):x(a),y(a),z(a){}
    vec3(float a,float b,float c):x(a),y(b),z(c){}
    explicit vec3(ivec3 p):x(float(p.x)),y(float(p.y)),z(float(p.z)){}
    float& operator[](int i) {return i==0?x:i==1?y:z;}
    float operator[](int i)const{return i==0?x:i==1?y:z;}
    vec3& operator+=(vec3 p) {x+=p.x;y+=p.y;z+=p.z;return *this;}
};
}
enum class Block_Shape {Wire};
struct Shape_Box {glm::vec3 lo,hi;};
inline int shape_boxes(Block_Shape,std::uint8_t shape,Shape_Box output[16]) {
    // Deterministic limited geometry stub. The actual emitting function is
    // compiled from production Copper_Wire_Visual.h, not copied into this test.
    output[0]={{0.10f,0.f,0.20f},{0.90f,0.10f,0.80f}};
    if(shape%3==0) {
        output[1]={{0.f,0.f,0.f},{0.10f,0.76f,0.20f}};
        return 2;
    }
    return 1;
}
