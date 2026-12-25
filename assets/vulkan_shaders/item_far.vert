#version 450
layout(location=0) in vec4 bounds; // x0,x1,z0,z1
layout(location=1) in vec4 cornerY;
layout(constant_id=0) const uint compactY=0u;
layout(location=2) in vec4 uvBounds;
layout(location=3) in uint packedFace;
layout(location=0) out vec2 texCoord;
layout(location=1) out vec3 n;
layout(location=2) out float light;
layout(location=3) out vec3 worldPos;
layout(location=4) flat out uint itemPigment;
layout(push_constant) uniform View {mat4 vp; vec4 eyeAmbient; vec4 fogColorStart; vec4 fogEnd; vec4 heldLight;} camera;
void main(){
    uint corner=uint(gl_VertexIndex),dir=packedFace&7u;
    bool bc=corner==1u||corner==2u,ab=corner<2u;
    float x=bc?bounds.y:bounds.x,z=ab?bounds.w:bounds.z;
    switch(dir){
        case 0u:x=bounds.y;z=bc?bounds.z:bounds.w;break;
        case 1u:x=bounds.x;z=bc?bounds.w:bounds.z;break;
        case 2u:break;
        case 3u:z=ab?bounds.z:bounds.w;break;
        case 4u:z=bounds.w;break;
        case 5u:z=bounds.z;x=bc?bounds.x:bounds.y;break;
    }
    vec3 pos=vec3(x,cornerY[compactY!=0u?corner>>1u:corner],z);
    float magnitude=float((packedFace>>3u)&511u)*0.125;
    n=vec3(0.0);
    n[dir>>1u]=((dir&1u)!=0u)?-magnitude:magnitude;
    light=float((packedFace>>12u)&511u);itemPigment=0u;
    texCoord=vec2(bc?uvBounds.z:uvBounds.x,1.0-(corner>=2u?uvBounds.w:uvBounds.y));worldPos=pos;
    gl_Position=camera.vp*vec4(pos,1.0);
}
