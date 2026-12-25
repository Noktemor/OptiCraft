#version 430 core
// Фрагментный шейдер GPU-мешера. Это terrain_fragment.glsl в версии 430: вершинный выход GPU-пути
// (terrain_gpu_vertex.glsl) и CPU-путь (terrain_vertex.glsl) делят один и тот же набор varying.
// Если меняешь освещение или UV здесь, меняй и в terrain_fragment.glsl.
out vec4 FragColor;

in vec2 Local;
in float NormalY;
in vec3 WorldPos;
in vec3 WorldNormal;
in float BlockLight;
in float SkyLight;
in float Appearance;
flat in vec4 Rect;
in float AO;
// Baked = 1: SkyLight/BlockLight/AO — запечённые в квад значения (дальний LOD, откат).
// Baked = 0: свет и AO считаются на пикселе из светового объёма ручки VolumeHandle (ближние чанки).
flat in uint Baked;
flat in uint VolumeHandle;
flat in vec3 ChunkOrigin;

// Световой объём ручек (mesh_volume.comp): 34 x 34 x 34 байта на ручку подряд; 0xFF — непрозрачная клетка.
layout(std430, binding = 10) readonly buffer LightVolumes { uint volume_words[]; };

uniform sampler2D textureAtlas;
// Множитель дня/ночи (см. Day_Night_Cycle::get_ambient_intensity) — 1.0 днём, тусклее ночью.
uniform float ambient;
uniform vec4 solarLight; // xyz центра, w интенсивность
// Максимальный уровень света от блока (Config::max_light_level), для нормализации BlockLight.
uniform float maxLightLevel;
uniform vec3 cameraPosition;
uniform vec3 fogColor;
uniform vec2 fogRange;
uniform vec3 sunDirection;
uniform sampler2D cloudMask;
uniform ivec4 wetParams;
uniform ivec4 wetTops[64];
uniform vec2 cloudFrame; // x simulation seconds, y cloudiness

float appearance_hash(vec3 cell_position) {
    vec3 p = fract(cell_position * vec3(0.1031, 0.11369, 0.13787));
    p += dot(p, p.yzx + 19.19);
    return fract((p.x + p.y) * p.z);
}

// Размер объёма ручки в словах: 34 * 34 * 34 / 4. Порядок байтов — как в mesh_volume.comp.
const uint kVolumeWords = 9826u;

uint volume_byte(ivec3 c) {
    // Interpolation exactly on a chunk boundary may round the adjacent texel
    // outside the 34^3 halo. An unbounded SSBO read is undefined on real GPUs.
    c = clamp(c, ivec3(-1), ivec3(32));
    const uint idx = uint((c.y + 1) * 1156 + (c.z + 1) * 34 + (c.x + 1));
    return (volume_words[VolumeHandle * kVolumeWords + (idx >> 2u)] >> ((idx & 3u) * 8u)) & 0xFFu;
}

int volume_outside_axes(ivec3 c) {
    return int(c.x < 0 || c.x >= 32) + int(c.y < 0 || c.y >= 32) + int(c.z < 0 || c.z >= 32);
}

// Свет и AO пикселя грани с объёма ручки. Считаются четыре угла клетки грани в плоскости слоя перед ней
// (та же формула, что face_ao и face_corner_light в mesh_greedy.comp: AO по трём соседним клеткам слоя,
// свет — среднее по четырём клеткам вокруг угла без непрозрачных и кольца), затем билинейно по пикселю.
// Итог — значения на углах клетки, а не на углах объединённого квада, поэтому слитый квад даёт
// те же значения, что и мелкие квады.
struct FaceLightSample { uint opaque; uint light; };

FaceLightSample faceLightSample(ivec3 p) {
    const uint v = volume_byte(p);
    const uint solid = uint(v == 0xFFu);
    // Six bits per sum (four contributions of at most 15) and then count.
    // These disjoint fields cannot carry into one another.
    const uint l = solid == 0u && volume_outside_axes(p) < 2
        ? (v >> 4u) | ((v & 15u) << 6u) | (1u << 12u) : 0u;
    return FaceLightSample(solid,l);
}

vec3 faceLightCorner(FaceLightSample middle,FaceLightSample a,FaceLightSample b,FaceLightSample diagonal) {
    const uint both = a.opaque & b.opaque;
    const uint either = a.opaque | b.opaque;
    const uint level = both != 0u ? 0u : 3u-a.opaque-b.opaque-diagonal.opaque;
    const uint term = middle.light+a.light+b.light+(either!=0u ? 0u : diagonal.light);
    const float count = float(max(term>>12u,1u));
    return vec3(float(term&63u)/count,float((term>>6u)&63u)/count,float(level));
}

void volume_face_light(out float sky, out float blk, out float ao) {
    const vec3 lp = WorldPos - ChunkOrigin;
    const int axis = abs(WorldNormal.x) > 0.5 ? 0 : (abs(WorldNormal.y) > 0.5 ? 1 : 2);
    const int sgn = WorldNormal[axis] > 0.0 ? 1 : -1;
    // Твёрдая клетка грани и клетка перед ней (слой, из которого берётся свет и AO).
    const ivec3 cell = ivec3(floor(lp - WorldNormal * 0.001));
    ivec3 front = cell;
    front[axis] += sgn;
    const int ua = axis == 0 ? 2 : 0;
    const int va = axis == 1 ? 2 : 1;
    const float fu = clamp(lp[ua] - float(cell[ua]), 0.0, 1.0);
    const float fv = clamp(lp[va] - float(cell[va]), 0.0, 1.0);

    ivec3 u=ivec3(0),v=ivec3(0);
    u[ua]=1;v[va]=1;
    const FaceLightSample mid=faceLightSample(front);
    const FaceLightSample u0=faceLightSample(front-u);
    const FaceLightSample u1=faceLightSample(front+u);
    const FaceLightSample v0=faceLightSample(front-v);
    const FaceLightSample v1=faceLightSample(front+v);

    const vec3 c00=faceLightCorner(mid,u0,v0,faceLightSample(front-u-v));
    const vec3 c10=faceLightCorner(mid,u1,v0,faceLightSample(front+u-v));
    const vec3 c01=faceLightCorner(mid,u0,v1,faceLightSample(front-u+v));
    const vec3 c11=faceLightCorner(mid,u1,v1,faceLightSample(front+u+v));

    sky = mix(mix(c00.x,c10.x,fu),mix(c01.x,c11.x,fu),fv);
    blk = mix(mix(c00.y,c10.y,fu),mix(c01.y,c11.y,fu),fv);
    ao  = mix(mix(c00.z,c10.z,fu),mix(c01.z,c11.z,fu),fv);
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
vec3 atmosphericLight(float sky,float block,float ambient,vec3 n,vec3 sun,float soft,float solarOcclusion){
    // Visual-only floor: preserve normal daylight, torch color and actual world light.
    if(ambient<2.0)return atmosphericLightBase(sky,block,ambient,n,sun,soft,solarOcclusion);
    float strength=ambient>=4.0?.72:.48;
    float original=ambient-(ambient>=4.0?4.0:2.0);
    float hemi=mix(.78+.22*max(n.y,0.0),.90,soft*.65);
    return max(atmosphericLightBase(sky,block,original,n,sun,soft,solarOcclusion),vec3(strength*hemi));
}
// ATMOSPHERIC_LIGHT_END

// CLOUD_LOWER_FIELD_BEGIN
// Same world scale, direction and speed for the sky and terrain.
vec2 lowCloudUv(vec2 worldXZ,vec2 horizontalSlope,float time){
    return horizontalSlope*.087+worldXZ/3200.0+vec2(time*.00092,time*.00027)+vec2(.36,.51);
}
float lowCloudBody(float density,float cloudiness){
    float threshold=mix(.66,.25,cloudiness);
    return smoothstep(threshold,threshold+.20,density);
}
// CLOUD_LOWER_FIELD_END

// CLOUD_SHADOW_BEGIN
float cloudSolarOcclusion(sampler2D mask,vec2 worldXZ,vec3 sun,vec3 normal,float sky,
                         float time,float cloudiness){
    if(cloudiness<=0.0 || sun.y<=.13 || sky<=.85)return 0.0;
    float facing=max(dot(normal,sun),0.0);
    if(facing<=0.0)return 0.0;
    // The lower sky deck uses a fixed angular projection; applying the same
    // slope from each world XZ column keeps the footprint independent of the camera.
    float density=textureLod(mask,lowCloudUv(worldXZ,sun.xz/sun.y,time),0.0).a;
    float body=lowCloudBody(density,cloudiness);
    // Rain already dims the sky; leave broad shade for broken cloud cover.
    float contrast=.47*mix(.70,1.0,smoothstep(.08,.45,cloudiness))
                       *(1.0-.8*smoothstep(.50,.95,cloudiness));
    return contrast*body*smoothstep(.13,.43,sun.y)*smoothstep(.85,1.0,sky)*sqrt(facing);
}
// CLOUD_SHADOW_END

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

// WET_SURFACE_BEGIN
// A frame-proven precipitation hit, not a skylight guess. Match both the
// exact X/Z cell and the height of the exposed top; lower roofs stay dry.
vec2 wetSurface(vec3 p,vec3 normal,vec3 eye,vec3 sun){
    if(wetParams.z<=0 || normal.y<.99)return vec2(1.0,0.0);
    ivec2 cell=ivec2(floor(p.xz))-wetParams.xy;
    if(any(lessThan(cell,ivec2(0)))||any(greaterThanEqual(cell,ivec2(16))))
        return vec2(1.0,0.0);
    int index=cell.x+16*cell.y;
    int encoded=wetTops[index/4][index&3];
    if(encoded<=0 || abs(float((encoded>>8)-2048)-p.y)>.025)return vec2(1.0,0.0);
    vec2 horizontal=abs(p.xz-eye.xz);
    float edge=1.0-smoothstep(4.4,7.35,max(horizontal.x,horizontal.y));
    float w=float(wetParams.z)*(1.0/1024.0)*float(encoded&255)*(1.0/255.0)*edge;
    if(w<=0.0)return vec2(1.0,0.0);
    vec3 delta=eye-p;
    vec3 view=delta*inversesqrt(max(dot(delta,delta),1e-6));
    vec3 lightDirection=normalize(vec3(sun.x,max(sun.y,.20),sun.z));
    vec3 h=lightDirection+view;
    float facing=max(0.0,h.y*inversesqrt(max(dot(h,h),1e-6)));
    // Broad sky sheen, not an environment reflection.
    float sheen=.16*w*smoothstep(.54,.97,facing)*smoothstep(-.08,.25,sun.y);
    return vec2(1.0-.28*w,sheen);
}
// WET_SURFACE_END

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

// An opening lid draws in the object pass; the old closed cube must not
// occlude it or become a false Hi-Z blocker. Default: no active cells.
uniform int chestClipCount;
uniform ivec4 chestClip[4];

void main() {
    // Each voxel reveals as one stable unit. The face-normal offset maps all six
    // faces back to the same block cell, avoiding different dissolve patterns per face.
    const vec3 block_cell = floor(WorldPos - WorldNormal * 0.001);
    for(int i=0;i<chestClipCount;++i)
        if(all(equal(ivec3(block_cell),chestClip[i].xyz)))discard;
    if (Appearance < 1.0 && appearance_hash(block_cell) > Appearance) discard;

    // Текстура блока повторяется внутри слитого квада: fract даёт позицию внутри клетки.
    // Зажим на долю пикселя не даёт сэмплеру заходить на соседний спрайт атласа у шва клетки.
    vec2 f = clamp(fract(Local), 0.0005, 0.9995);
    vec2 uv = mix(Rect.xy, Rect.zw, f);
    vec4 tex_color = texture(textureAtlas, uv);

    // Свет (0..15) сглажен: для ближних чанков считается на пикселе из объёма, для запечённых — интерполирован
    // по квадру от углов. День/ночь влияет ТОЛЬКО на небесный свет, свет блоков в пещерах ночью не тускнеет.
    float sky_light = SkyLight;
    float block_light = BlockLight;
    float ao_level = AO;
    if (Baked == 0u) volume_face_light(sky_light, block_light, ao_level);
    float range=distance(WorldPos,cameraPosition),soft=atmosphericDistance(range);
    // Keep contact shadows readable through the lighting LOD transition.
    float ao_shade=mix(mix(.30,1.0,clamp(ao_level/3.0,0.0,1.0)),1.0,soft*.20);
    float sky=sky_light/15.0;
    float cloudShade=cloudSolarOcclusion(cloudMask,WorldPos.xz,sunDirection,WorldNormal,sky,cloudFrame.x,cloudFrame.y);
    vec3 lighting=atmosphericLight(sky,block_light/max(maxLightLevel,1.0),ambient,WorldNormal,sunDirection,soft,cloudShade);
    if (solarLight.w > 0.0) {
        vec3 delta=solarLight.xyz-WorldPos;
        float distanceToSun=length(delta);
        float attenuation=max(0.0,1.0-distanceToSun/38.0);
        float incidence=.58+.42*max(dot(WorldNormal,delta/max(distanceToSun,.001)),0.0);
        lighting+=vec3(1.0,.85,.48)*(solarLight.w*attenuation*attenuation*incidence);
    }
    vec3 lit_color=tex_color.rgb*lighting*ao_shade;
    if(fogRange.x<0.0){ FragColor=vec4(waterOptics(lit_color,fogColor,range,fogRange.y),tex_color.a);return; }
    lit_color=caveDepth(lit_color,WorldPos-cameraPosition,range,sky_light/15.0,
        block_light/max(maxLightLevel,1.0),ambient,sunDirection);
    vec2 wet=wetSurface(WorldPos,WorldNormal,cameraPosition,sunDirection);
    lit_color=mix(lit_color*wet.x,vec3(.57,.65,.72),wet.y);
    float fog_amount=smoothstep(fogRange.x,fogRange.y,range);
    vec3 fog_tint=atmosphericFogColor(fogColor,WorldPos-cameraPosition,sunDirection,fog_amount);
    float mist=lowlandDawnMist(WorldPos.y,range,sky,sunDirection);
    if(mist>0.0){
        vec3 mistTint=atmosphericFogColor(mix(fogColor,vec3(.76,.80,.81),.55),
                                          WorldPos-cameraPosition,sunDirection,mist);
        lit_color=mix(lit_color,mistTint,mist);
    }
    if(sky>.84 && range>44.0 && cloudFrame.y>.31){
        float shaft=distantRain(cameraPosition,(WorldPos-cameraPosition)/range,range,sunDirection,cloudFrame.x,cloudFrame.y);
        lit_color=mix(lit_color,distantRainTint(),shaft*smoothstep(.84,.99,sky));
    }
    FragColor = vec4(mix(lit_color,fog_tint,fog_amount),tex_color.a);
}
