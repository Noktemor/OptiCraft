// Stage 151 - lighting common: block-light provides occlusion; a tiny per-frame
// scene-light list adds colored, camera-local direct light without remeshing.
// No shadow rays/GI. Frame descriptors use std430: 16-byte header + 16*32 B.
vec3 dynamicLight(vec3 p,vec3 n,vec3 eye,vec4 light){
    if(light.w<=0.0)return vec3(0.0);
    vec3 delta=eye-p;
    float d=length(delta);
    if(d>=light.w)return vec3(0.0);
    float attenuation=pow(max(0.0,1.0-d/light.w),1.15);
    float diffuse=0.40+0.60*max(dot(n,delta/max(d,0.001)),0.0);
    return light.rgb*attenuation*diffuse*min(light.w/13.0,1.0);
}
// Restrained daylight, more readable colored block light. The minimum is lower
// than Stage 150 (0.32), but this is not pitch-black Minecraft lighting.
vec3 worldLightResponse(float sky,float block,float skyAmbient,float direct){
    float day=max(0.09,sky*skyAmbient*direct*0.91);
    float emitted=pow(block,1.06)*1.22;
    return max(vec3(day),vec3(1.0,0.83,0.64)*emitted);
}
#ifdef SCENE_LIGHT_SET
struct SceneLight {vec4 centerRadius;vec4 colorIntensity;};
layout(std430,set=SCENE_LIGHT_SET,binding=0) readonly buffer SceneLights {
    uvec4 sceneCount;
    SceneLight sceneLights[16];
};
vec3 scenePointLighting(vec3 p,vec3 n,float bakedBlockLight,vec3 eye){
    // Sources are selected within 40 blocks of the camera; max radius is 15.
    vec3 eyeDelta=p-eye;
    if(dot(eyeDelta,eyeDelta)>3025.0)return vec3(0.0);
    // The propagated voxel light is the visibility mask. A torch behind an
    // opaque wall cannot directly illuminate a cell with zero block-light.
    float visibility=smoothstep(0.0,0.20,bakedBlockLight);
    if(visibility<=0.0)return vec3(0.0);
    vec3 result=vec3(0.0);
    for(uint i=0u;i<min(sceneCount.x,16u);++i){
        vec3 delta=sceneLights[i].centerRadius.xyz-p;
        float radius=sceneLights[i].centerRadius.w;
        float d2=dot(delta,delta);
        if(radius<=0.0 || d2>=radius*radius)continue;
        float d=sqrt(d2);
        float attenuation=pow(max(0.0,1.0-d/radius),1.35);
        float diffuse=0.40+0.60*max(dot(n,delta/max(d,0.001)),0.0);
        result+=sceneLights[i].colorIntensity.rgb *
                (sceneLights[i].colorIntensity.w * attenuation*diffuse);
    }
    return min(result*visibility,vec3(1.35));
}
#endif
