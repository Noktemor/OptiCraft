#version 450
// Procedural sun, eclipse and 32 lunar phases. Draw BEFORE world depth, so the
// opaque scene naturally hides the discs; no sky quad writes to depth.
layout(location=0) in vec2 screenUv;
layout(location=0) out vec4 color;
layout(push_constant) uniform Bodies {
    vec4 sun;  // screen center xy and ellipse semi-axis xy
    vec4 moon;
    vec4 phases; // sun visibility, darkness, moon visibility, illumination [-1,1]
    vec4 extra;  // moon darkness
} bodies;
vec4 disc(vec2 pos,vec4 screen,vec3 tint,float alpha,float illumination,float core){
    if(alpha<=0.0 || min(screen.z,screen.w)<0.00001)return vec4(0);
    vec2 p=(pos-screen.xy)/screen.zw;
    float d=length(p);
    if(d>=1.0)return vec4(0);
    float edge=1.0-smoothstep(0.92,1.0,d);
    float lit=1.0;
    if(illumination<=1.0){
        float terminator=-illumination*sqrt(max(0.0,1.0-p.y*p.y));
        lit=smoothstep(terminator-0.03,terminator+0.03,p.x);
    }
    float coreMask=core>0.0?1.0-smoothstep(core-0.02,core+0.02,d):0.0;
    vec3 rgb=mix(tint*mix(0.12,1.0,lit),vec3(0.0),coreMask);
    float opacity=mix(0.15,1.0,lit);
    return vec4(rgb,mix(edge*alpha*opacity,edge*alpha,coreMask));
}
// Combine translucent discs into a single straight-alpha overlay.
void over(inout vec4 acc,vec4 top){
    float a=top.a+acc.a*(1.0-top.a);
    if(a<=0.0)return;
    acc=vec4((top.rgb*top.a+acc.rgb*acc.a*(1.0-top.a))/a,a);
}
void main(){
    vec2 p=screenUv*2.0-1.0;
    vec4 composed=vec4(0);
    if(bodies.phases.x>0.0){
        vec4 halo=bodies.sun;
        halo.zw*=1.6;
        over(composed,disc(p,halo,vec3(1.0,1.0,0.90),
                bodies.phases.x*bodies.phases.y,2.0,0.0));
        over(composed,disc(p,bodies.sun,vec3(1.0,0.95,0.75),
                bodies.phases.x,2.0,bodies.phases.y));
    }
    if(bodies.phases.z>0.0){
        vec3 tint=mix(vec3(0.85,0.87,0.92),vec3(1.0),bodies.extra.x);
        over(composed,disc(p,bodies.moon,tint,bodies.phases.z,
                bodies.phases.w,0.5*bodies.extra.x));
    }
    if(composed.a<=0.0)discard;
    color=composed;
}
