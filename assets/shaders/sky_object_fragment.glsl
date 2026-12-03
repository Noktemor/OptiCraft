#version 330 core
in vec2 vLocalPos;
in vec2 vUv;
out vec4 FragColor;

uniform int atmospherePass;
uniform int objectKind; // 0 sun, 1 moon, 2 halo
uniform mat4 inverseViewProjection;
uniform vec3 eyePosition;
uniform vec3 sunDirection;
uniform vec3 color;
uniform float alpha;
uniform float illumination;
uniform float core;
uniform float specialMode;
uniform float animationTime;
uniform float nightBlend;
uniform float cloudiness;
uniform sampler2D objectTexture;
uniform sampler2D nightSkyTexture;
uniform sampler2D cloudTexture;

const float PI = 3.14159265358979323846;
const float INV_TAU = 0.15915494309189535;
const float INV_PI = 0.3183098861837907;

float hash21(vec2 p){
    p = fract(p * vec2(123.34, 345.45));
    p += dot(p, p + 34.345);
    return fract(p.x * p.y);
}

// CINEMATIC_SKY_BEGIN
float cinematicTwilight(float elevation){
    return smoothstep(-.28,-.075,elevation)*(1.0-smoothstep(.045,.34,elevation));
}
vec3 cinematicUnit(vec3 v){return v*inversesqrt(max(dot(v,v),1e-12));}
float cinematicFan(vec2 radial){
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
    float aout=light+a*(1.0-light);
    return vec4((gradient*a*(1.0-light)+tint*light)/max(aout,1e-6),aout);
}
// CINEMATIC_SKY_END

void over(inout vec4 acc, vec4 top){
    float a = top.a + acc.a * (1.0 - top.a);
    if (a <= 0.0) return;
    acc = vec4((top.rgb * top.a + acc.rgb * acc.a * (1.0 - top.a)) / a, a);
}

vec2 skyUv(vec3 ray){
    ray = normalize(ray);
    return vec2(atan(ray.z, ray.x) * INV_TAU + 0.5,
                acos(clamp(ray.y, -1.0, 1.0)) * INV_PI);
}

void main() {
    if(atmospherePass!=0){
        vec4 q=inverseViewProjection*vec4(vLocalPos,0.0,1.0);
        vec3 ray=normalize(q.xyz-eyePosition*q.w);
        vec4 composed = cinematicSky(ray,sunDirection);

        vec2 uv = skyUv(ray);
        vec2 starUv = vec2(fract(uv.x + animationTime * 0.0006), uv.y);
        vec3 nightTex = texture(nightSkyTexture, starUv).rgb;
        float nightMask = nightBlend * smoothstep(-0.18, 0.30, ray.y);
        over(composed, vec4(nightTex, nightMask * 0.92));

        vec2 cloudUv0 = fract(uv * vec2(3.0, 1.35) + vec2(animationTime * 0.0012, animationTime * 0.00015));
        vec2 cloudUv1 = fract(uv * vec2(5.7, 2.2) + vec2(-animationTime * 0.00065, 0.17));
        float c0 = texture(cloudTexture, cloudUv0).a;
        float c1 = texture(cloudTexture, cloudUv1).a;
        float field = clamp(c0 * 0.78 + c1 * 0.46, 0.0, 1.0);
        float cover = smoothstep(0.38, 0.84, field);
        float skyBand = smoothstep(-0.08, 0.12, ray.y) * (1.0 - smoothstep(0.95, 1.0, ray.y));
        float cloudAlpha = cover * cloudiness * skyBand * mix(0.55, 0.85, cloudiness);
        vec3 cloudTint = mix(vec3(0.25, 0.29, 0.37), vec3(0.97, 0.97, 0.99), 1.0 - nightBlend);
        cloudTint = mix(cloudTint, vec3(0.62, 0.64, 0.68), cloudiness * 0.45);
        over(composed, vec4(cloudTint, cloudAlpha));

        if(composed.a <= 0.0) discard;
        FragColor = composed;
        return;
    }

    if (alpha <= 0.0) discard;

    if (objectKind == 2) {
        float d = length(vLocalPos);
        if (d >= 1.0) discard;
        float halo = (1.0 - smoothstep(0.16, 1.0, d)) * smoothstep(0.0, 0.88, d);
        FragColor = vec4(color, halo * alpha * 0.95);
        return;
    }

    vec4 texel = texture(objectTexture, vUv);
    if (texel.a <= 0.01) discard;

    vec3 rgb = texel.rgb * color;
    float outAlpha = texel.a * alpha;

    if (objectKind == 0) {
        if (specialMode > 0.5) {
            rgb = mix(vec3(0.01), vec3(0.05), texel.rgb * 0.1);
        }
    } else if (objectKind == 1) {
        if (specialMode > 0.5) {
            float d = length(vLocalPos);
            float ring = smoothstep(0.15, 0.24, d) * (1.0 - smoothstep(0.30, 0.40, d));
            rgb = texel.rgb * 0.14 + vec3(0.58, 0.70, 0.95) * ring * 0.95;
        } else {
            float terminator = -illumination * sqrt(max(0.0, 1.0 - vLocalPos.y * vLocalPos.y));
            float lit = smoothstep(terminator - 0.03, terminator + 0.03, vLocalPos.x);
            rgb *= mix(0.14, 1.0, lit);
        }
    }

    FragColor = vec4(rgb, outAlpha);
}
