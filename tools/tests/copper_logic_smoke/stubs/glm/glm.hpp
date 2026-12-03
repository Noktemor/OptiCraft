#pragma once
namespace glm {
struct ivec3 { int x,y,z; constexpr ivec3(int a=0,int b=0,int c=0):x(a),y(b),z(c){};
 constexpr ivec3 operator+(ivec3 b)const{return {x+b.x,y+b.y,z+b.z};}
 constexpr ivec3 operator-(ivec3 b)const{return {x-b.x,y-b.y,z-b.z};}
 constexpr ivec3 operator-()const{return {-x,-y,-z};}
 ivec3& operator+=(ivec3 b){x+=b.x;y+=b.y;z+=b.z;return *this;}
 constexpr ivec3 operator*(int a)const{return {x*a,y*a,z*a};}
 constexpr bool operator==(ivec3 b)const{return x==b.x&&y==b.y&&z==b.z;}
 constexpr bool operator!=(ivec3 b)const{return !(*this==b);}
};
struct vec3{
 float x,y,z;
 constexpr vec3(float a=0):x(a),y(a),z(a){};
 constexpr vec3(float a,float b,float c):x(a),y(b),z(c){};
 constexpr explicit vec3(ivec3 p):x(float(p.x)),y(float(p.y)),z(float(p.z)){}
 float& operator[](int axis){return axis==0?x:axis==1?y:z;}
 constexpr float operator[](int axis) const{return axis==0?x:axis==1?y:z;}
 constexpr vec3 operator+(vec3 q)const{return {x+q.x,y+q.y,z+q.z};}
 constexpr vec3 operator-(vec3 q)const{return {x-q.x,y-q.y,z-q.z};}
 vec3& operator+=(vec3 q){x+=q.x;y+=q.y;z+=q.z;return *this;}
};
inline constexpr vec3 cross(vec3 a,vec3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline constexpr float dot(vec3 a,vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
}
