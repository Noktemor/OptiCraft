// Stage 151 - lighting common: block-light provides occlusion; a tiny per-frame
// scene-light list adds colored, camera-local direct light without remeshing.
// No shadow rays/GI. Frame descriptors use std430: 16-byte header + 16*32 B.
vec3 dynamicLightAtRange(vec3 p,vec3 n,vec3 eye,vec4 light,float d){
    if(light.w<=0.0)return vec3(0.0);
    vec3 delta=eye-p;
    if(d>=light.w)return vec3(0.0);
    float attenuation=pow(max(0.0,1.0-d/light.w),1.15);
    float diffuse=0.40+0.60*max(dot(n,delta/max(d,0.001)),0.0);
    return light.rgb*attenuation*diffuse*min(light.w/13.0,1.0);
}
vec3 dynamicLight(vec3 p,vec3 n,vec3 eye,vec4 light){
    if(light.w<=0.0)return vec3(0.0);
    return dynamicLightAtRange(p,n,eye,light,distance(p,eye));
}
// Restrained daylight, more readable colored block light. The minimum is lower
// than Stage 150 (0.32), but this is not pitch-black Minecraft lighting.
vec3 worldLightResponse(float sky,float block,float skyAmbient,float direct){
    float day=max(0.09,sky*skyAmbient*direct*0.91);
    float emitted=pow(block,1.06)*1.22;
    return max(vec3(day),vec3(1.0,0.83,0.64)*emitted);
}
// ATMOSPHERIC_LIGHT_BEGIN
// Visual response only: no changes to authoritative voxel light.
float atmosphericDistance(float range){return smoothstep(24.0,112.0,range);}
// CINEMATIC_SKY_BEGIN
// World-space angular scattering: no screen-space stripes, noise or shadow sampling.
float cinematicTwilight(float elevation){
    return smoothstep(-.28,-.075,elevation)*(1.0-smoothstep(.045,.34,elevation));
}
vec3 cinematicUnit(vec3 v){return v*inversesqrt(max(dot(v,v),1e-12));}
float cinematicFan(vec2 radial){
    // Three unequal, broad wedges in the tangent plane around the actual sun.
    // Fixed world orientation, no periodic azimuth mask or random pixel hash.
    float a=smoothstep(.87,.995,dot(radial,vec2(-.80,.60)));
    float b=smoothstep(.92,.998,dot(radial,vec2(.18,.9836666)));
    float c=smoothstep(.83,.99,dot(radial,vec2(.93675,.35)));
    return max(.72*a,max(.92*b,.53*c));
}
vec4 cinematicSky(vec3 ray,vec3 sun){
    if(dot(sun,sun)<.01)return vec4(0.0);
    float strength=cinematicTwilight(sun.y);
    if(strength<=0.0)return vec4(0.0);
    ray=cinematicUnit(ray);
    float mu=clamp(dot(ray,sun),-1.0,1.0);
    float horizon=1.0-smoothstep(.015,.72,abs(ray.y));
    float toward=smoothstep(-.28,.98,mu);
    float dawn=smoothstep(-.2,.2,sun.x);
    vec3 violet=mix(vec3(.30,.24,.48),vec3(.38,.43,.64),dawn);
    vec3 rose=mix(vec3(.83,.31,.37),vec3(.92,.53,.61),dawn);
    vec3 gold=mix(vec3(1.0,.48,.16),vec3(1.0,.71,.43),dawn);
    vec3 gradient=mix(violet,rose,horizon);
    gradient=mix(gradient,gold,toward*horizon*horizon);
    float a=strength*(.28+.53*horizon);
    // Broad aureole, then a tighter cream-colored glow near the disk.
    float broad=smoothstep(.45,.999,mu);
    float glow=strength*(.29*broad*broad+.40*smoothstep(.975,.9999,mu));
    float fans=0.0;
    if(mu>.48 && mu<.9998){
        vec3 right=cinematicUnit(cross(vec3(0,1,0),sun));
        vec3 up=cross(sun,right);
        vec2 p=vec2(dot(ray,right),dot(ray,up));
        vec2 radial=p*inversesqrt(max(dot(p,p),1e-12));
        float envelope=smoothstep(.48,.84,mu)*(1.0-smoothstep(.982,.9998,mu));
        fans=strength*cinematicFan(radial)*envelope*.14;
    }
    float light=clamp(glow+fans,0.0,.85);
    vec3 tint=mix(gold,vec3(1.0,.92,.73),smoothstep(.80,1.0,mu));
    float alpha=light+a*(1.0-light);
    return vec4((gradient*a*(1.0-light)+tint*light)/max(alpha,1e-6),alpha);
}
// CINEMATIC_SKY_END
vec3 atmosphericFogColor(vec3 base,vec3 delta,vec3 sun,float fogAmount){
    // No angular evaluation for unfogged fragments, daytime, night or non-solar dimensions.
    if(fogAmount<=0.0 || dot(sun,sun)<.01 || cinematicTwilight(sun.y)<=0.0)return base;
    vec4 scattering=cinematicSky(delta,sun);
    return mix(base,scattering.rgb,scattering.a);
}
// Minecraft lightmap response (level is normalized from the stored 0..15).
// Source: Mojang assets/minecraft/shaders/core/lightmap.fsh, get_brightness.
float voxelLightBrightness(float level){
    level=clamp(level,0.0,1.0);
    return level/(4.0-3.0*level);
}
vec3 atmosphericLightBase(float sky,float block,float ambient,vec3 n,vec3 sun,float soft){
    // Vanilla-style face shading, independent of sun direction and camera range.
    float face=n.y>0.5?1.0:(n.y<-.5?.5:(abs(n.x)>.5?.6:.8));
    float skyBrightness=voxelLightBrightness(sky)*ambient;
    float blockBrightness=voxelLightBrightness(block);
    // Skylight and emitted light are separate additive lightmap channels.
    // No directional sunlight term: indirect sky levels already encode cover.
    vec3 skyColor=vec3(.94,.97,1.0);
    if(dot(sun,sun)<.01)skyColor=vec3(1.0);
    vec3 color=vec3(.03)+skyColor*skyBrightness+vec3(1.0,.85,.65)*blockBrightness;
    return clamp(color,0.0,1.0)*face;
}
vec3 atmosphericLight(float sky,float block,float ambient,vec3 n,vec3 sun,float soft){
    // Visual-only floor: preserve normal daylight, torch color and actual world light.
    if(ambient<2.0)return atmosphericLightBase(sky,block,ambient,n,sun,soft);
    float strength=ambient>=4.0?.72:.48;
    float original=ambient-(ambient>=4.0?4.0:2.0);
    float hemi=mix(.78+.22*max(n.y,0.0),.90,soft*.65);
    return max(atmosphericLightBase(sky,block,original,n,sun,soft),vec3(strength*hemi));
}
// ATMOSPHERIC_LIGHT_END

#ifdef SCENE_LIGHT_SET
struct SceneLight {vec4 centerRadius;vec4 colorIntensity;};
layout(std430,set=SCENE_LIGHT_SET,binding=0) readonly buffer SceneLights {
    uvec4 sceneCount;
    SceneLight sceneLights[16];
};
vec3 sceneSolarLighting(vec3 p,vec3 n) {
    if(sceneCount.x==0u||sceneLights[0].colorIntensity.w>=0.0)return vec3(0.0);
    SceneLight source=sceneLights[0];
    vec3 delta=source.centerRadius.xyz-p;
    float distanceToSun=length(delta);
    float attenuation=max(0.0,1.0-distanceToSun/source.centerRadius.w);
    float incidence=.58+.42*max(dot(n,delta/max(distanceToSun,.001)),0.0);
    return source.colorIntensity.rgb*(-source.colorIntensity.w*attenuation*attenuation*incidence);
}
vec3 scenePointLightingAtRange(vec3 p,vec3 n,float bakedBlockLight,float rangeSquared){
    // Sources are selected within 40 blocks of the camera; max radius is 15.
    if(rangeSquared>3025.0 || bakedBlockLight<=0.0 || sceneCount.x==0u)return vec3(0.0);
    // The propagated voxel light is the visibility mask. A torch behind an
    // opaque wall cannot directly illuminate a cell with zero block-light.
    float visibility=smoothstep(0.0,0.20,bakedBlockLight);
    if(visibility<=0.0)return vec3(0.0);
    vec3 result=vec3(0.0);
    for(uint i=sceneLights[0].colorIntensity.w<0.0?1u:0u;i<min(sceneCount.x,16u);++i){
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
vec3 scenePointLighting(vec3 p,vec3 n,float bakedBlockLight,vec3 eye){
    vec3 d=p-eye;
    return scenePointLightingAtRange(p,n,bakedBlockLight,dot(d,d));
}
#endif
