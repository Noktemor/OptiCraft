#version 330 core
uniform vec3 material_tint;
// Выпавшие предметы: тот же атлас и то же освещение, что у блоков (см. fragment.glsl),
// плюс отсечение прозрачных пикселей — плоские спрайты (мясо, уголь) не имеют сплошного фона.
out vec4 FragColor;

in vec2 TexCoord;
in vec3 Normal;
in vec3 FragPos;
in float BlockLight;

uniform sampler2D textureAtlas;
uniform usampler2D wallMaps;
uniform float ambient;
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

// CAVE_DUST_BEGIN
vec4 caveDust(vec2 uv,vec2 exposure){
    vec2 offset=uv*2.0-1.0;
    float kernel=1.0-smoothstep(.02,1.0,dot(offset,offset));
    vec3 color=mix(vec3(.52,.44,.36),vec3(.87,.76,.60),exposure.x);
    return vec4(color,exposure.y*kernel);
}
// CAVE_DUST_END

// SHORE_FIREFLIES_BEGIN
vec4 shoreFirefly(vec2 uv,vec2 pulse){
    vec2 offset=uv*2.0-1.0;
    float r=dot(offset,offset);
    float pin=1.0-smoothstep(.015,.24,r);
    float halo=(1.0-smoothstep(.04,.93,r))*.23;
    vec3 color=mix(vec3(1.0,.66,.24),vec3(1.0,.95,.59),pin*pulse.x);
    return vec4(color,pulse.y*(pin*.77+halo));
}
// SHORE_FIREFLIES_END

// CAVE_DRIPS_BEGIN
vec4 caveDrip(vec2 uv,vec2 illumination){
    float x=abs(uv.x*2.0-1.0);
    float y=clamp(uv.y,0.0,1.0);
    float head=1.0-smoothstep(.04,1.0,dot(vec2(x,(y-.22)*3.8),vec2(x,(y-.22)*3.8)));
    float tail=(1.0-smoothstep(.17,.67,x))*
        smoothstep(.18,.32,y)*(1.0-smoothstep(.45,1.0,y))*.39;
    vec3 color=mix(vec3(.37,.37,.34),vec3(.83,.81,.70),illumination.x);
    return vec4(color,illumination.y*max(head,tail));
}
// CAVE_DRIPS_END

// CROWN_FLECKS_BEGIN
vec4 crownFleck(vec2 uv,vec2 tint){
    vec2 p=uv*2.0-1.0;
    float w=.67*(1.0-abs(p.y))*(1.0+.28*p.y);
    float bend=.12*(1.0-p.y*p.y);
    float x=abs(p.x-bend);
    float leaf=(1.0-smoothstep(w-.09,w+.07,x))*
               (1.0-smoothstep(.86,1.0,abs(p.y)));
    float vein=(1.0-smoothstep(.02,.10,x))*.16;
    vec3 color=mix(vec3(.31,.39,.13),vec3(.56,.59,.25),tint.x);
    color*=.91+.18*smoothstep(-.8,.55,p.x)-vein;
    return vec4(color,leaf*tint.y);
}
// CROWN_FLECKS_END




// Wall_Map_Visual: one full quad, with slot in the high item tag and
// ordinary local light in its low byte. Chart cells are nearest texels.
void main() {
    int wallTag=int(floor(BlockLight+.5))-4096;
    bool chart=wallTag>=0 && wallTag<65536;
    if(!chart && BlockLight>269.5 && BlockLight<270.5){
        FragColor=crownFleck(TexCoord,Normal.xy);return;
    }
    if(!chart && BlockLight>267.5 && BlockLight<268.5){
        FragColor=caveDrip(TexCoord,Normal.xy);return;
    }
    if(!chart && BlockLight>265.5 && BlockLight<266.5){
        FragColor=shoreFirefly(TexCoord,Normal.xy);return;
    }
    if(!chart && BlockLight>263.5 && BlockLight<264.5){
        FragColor=caveDust(TexCoord,Normal.xy);return;
    }
    if(!chart && BlockLight>261.5 && BlockLight<262.5){
        FragColor=vec4(.94,.96,1.0,TexCoord.x);return;
    }
    if(!chart && BlockLight>257.0){
        float t=clamp(TexCoord.y,0.0,1.0);
        bool impact=BlockLight>260.5;
        float taper=smoothstep(0.0,.12,t)*(1.0-smoothstep(.38,1.0,t));
        FragColor=vec4(impact?vec3(.81,.88,.94):vec3(.68,.77,.87),TexCoord.x*(impact?1.0:taper));return;
    }
    if(BlockLight<0.0){
        float power=clamp(-BlockLight/15.0,0.0,1.0);
        vec3 copper=mix(vec3(.25,.105,.035),vec3(1.0,.68,.24),power);
        if(water_fog.w>0.0)copper=waterOptics(copper,water_fog.rgb,distance(FragPos,light_viewer),water_fog.w);
        FragColor=vec4(copper,1.0);return;
    }
    vec4 tex_color;
    if(chart){
        int slot=wallTag/256;
        ivec2 at=ivec2(clamp(floor(TexCoord*48.0),vec2(0),vec2(47)));
        uint rgb=texelFetch(wallMaps,ivec2(slot%16,slot/16)*48+at,0).r;
        tex_color=vec4(vec3(float((rgb>>16u)&255u),float((rgb>>8u)&255u),float(rgb&255u))/255.0,1.0);
    }else tex_color=texture(textureAtlas,TexCoord);
    tex_color.rgb*=material_tint;
    if (tex_color.a < 0.1) discard;
    // Light >255 is reserved for emissive dynamic sprites, not voxel light.
    if (!chart && BlockLight > 255.5) {
        if(water_fog.w>0.0)tex_color.rgb=waterOptics(tex_color.rgb,water_fog.rgb,distance(FragPos,light_viewer),water_fog.w);
        FragColor=tex_color; return;
    }

    vec3 normal=normalize(Normal);
    float mapLight=chart?float(wallTag%256):BlockLight;
    vec3 shaded=max(objectLightmap(objectLightChannels(mapLight),ambient,normal),
                    objectHeldLight(FragPos,normal,light_viewer,held_light));
    vec3 lit=tex_color.rgb*shaded;
    if(water_fog.w>0.0)lit=waterOptics(lit,water_fog.rgb,distance(FragPos,light_viewer),water_fog.w);
    FragColor = vec4(lit,tex_color.a);
}
