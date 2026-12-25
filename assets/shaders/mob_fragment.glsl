#version 330 core
out vec4 FragColor;

in vec2 TexCoord;
in vec3 Normal;
in vec3 FragPos;

uniform sampler2D albedo_texture;
uniform vec3 material_tint;
// День/ночь — так же, как у блоков (см. fragment.glsl), чтобы мобы не
// выбивались освещением из общей сцены.
uniform float ambient;
// Красная вспышка при получении урона (0 — нет, 1 — максимум). Ставится в Mob::render.
uniform float hurt_flash;
uniform int world_light;
uniform vec3 light_viewer;
uniform vec4 water_fog;
uniform vec4 held_light;
// OBJECT_LIGHT_BEGIN
// Shared response for moving models and item geometry, using the stored
// independent 4-bit sky and block channels. Day/night only scales sky.
vec2 objectLightChannels(float packedValue){
    float n=clamp(floor(packedValue+.5),0.0,255.0);
    return vec2(floor(n/16.0),mod(n,16.0))/15.0;
}
float objectLightResponse(float x){return x/(4.0-3.0*x);}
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
vec3 objectLightmap(vec2 level,float ambient,vec3 normal){
    float nightVision=ambient>=4.0?.72:(ambient>=2.0?.48:0.0);
    float skyIntensity=clamp(dimensionSkyAmbient(ambient)-(ambient>=4.0?4.0:(ambient>=2.0?2.0:0.0)),0.0,1.0);
    float sky=objectLightResponse(level.x)*skyIntensity;
    float block=objectLightResponse(level.y);
    vec3 rgb=vec3(.03)+sky*vec3(.94,.97,1.0)+block*localLightChroma(level.x,level.y)+dimensionBounce(ambient,sky,block);
    // Smooth normal-dependent shading for skeletal geometry; the light
    // sampled at the entity still comes from the physical voxel field.
    float face=.58+.42*max(normal.y,0.0)-.18*max(-normal.y,0.0);
    return max(clamp(rgb,0.0,1.0)*face,vec3(nightVision*(.78+.22*max(normal.y,0.0))));
}
vec3 objectHeldLight(vec3 p,vec3 normal,vec3 viewer,vec4 lamp){
    if(lamp.w<=0.0)return vec3(0.0);
    vec3 delta=viewer-p;float d=length(delta);
    if(d>=lamp.w)return vec3(0.0);
    float falloff=pow(max(0.0,1.0-d/lamp.w),1.15);
    float diffuse=.40+.60*max(dot(normal,delta/max(d,.001)),0.0);
    return lamp.rgb*falloff*diffuse*min(lamp.w/13.0,1.0);
}
// OBJECT_LIGHT_END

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

void main() {
    vec3 normal = normalize(Normal);

    // Простой направленный свет "сверху" + ambient — временная заглушка,
    // пока нет полноценного освещения мобов от солнца/факелов.
    vec3 light_dir = normalize(vec3(0.3, 1.0, 0.4));
    float diffuse = max(dot(normal, light_dir), 0.0);
    float light_intensity = clamp(0.35 + diffuse * 0.65, 0.0, 1.0) * max(dimensionSkyAmbient(ambient), 0.4);

    vec4 tex_color = texture(albedo_texture, TexCoord);
    if (tex_color.a < 0.1) discard; // альфа-каттинг для текстур с прозрачностью

    vec3 shade=vec3(light_intensity); // model preview and other unsampled draws
    if(world_light>=0){
        shade=max(objectLightmap(objectLightChannels(float(world_light)),ambient,normal),
                  objectHeldLight(FragPos,normal,light_viewer,held_light));
    }
    vec3 lit_color = tex_color.rgb * material_tint * shade;
    lit_color = mix(lit_color, vec3(1.0, 0.15, 0.15), clamp(hurt_flash, 0.0, 1.0) * 0.55);

    if(water_fog.w>0.0)lit_color=waterOptics(lit_color,water_fog.rgb,distance(FragPos,light_viewer),water_fog.w);
    FragColor = vec4(lit_color, tex_color.a);
}
