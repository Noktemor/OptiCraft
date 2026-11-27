#version 450
// Screen-space overlay. Runs AFTER sky/opaque/alpha/entities/items and BEFORE HUD.
// Coverage is independent of world geometry and is never hidden behind water.
layout(location=0) in vec2 screenUv;
layout(location=0) out vec4 color;
layout(push_constant) uniform Params {float strength;} params;
void main(){
    vec2 p=(screenUv-0.5)*2.0;
    float radius=length(p);
    float alpha=clamp(params.strength,0.0,0.75)*smoothstep(0.35,1.26,radius);
    color=vec4(0.0,0.0,0.0,alpha);
}
