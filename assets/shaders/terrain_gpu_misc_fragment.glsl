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
uniform vec2 cloudFrame; // simulation seconds, cloudiness
uniform int u_kind;
uniform int waterMistPass;
// Per-face atlas rectangle comes from the packed GPU quad; no global water sprite uniforms.
// The liquid kind is encoded in bit 15 of rec.y (0 = water, 1 = lava).
flat in uint LiquidIsLava;
flat in uint LiquidFalls;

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
vec3 atmosphericFogColor(vec3 base,vec3 delta,vec3 sun,float fogAmount){
    if(fogAmount<=0.0 || dot(sun,sun)<.01)return base;
    if(sun.y>.16){
        vec4 day=daylightProfile(cinematicUnit(delta),sun);
        base=mix(base,day.rgb,day.a);
    }
    vec4 scattering=cinematicSky(delta,sun);
    return mix(base,scattering.rgb,scattering.a);
}
// Minecraft lightmap response (level is normalized from the stored 0..15).
// Source: Mojang assets/minecraft/shaders/core/lightmap.fsh, get_brightness.
float voxelLightBrightness(float level){
    level=clamp(level,0.0,1.0);
    return level/(4.0-3.0*level);
}
// LOCAL_LIGHT_CHROMA_BEGIN
// A bounded exposure lift for the already-lit pool, not a world exposure
// change. Near-zero blocklight, daylight and the gameplay light stay intact.
vec3 localLightChroma(float skylight,float blocklight){
    const vec3 regular=vec3(1.0,.85,.65);
    float shade=1.0-smoothstep(.12,.70,skylight);
    float core=smoothstep(.25,.86,blocklight);
    const vec3 fringe=vec3(.74,.87,1.02);
    const vec3 nearSource=vec3(1.19,.85,.50);
    // Lift the middle and bright parts of the torch pool. Ease back at
    // saturated light levels to leave a soft shoulder around the source.
    float pool=smoothstep(.30,.81,blocklight);
    float shoulder=1.0-.27*smoothstep(.85,1.0,blocklight);
    float lift=1.0+1.26*pool*shoulder;
    vec3 graded=mix(fringe,nearSource,core)*lift;
    // Roll off all channels together. Clipping red first would turn the
    // strongest part of the amber light into a yellow-green patch.
    float b=clamp(blocklight,0.0,1.0);
    float luminance=b/(4.0-3.0*b);
    float peak=luminance*max(graded.r,max(graded.g,graded.b));
    graded*=min(1.0,.94/max(peak,1e-4));
    return mix(regular,graded,shade);
}
// LOCAL_LIGHT_CHROMA_END

// DIMENSION_BOUNCE_BEGIN
// Encoded render ambient only: -(2 + sky scale) for Nether and
// -(4 + sky scale) for Rift. Non-negative values retain the old response.
float dimensionSkyAmbient(float ambientCode){
    return ambientCode<0.0?-ambientCode-(ambientCode<=-4.0?4.0:2.0):ambientCode;
}
vec3 dimensionBounce(float ambientCode,float skyResponse,float blockResponse){
    if(ambientCode>=0.0)return vec3(0.0);
    // Leave bright pools and emitters alone; keep the regular face shading.
    vec3 tint=ambientCode<=-4.0?vec3(.145,.150,.170):vec3(.132,.119,.111);
    return tint*clamp(1.0-2.5*max(skyResponse,blockResponse),0.0,1.0);
}
// DIMENSION_BOUNCE_END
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
vec3 atmosphericLight(float sky,float block,float ambient,vec3 n,vec3 sun,float soft){
    // Visual-only floor: preserve normal daylight, torch color and actual world light.
    if(ambient<2.0)return atmosphericLightBase(sky,block,ambient,n,sun,soft,0.0);
    float strength=ambient>=4.0?.72:.48;
    float original=ambient-(ambient>=4.0?4.0:2.0);
    float hemi=mix(.78+.22*max(n.y,0.0),.90,soft*.65);
    return max(atmosphericLightBase(sky,block,original,n,sun,soft,0.0),vec3(strength*hemi));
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

// FALLING_WATER_BEGIN
// World-anchored lanes and stepped V keep the pixel pattern connected
// across faces. Advancing time moves each bright strand DOWN the shaft.
float fallingWaterStrand(vec3 p,vec3 n,float time,float range){
    float u=abs(n.x)>.5?p.z:p.x;
    float lane=floor(u*8.0);
    float shift=fract(sin(lane*47.17+floor(dot(p.xz,abs(n.xz))+.02)*13.7)*4731.8);
    float height=floor(p.y*16.0)/16.0;
    float wave=fract(height*.46+time*1.34+shift);
    float fine=fract(height*.87+time*2.54+shift*.51);
    float body=smoothstep(.51,.73,wave)*(1.0-smoothstep(.85,.99,wave));
    float lace=smoothstep(.77,.93,fine)*.30;
    return clamp(body*(.42+.58*shift)+lace,0.0,1.0)*(1.0-smoothstep(21.0,45.0,range));
}
// FALLING_WATER_END

void main() {
    vec3 block_cell = floor(FragPos - WorldNormal * 0.001);
    // Crossed flora has no meaningful face normal; offset its whole plant into one voxel cell.
    if (u_kind == 2) block_cell = floor(FragPos - vec3(0.0, 0.5, 0.0));
    if (Appearance < 1.0 && appearance_hash(block_cell) > Appearance) discard;

    if(waterMistPass!=0){
        float mist=waterMorningMist(FragPos,cameraPosition,sunDirection);
        if(fogRange.x<0.0 || mist<=.001 || SkyLight<12.0)discard;
        vec3 mistColor=atmosphericFogColor(mix(fogColor,vec3(.76,.80,.81),.55),FragPos-cameraPosition,sunDirection,mist);
        FragColor=vec4(mistColor,mist*.56);
        return;
    }
    const float range=distance(FragPos,cameraPosition);
    vec4 tex_color;
    float shimmer = 1.0;
    vec3 surfaceNoise=vec3(0.0);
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
        const bool falling = !lava && LiquidFalls!=0u;
        const bool surface=!lava && NormalY>.9;
        if(surface)surfaceNoise=waterSurfaceRipple(FragPos.xz,time,range);
        const vec2 flow = surface ? surfaceNoise.xy*.90 : falling ? vec2(0.0,time*1.20) : lava ? vec2(time * 0.045, time * 0.025)
                               : vec2(sin(time * 0.15) * 0.15, time * 0.35);
        const vec2 uv = clamp(fract(Local + flow), vec2(0.001), vec2(0.999));
        vec2 tile=Rect.zw-Rect.xy;
        tex_color=(falling||surface)?textureGrad(textureAtlas,Rect.xy+uv*tile,dFdx(Local)*tile,dFdy(Local)*tile):
                          texture(textureAtlas,mix(Rect.xy,Rect.zw,uv));
        if(falling){
            float strand=fallingWaterStrand(FragPos,WorldNormal,time,range);
            tex_color.rgb=mix(tex_color.rgb,vec3(.56,.79,.91),strand*.66);
        }
        // Lava is opaque and glows subtly; water remains translucent.
        shimmer = lava ? (0.97 + 0.03 * sin(FragPos.x + FragPos.z + time * 0.8))
                       : surface ? (1.0+.155*surfaceNoise.z)
                                 : (0.985 + 0.015 * sin(FragPos.x * 1.3 + FragPos.z * 1.1 + time * 0.7));
        alpha_scale = lava ? 1.0 : 0.78;
    }

    vec3 lighting=atmosphericLight(SkyLight/15.0,BlockLight/max(maxLightLevel,1.0),ambient,WorldNormal,sunDirection,atmosphericDistance(range));
    if (solarLight.w > 0.0) {
        vec3 delta=solarLight.xyz-FragPos;
        float distanceToSun=length(delta);
        float attenuation=max(0.0,1.0-distanceToSun/38.0);
        float incidence=.58+.42*max(dot(WorldNormal,delta/max(distanceToSun,.001)),0.0);
        lighting+=vec3(1.0,.85,.48)*(solarLight.w*attenuation*attenuation*incidence);
    }
    vec3 lit_color=tex_color.rgb*shimmer*lighting;
    if(fogRange.x>=0.0 && u_kind==3 && LiquidIsLava==0u && NormalY>.9){
        lit_color+=waterSunGlint(FragPos-cameraPosition,sunDirection,SkyLight/15.0,ambient,surfaceNoise.xy);
    }
    if(fogRange.x<0.0){ FragColor=vec4(waterOptics(lit_color,fogColor,range,fogRange.y),tex_color.a*alpha_scale);return; }
    if(u_kind!=3)lit_color=caveDepth(lit_color,FragPos-cameraPosition,range,SkyLight/15.0,
        BlockLight/max(maxLightLevel,1.0),ambient,sunDirection);
    float fog_amount=smoothstep(fogRange.x,fogRange.y,range);
    // Liquid optics and the existing water-surface mist stay on their old path.
    if(u_kind!=3){
        float mist=lowlandDawnMist(FragPos.y,range,SkyLight/15.0,sunDirection);
        if(mist>0.0){
            vec3 mistTint=atmosphericFogColor(mix(fogColor,vec3(.76,.80,.81),.55),
                                              FragPos-cameraPosition,sunDirection,mist);
            lit_color=mix(lit_color,mistTint,mist);
        }
    }
    vec3 shaded=mix(lit_color,atmosphericFogColor(fogColor,FragPos-cameraPosition,sunDirection,fog_amount),fog_amount);
    float opacity=tex_color.a*alpha_scale;
    if(u_kind==3 && LiquidIsLava==0u && NormalY>.9 && SkyLight>=12.0){
        float mist=waterMorningMist(FragPos,cameraPosition,sunDirection);
        shaded=mix(shaded,atmosphericFogColor(mix(fogColor,vec3(.76,.80,.81),.55),FragPos-cameraPosition,sunDirection,mist),mist);
        opacity=mix(opacity,1.0,mist*.70);
    }
    if(u_kind!=3 && SkyLight>12.6 && range>44.0 && cloudFrame.y>.31){
        float shaft=distantRain(cameraPosition,(FragPos-cameraPosition)/range,range,sunDirection,cloudFrame.x,cloudFrame.y);
        shaded=mix(shaded,distantRainTint(),shaft*smoothstep(.84,.99,SkyLight/15.0)*(1.0-fog_amount));
    }
    FragColor=vec4(shaded,opacity);
}
