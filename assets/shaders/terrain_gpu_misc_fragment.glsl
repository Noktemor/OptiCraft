#version 430 core
// Фрагментный шейдер блоков формы (u_kind 1), флоры (2) и жидкости (3) GPU-мешера. Освещение — то же,
// что в terrain_gpu_fragment.glsl / flora_fragment.glsl / liquid_fragment.glsl; меняешь одно — меняй все.
out vec4 FragColor;

in vec2 Local;
in vec2 TexCoord;
in float NormalY;
in vec3 FragPos;
in vec3 WorldNormal;
in float BlockLight;
in float SkyLight;
in float Appearance;
flat in vec4 Rect;

uniform sampler2D textureAtlas;
uniform float ambient;
uniform vec4 solarLight; // xyz центра, w интенсивность
uniform float maxLightLevel;
uniform float time;
uniform vec3 cameraPosition;
uniform vec3 fogColor;
uniform vec2 fogRange;
uniform vec3 sunDirection;
uniform int u_kind;
uniform int waterMistPass;
// Per-face atlas rectangle comes from the packed GPU quad; no global water sprite uniforms.
// The liquid kind is encoded in bit 15 of rec.y (0 = water, 1 = lava).
flat in uint LiquidIsLava;

float appearance_hash(vec3 cell_position) {
    vec3 p = fract(cell_position * vec3(0.1031, 0.11369, 0.13787));
    p += dot(p, p.yzx + 19.19);
    return fract((p.x + p.y) * p.z);
}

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

void main() {
    vec3 block_cell = floor(FragPos - WorldNormal * 0.001);
    // Crossed flora has no meaningful face normal; offset its whole plant into one voxel cell.
    if (u_kind == 2) block_cell = floor(FragPos - vec3(0.0, 0.5, 0.0));
    if (Appearance < 1.0 && appearance_hash(block_cell) > Appearance) discard;

    if(waterMistPass!=0){
        float mist=waterMorningMist(FragPos,cameraPosition,sunDirection);
        if(mist<=.001 || SkyLight<12.0)discard;
        vec3 mistColor=atmosphericFogColor(mix(fogColor,vec3(.76,.80,.81),.55),FragPos-cameraPosition,sunDirection,mist);
        FragColor=vec4(mistColor,mist*.56);
        return;
    }
    vec4 tex_color;
    float shimmer = 1.0;
    float alpha_scale = 1.0;
    if (u_kind == 1) {
        const vec2 f = clamp(fract(Local), 0.0005, 0.9995);
        tex_color = texture(textureAtlas, mix(Rect.xy, Rect.zw, f));
        // Cutout furniture does not write colour or depth inside an opening.
        if (tex_color.a < 0.1) discard;
    } else if (u_kind == 2) {
        tex_color = texture(textureAtlas, TexCoord);
        if (tex_color.a < 0.1) discard;
    } else {
        // Each liquid quad already stores its own UV rect; animate within THAT tile.
        // Using a single water tile here previously painted lava faces with water.
        const bool lava = LiquidIsLava != 0u;
        const vec2 flow = lava ? vec2(time * 0.045, time * 0.025)
                               : vec2(sin(time * 0.15) * 0.15, time * 0.35);
        const vec2 uv = clamp(fract(Local + flow), vec2(0.001), vec2(0.999));
        tex_color = texture(textureAtlas, mix(Rect.xy, Rect.zw, uv));
        // Lava is opaque and glows subtly; water remains translucent.
        shimmer = lava ? (0.97 + 0.03 * sin(FragPos.x + FragPos.z + time * 0.8))
                       : (0.985 + 0.015 * sin(FragPos.x * 1.3 + FragPos.z * 1.1 + time * 0.7));
        alpha_scale = lava ? 1.0 : 0.78;
    }

    float range=distance(FragPos,cameraPosition);
    vec3 lighting=atmosphericLight(SkyLight/15.0,BlockLight/max(maxLightLevel,1.0),ambient,WorldNormal,sunDirection,atmosphericDistance(range));
    if (solarLight.w > 0.0) {
        vec3 delta=solarLight.xyz-FragPos;
        float distanceToSun=length(delta);
        float attenuation=max(0.0,1.0-distanceToSun/38.0);
        float incidence=.58+.42*max(dot(WorldNormal,delta/max(distanceToSun,.001)),0.0);
        lighting+=vec3(1.0,.85,.48)*(solarLight.w*attenuation*attenuation*incidence);
    }
    vec3 lit_color=tex_color.rgb*shimmer*lighting;
    float fog_amount=smoothstep(fogRange.x,fogRange.y,range);
    vec3 shaded=mix(lit_color,atmosphericFogColor(fogColor,FragPos-cameraPosition,sunDirection,fog_amount),fog_amount);
    float opacity=tex_color.a*alpha_scale;
    if(u_kind==3 && LiquidIsLava==0u && NormalY>.9 && SkyLight>=12.0){
        float mist=waterMorningMist(FragPos,cameraPosition,sunDirection);
        shaded=mix(shaded,atmosphericFogColor(mix(fogColor,vec3(.76,.80,.81),.55),FragPos-cameraPosition,sunDirection,mist),mist);
        opacity=mix(opacity,1.0,mist*.70);
    }
    FragColor=vec4(shaded,opacity);
}
