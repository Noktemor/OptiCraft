#version 450
#extension GL_GOOGLE_include_directive : require
#define SCENE_LIGHT_SET 2
#include "dynamic_light.glsl"
#include "object_light.glsl"
layout(set=1,binding=0) uniform sampler2D albedo;
layout(location=0) in vec2 texCoord;
layout(location=1) in vec3 n;
layout(location=2) in vec3 worldPos;
layout(location=3) flat in vec2 lighting;
layout(location=4) flat in vec3 materialTint;
layout(location=0) out vec4 color;
layout(push_constant) uniform View {mat4 vp; vec4 eyeAmbient; vec4 fogColorStart; vec4 fogEnd; vec4 heldLight;} camera;

void main(){
    vec4 c=texture(albedo,texCoord);if(c.a<0.1)discard;
    vec3 normal=normalize(n);
    vec2 channels=objectLightChannels(lighting.y>0.0?lighting.y-1.0:240.0);
    vec3 baseline=objectLightmap(channels,camera.eyeAmbient.w,normal);
    vec3 local=scenePointLighting(worldPos,normal,channels.y,camera.eyeAmbient.xyz);
    vec3 lit=c.rgb*materialTint*max(min(baseline+0.40*local,vec3(1.55)),dynamicLight(worldPos,normal,camera.eyeAmbient.xyz,camera.heldLight));
    lit=mix(lit,vec3(1.0,0.15,0.15),clamp(lighting.x,0.0,1.0)*0.55);
    if(camera.fogColorStart.w<0.0){color=vec4(waterOptics(lit,camera.fogColorStart.rgb,distance(worldPos,camera.eyeAmbient.xyz),camera.fogEnd.x),c.a);return;}
    float fogAmount=smoothstep(camera.fogColorStart.w,camera.fogEnd.x,distance(worldPos,camera.eyeAmbient.xyz));
    vec3 fogTint=atmosphericFogColor(camera.fogColorStart.rgb,worldPos-camera.eyeAmbient.xyz,camera.fogEnd.yzw,fogAmount);
    vec3 shaded=mix(lit,fogTint,fogAmount);
    color=vec4(shaded,c.a);
}
