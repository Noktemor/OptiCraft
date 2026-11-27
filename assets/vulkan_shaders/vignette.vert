#version 450
// Full-screen triangle: no vertex buffers, no camera matrices or descriptors.
layout(location=0) out vec2 screenUv;
void main(){
    vec2 p=gl_VertexIndex==0?vec2(-1.0,-1.0):
           gl_VertexIndex==1?vec2( 3.0,-1.0):vec2(-1.0, 3.0);
    gl_Position=vec4(p,0.0,1.0);
    screenUv=p*0.5+0.5;
}
