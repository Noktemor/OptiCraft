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

// DAYLIGHT_PROFILE_BEGIN
// An angular gradient, not a screen overlay: match the distant scene tint
// to the same sky ray. Let the weather-adjusted clear color remain visible.
vec4 daylightProfile(vec3 ray,vec3 sun){
    if(sun.y<=.16 || dot(sun,sun)<.01)return vec4(0.0);
    float day=smoothstep(.16,.52,sun.y);
    float y=ray.y;
    float elevation=smoothstep(.02,.78,y);
    float rim=(1.0-elevation)*smoothstep(-.19,.01,y);
    float sunward=smoothstep(-.18,.88,dot(ray,sun));
    // Pale, weathered daylight: a cold slate zenith and worn linen horizon.
    // Keep the luminous sky, rather than tinting or darkening the whole frame.
    vec3 horizon=mix(vec3(.72,.78,.77),vec3(.94,.86,.69),sunward*.64);
    vec3 upper=vec3(.32,.46,.64);
    return vec4(mix(horizon,upper,elevation),day*(.62*rim+.85*elevation));
}
// DAYLIGHT_PROFILE_END
vec3 profileDisplayToLinear(vec3 c){
    return mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),step(vec3(.04045),c));
}
vec3 atmosphericFogColor(vec3 base,vec3 delta,vec3 sun,float fogAmount){
    if(fogAmount<=0.0 || dot(sun,sun)<.01)return base;
    if(sun.y>.16){
        vec4 day=daylightProfile(cinematicUnit(delta),sun);
        base=mix(base,profileDisplayToLinear(day.rgb),day.a);
    }
    vec4 scattering=cinematicSky(delta,sun);
    return mix(base,scattering.rgb,scattering.a);
}
// WATER_OPTICS_BEGIN
// Preserve the first half-block, then absorb red and scatter toward the
// medium color. Objects and terrain share the same visibility curve.
vec3 waterOptics(vec3 lit,vec3 medium,float range,float reach){
    float d=clamp((range-.55)/max(1.0,reach-.55),0.0,1.0);
    float transmittance=(1.0-d)*(1.0-d);
    vec3 spectrum=mix(vec3(.45,.82,1.0),vec3(1.0),1.0-d);
    return mix(medium,lit*spectrum,transmittance);
}
// WATER_OPTICS_END

// Minecraft lightmap response (level is normalized from the stored 0..15).
// Source: Mojang assets/minecraft/shaders/core/lightmap.fsh, get_brightness.
float voxelLightBrightness(float level){
    level=clamp(level,0.0,1.0);
    return level/(4.0-3.0*level);
}
#include "local_light_chroma.glsl"
// SUNLIT_VOXELS_BEGIN
vec3 atmosphericLightBase(float sky,float block,float ambient,vec3 n,vec3 sun,float soft,float solarOcclusion){
    float face=n.y>0.5?1.0:(n.y<-.5?.5:(abs(n.x)>.5?.6:.8));
    float skyBrightness=voxelLightBrightness(sky)*dimensionSkyAmbient(ambient);
    float blockBrightness=voxelLightBrightness(block);
    vec3 skyColor=vec3(.94,.97,1.0);
    if(dot(sun,sun)<.01)skyColor=vec3(1.0);
    else if(sun.y>-.04 && sky>.70){
        // The packed sky channel is authoritative. It gates the visual
        // sunlight; enclosed caves and emissive block lights stay unchanged.
        float openSky=smoothstep(.70,.94,sky);
        float lit=clamp(dot(n,sun),0.0,1.0);
        float warm=smoothstep(-.04,.16,sun.y)*(1.0-smoothstep(.24,.57,sun.y));
        float daylight=smoothstep(.01,.34,sun.y);
        float warmth=openSky*warm*mix(.32,1.0,lit);
        skyColor=mix(skyColor,vec3(1.20,1.04,.83),warmth);
        // Split cool ambient shadows from warm light on exposed faces.
        // Only the sky channel participates; emitters and caves stay intact.
        float fullDay=openSky*smoothstep(.22,.58,sun.y);
        vec3 shadowTint=vec3(.84,.94,1.08);
        vec3 sunTint=vec3(1.10,1.04,.88);
        skyColor=mix(skyColor,mix(shadowTint,sunTint,smoothstep(.08,.80,lit)),fullDay*.88);
        face=mix(face,face*(.94+.19*lit),openSky*daylight*.72);
    }
    vec3 color=vec3(.03)+skyColor*(skyBrightness*(1.0-solarOcclusion))+localLightChroma(sky,block)*blockBrightness;
    return clamp(color+dimensionBounce(ambient,skyBrightness,blockBrightness),0.0,1.0)*face;
}
// SUNLIT_VOXELS_END
vec3 atmosphericLight(float sky,float block,float ambient,vec3 n,vec3 sun,float soft,float solarOcclusion){
    // Visual-only floor: preserve normal daylight, torch color and actual world light.
    if(ambient<2.0)return atmosphericLightBase(sky,block,ambient,n,sun,soft,solarOcclusion);
    float strength=ambient>=4.0?.72:.48;
    float original=ambient-(ambient>=4.0?4.0:2.0);
    float hemi=mix(.78+.22*max(n.y,0.0),.90,soft*.65);
    return max(atmosphericLightBase(sky,block,original,n,sun,soft,solarOcclusion),vec3(strength*hemi));
}
vec3 atmosphericLight(float sky,float block,float ambient,vec3 n,vec3 sun,float soft){
    return atmosphericLight(sky,block,ambient,n,sun,soft,0.0);
}
// ATMOSPHERIC_LIGHT_END

// DISTANT_RAIN_BEGIN
// A soft world-space shower cell, sheared slightly with elevation. Its
// support never touches the lattice edges, so there is no tile seam.
float showerDensity(vec3 p,float seconds){
    vec2 uv=(p.xz+vec2(70.0,18.0)+seconds*vec2(.31,-.12)
             -(p.y-80.0)*vec2(.105,-.055))/156.0;
    vec2 id=floor(uv);
    vec2 offset=fract(vec2(dot(id,vec2(.75488,.56984)),dot(id,vec2(.43858,.91439))));
    vec2 center=mix(vec2(.43),vec2(.57),offset);
    vec2 q=(fract(uv)-center)/vec2(.28,.34);
    float body=1.0-smoothstep(.10,1.0,dot(q,q));
    float base=1.0-smoothstep(127.0,174.0,p.y);
    float bands=.84+.16*cos(q.x*7.0+q.y*2.1);
    return body*base*bands;
}
float distantRain(vec3 eye,vec3 ray,float reach,vec3 sun,float seconds,float cloudiness){
    // Weather only supplies permission to render this optical effect. It
    // neither creates near-player particles nor changes the world's weather.
    if(cloudiness<=.31 || reach<=44.0 || sun.y<=.02)return 0.0;
    float daylight=smoothstep(.02,.32,sun.y);
    float weather=smoothstep(.31,.70,cloudiness);
    float wet=0.0;
    // Fixed optical sample distances keep the air along a sky ray continuous
    // with the shorter ray to terrain. Each sample enters gradually.
    for(int i=0;i<4;++i){
        float d=54.0+26.0*float(i);
        float path=smoothstep(d-10.0,d+14.0,reach);
        if(path>0.0)wet+=path*showerDensity(eye+ray*d,seconds);
    }
    return weather*daylight*(1.0-exp2(-.94*wet));
}
vec3 distantRainTint(){return vec3(.54,.60,.65);}
// DISTANT_RAIN_END

// CINEMATIC_MIST_BEGIN
float mistHash(vec2 p){
    vec3 q=fract(vec3(p.xyx)*.1031);
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
float mistNoise(vec2 p){
    vec2 i=floor(p),f=fract(p); f=f*f*(3.0-2.0*f);
    return mix(mix(mistHash(i),mistHash(i+vec2(1,0)),f.x),
               mix(mistHash(i+vec2(0,1)),mistHash(i+vec2(1,1)),f.x),f.y);
}
float waterMorningMist(vec3 p,vec3 eye,vec3 sun){
    if(sun.x<=0.0 || eye.y<p.y || sun.y<=-.12 || sun.y>=.40)return 0.0;
    float morning=smoothstep(-.12,.03,sun.y)*(1.0-smoothstep(.12,.40,sun.y));
    vec2 delta=p.xz-eye.xz;
    float range=length(delta);
    if(range<=8.0)return 0.0;
    float grazing=1.0-smoothstep(.06,.65,(eye.y-p.y)/max(range,1.0));
    float density=mix(.60,1.0,mistNoise(p.xz*.035));
    float distanceFade=smoothstep(8.0,100.0,range);
    return clamp(morning*distanceFade*mix(.25,.91,grazing)*density,0.0,1.0);
}
// CINEMATIC_MIST_END

// SURFACE_RIPPLE_BEGIN
// Small coherent value noise perturbs two travelling crests. All coordinates
// are world XZ: the pattern neither follows the camera nor restarts per tile.
float waterRippleHash(ivec2 cell){
    uvec2 k=uvec2(cell);
    uint h=(k.x*1664525u+1013904223u)^(k.y*2246822519u);
    h=(h^(h>>16u))*2246822519u;
    return float((h^(h>>13u))&65535u)/65535.0;
}
vec3 waterSurfaceRipple(vec2 p,float time,float range){
    float fade=1.0-smoothstep(23.0,62.0,range);
    if(fade<=0.0)return vec3(0.0);
    vec2 q=p*.37+vec2(.19,-.13)*time;
    ivec2 i=ivec2(floor(q));vec2 f=fract(q);f=f*f*(3.0-2.0*f);
    float n=mix(mix(waterRippleHash(i),waterRippleHash(i+ivec2(1,0)),f.x),
                mix(waterRippleHash(i+ivec2(0,1)),waterRippleHash(i+ivec2(1,1)),f.x),f.y)-.5;
    const vec2 a=vec2(.87,.49),b=vec2(-.52,.85);
    vec2 phase=vec2(dot(p,a)*2.55,dot(p,b)*3.02)+vec2(-1.75,1.19)*time+n*vec2(4.25,-3.50);
    vec2 slope=cos(phase);
    vec2 warp=a*slope.x*.116+b*slope.y*.081;
    float crest=dot(sin(phase),vec2(.60,.40));
    return vec3(warp,crest)*fade;
}
// SURFACE_RIPPLE_END

// WATER_SUN_GLINT_BEGIN
// Optical ripples only. World-space phase is identical on shared edges;
// none of this changes a vertex, flow, alpha or depth write.
vec3 waterSunGlint(vec3 eyeDelta,vec3 sun,float sky,float ambient,vec2 ripples){
    float r2=dot(eyeDelta,eyeDelta);
    if(r2<.001 || r2>=4096.0 || eyeDelta.y>=0.0 || sun.y<=.025 || sky<=.55)
        return vec3(0.0);
    // Night-vision tiers share the same packed ambient values in both renderers.
    float daylight=ambient-(ambient>=4.0?4.0:(ambient>=2.0?2.0:0.0));
    float exposure=smoothstep(.14,.62,daylight)*smoothstep(.55,.93,sky);
    float distanceFade=1.0-smoothstep(1156.0,4096.0,r2);
    float sunFade=smoothstep(.025,.19,sun.y);
    if(exposure*distanceFade*sunFade<=.001)return vec3(0.0);
    vec3 view=-eyeDelta*inversesqrt(r2);
    vec3 waterNormal=normalize(vec3(ripples.x,1.0,ripples.y));
    vec3 halfDirection=normalize(view+sun);
    float h=max(dot(waterNormal,halfDirection),0.0);
    float square=h*h;
    float h4=square*square;
    float h8=h4*h4;
    float h16=h8*h8;
    float h32=h16*h16;
    // A low lobe under a smaller highlight keeps the ripple readable without
    // flattening the original pixels into a constant white stripe.
    float fresnel=1.0-clamp(view.y,0.0,1.0);
    fresnel*=fresnel;
    float light=(.045*h8+(.23+.20*fresnel)*h32)*exposure*distanceFade*sunFade;
    vec3 tint=mix(vec3(1.0,.67,.37),vec3(.84,.94,1.0),smoothstep(.16,.57,sun.y));
    return tint*light;
}
// WATER_SUN_GLINT_END

// LOWLAND_MIST_BEGIN
// Overworld sea level (World_Generator::sea_level). This is a lowland layer,
// not a blanket over the camera: raised terrain and enclosed faces stay clear.
float lowlandDawnMist(float height,float range,float sky,vec3 sun){
    const float seaLevel=63.0;
    if(range<=20.0 || height>=seaLevel+47.0 || sky<=0.88 || sun.x<=0.0 || sun.y<=0.0 || sun.y>=0.54)
        return 0.0;
    float morning=smoothstep(.00,.14,sun.y)*(1.0-smoothstep(.23,.54,sun.y));
    float heightWeight=(1.0-smoothstep(seaLevel+8.0,seaLevel+47.0,height));
    float depth=smoothstep(20.0,114.0,range);
    return .64*morning*heightWeight*depth*smoothstep(.88,.99,sky);
}
// LOWLAND_MIST_END

// CAVE_DEPTH_BEGIN
// Scatter only light that is already present: an unlit cave stays unlit.
// Sky-lit faces, night vision, and dimensions with no daylight use the old path.
vec3 caveDepth(vec3 surface,vec3 delta,float range,float sky,float block,float ambient,vec3 sun){
    if(range<=28.0 || sky>=.40 || block<=0.0 || ambient>=2.0 || dot(sun,sun)<.1)return surface;
    float depth=smoothstep(28.0,70.0,range)*(1.0-smoothstep(.07,.40,sky));
    float lowAir=1.0-smoothstep(-1.2,4.0,delta.y);
    float energy=smoothstep(.03,.52,block);
    float luma=dot(surface,vec3(.2126,.7152,.0722));
    vec3 scattered=luma*vec3(.53,.94,1.47)
        +vec3(.022,.036,.056)*energy*smoothstep(.015,.10,luma);
    return mix(surface,scattered,depth*(.76+.23*lowAir));
}
// CAVE_DEPTH_END


#ifdef SCENE_LIGHT_SET
struct SceneLight {vec4 centerRadius;vec4 colorIntensity;};
layout(std430,set=SCENE_LIGHT_SET,binding=0) readonly buffer SceneLights {
    uvec4 sceneCount;
    SceneLight sceneLights[16];
    float sceneCloudiness;
    float sceneFarWaterRange; // existing std430 padding, zero when no far surface
    ivec4 wetParams;
    ivec4 wetTops[64];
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
