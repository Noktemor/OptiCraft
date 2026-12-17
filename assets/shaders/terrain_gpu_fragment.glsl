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

    uint samples[9];int outside[9];
    for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x){
        ivec3 q=front;q[ua]+=x;q[va]+=y;int k=(y+1)*3+x+1;
        samples[k]=volume_byte(q);outside[k]=volume_outside_axes(q);
    }
    float c_sky[4];
    float c_blk[4];
    float c_ao[4];
    for (int cv = 0; cv < 2; ++cv) {
        for (int cu = 0; cu < 2; ++cu) {
            const int du = cu == 1 ? 1 : -1;
            const int dv = cv == 1 ? 1 : -1;
            const int a=4+du,b=4+3*dv,c=a+b-4;
            const uint b1=samples[a],b2=samples[b],b3=samples[c];
            const bool s1 = b1 == 0xFFu;
            const bool s2 = b2 == 0xFFu;
            const bool s3 = b3 == 0xFFu;
            const int level = (s1 && s2) ? 0 : 3 - (int(s1) + int(s2) + int(s3));

            // Свет: четыре клетки вокруг угла. Клетки за двумя границами чанка и непрозрачные не учитываются.
            const int indices[4]=int[4](4,a,b,c);
            int sky_sum = 0;
            int blk_sum = 0;
            int count = 0;
            for (int i = 0; i < 4; ++i) {
                int k=indices[i];uint value=samples[k];
                if (outside[k] >= 2 || value == 0xFFu || (i==3 && (s1 || s2))) continue;
                sky_sum += int(value >> 4u);
                blk_sum += int(value & 15u);
                ++count;
            }
            count = max(count, 1);
            const int ci = cu + 2 * cv;
            c_sky[ci] = float(sky_sum) / float(count);
            c_blk[ci] = float(blk_sum) / float(count);
            c_ao[ci] = float(level);
        }
    }
    sky = mix(mix(c_sky[0], c_sky[1], fu), mix(c_sky[2], c_sky[3], fu), fv);
    blk = mix(mix(c_blk[0], c_blk[1], fu), mix(c_blk[2], c_blk[3], fu), fv);
    ao = mix(mix(c_ao[0], c_ao[1], fu), mix(c_ao[2], c_ao[3], fu), fv);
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

void main() {
    // Each voxel reveals as one stable unit. The face-normal offset maps all six
    // faces back to the same block cell, avoiding different dissolve patterns per face.
    const vec3 block_cell = floor(WorldPos - WorldNormal * 0.001);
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
    vec3 lighting=atmosphericLight(sky_light/15.0,block_light/max(maxLightLevel,1.0),ambient,WorldNormal,sunDirection,soft);
    if (solarLight.w > 0.0) {
        vec3 delta=solarLight.xyz-WorldPos;
        float distanceToSun=length(delta);
        float attenuation=max(0.0,1.0-distanceToSun/38.0);
        float incidence=.58+.42*max(dot(WorldNormal,delta/max(distanceToSun,.001)),0.0);
        lighting+=vec3(1.0,.85,.48)*(solarLight.w*attenuation*attenuation*incidence);
    }
    vec3 lit_color=tex_color.rgb*lighting*ao_shade;
    float fog_amount=smoothstep(fogRange.x,fogRange.y,range);
    vec3 fog_tint=atmosphericFogColor(fogColor,WorldPos-cameraPosition,sunDirection,fog_amount);
    FragColor = vec4(mix(lit_color, fog_tint, fog_amount), tex_color.a);
}
