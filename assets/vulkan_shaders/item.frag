#version 450
#extension GL_GOOGLE_include_directive : require
#define SCENE_LIGHT_SET 1
#include "dynamic_light.glsl"
layout(set=0,binding=0) uniform sampler2D atlas;
layout(location=0) in vec2 texCoord;
layout(location=1) in vec3 n;
layout(location=2) in float light;
layout(location=3) in vec3 worldPos;
layout(location=0) out vec4 color;
layout(push_constant) uniform View {mat4 vp; vec4 eyeAmbient; vec4 fogColorStart; vec4 fogEnd; vec4 heldLight;} camera;

void main(){
    if(light<0.0){
        float power=clamp(-light/15.0,0.0,1.0);
        vec3 copper=mix(vec3(.25,.105,.035),vec3(1.0,.68,.24),power);
        vec3 delta=worldPos-camera.eyeAmbient.xyz;
        float fogAmount=smoothstep(camera.fogColorStart.w,camera.fogEnd.x,length(delta));
        color=vec4(mix(copper,atmosphericFogColor(camera.fogColorStart.rgb,delta,camera.fogEnd.yzw,fogAmount),fogAmount),1.0);return;
    }
    vec4 c=texture(atlas,texCoord);if(c.a<0.1)discard;
    float packedValue=floor(light+0.5);
    float sky=floor(packedValue/16.0)/15.0;
    float block=mod(packedValue,16.0)/15.0;
    vec3 normal=normalize(n),delta=worldPos-camera.eyeAmbient.xyz;
    float range2=dot(delta,delta),range=sqrt(range2);
    vec3 brightness=atmosphericLight(sky,block,camera.eyeAmbient.w,normal,camera.fogEnd.yzw,atmosphericDistance(range));
    vec3 directLight=scenePointLightingAtRange(worldPos,normal,block,range2);
    vec3 lit=c.rgb*max(min(brightness+.40*directLight,vec3(1.55)),dynamicLightAtRange(worldPos,normal,camera.eyeAmbient.xyz,camera.heldLight,range));
    float fogAmount=smoothstep(camera.fogColorStart.w,camera.fogEnd.x,range);
    vec3 fogTint=atmosphericFogColor(camera.fogColorStart.rgb,worldPos-camera.eyeAmbient.xyz,camera.fogEnd.yzw,fogAmount);
    vec3 shaded=mix(lit,fogTint,fogAmount);
    color=vec4(shaded,c.a);
}
