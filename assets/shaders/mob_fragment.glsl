#version 330 core
out vec4 FragColor;

in vec2 TexCoord;
in vec3 Normal;
in vec3 FragPos;

uniform sampler2D albedo_texture;
// День/ночь — так же, как у блоков (см. fragment.glsl), чтобы мобы не
// выбивались освещением из общей сцены.
uniform float ambient;
// Красная вспышка при получении урона (0 — нет, 1 — максимум). Ставится в Mob::render.
uniform float hurt_flash;
uniform int world_light;
uniform vec3 light_viewer;
uniform vec4 held_light;
// OBJECT_LIGHT_BEGIN
// Shared response for moving models and item geometry, using the stored
// independent 4-bit sky and block channels. Day/night only scales sky.
vec2 objectLightChannels(float packedValue){
    float n=clamp(floor(packedValue+.5),0.0,255.0);
    return vec2(floor(n/16.0),mod(n,16.0))/15.0;
}
float objectLightResponse(float x){return x/(4.0-3.0*x);}
vec3 objectLightmap(vec2 level,float ambient,vec3 normal){
    float nightVision=ambient>=4.0?.72:(ambient>=2.0?.48:0.0);
    float skyIntensity=clamp(ambient-(ambient>=4.0?4.0:(ambient>=2.0?2.0:0.0)),0.0,1.0);
    float sky=objectLightResponse(level.x)*skyIntensity;
    float block=objectLightResponse(level.y);
    vec3 rgb=vec3(.03)+sky*vec3(.94,.97,1.0)+block*vec3(1.0,.85,.65);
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

void main() {
    vec3 normal = normalize(Normal);

    // Простой направленный свет "сверху" + ambient — временная заглушка,
    // пока нет полноценного освещения мобов от солнца/факелов.
    vec3 light_dir = normalize(vec3(0.3, 1.0, 0.4));
    float diffuse = max(dot(normal, light_dir), 0.0);
    float light_intensity = clamp(0.35 + diffuse * 0.65, 0.0, 1.0) * max(ambient, 0.4);

    vec4 tex_color = texture(albedo_texture, TexCoord);
    if (tex_color.a < 0.1) discard; // альфа-каттинг для текстур с прозрачностью

    vec3 shade=vec3(light_intensity); // model preview and other unsampled draws
    if(world_light>=0){
        shade=max(objectLightmap(objectLightChannels(float(world_light)),ambient,normal),
                  objectHeldLight(FragPos,normal,light_viewer,held_light));
    }
    vec3 lit_color = tex_color.rgb * shade;
    lit_color = mix(lit_color, vec3(1.0, 0.15, 0.15), clamp(hurt_flash, 0.0, 1.0) * 0.55);

    FragColor = vec4(lit_color, tex_color.a);
}
