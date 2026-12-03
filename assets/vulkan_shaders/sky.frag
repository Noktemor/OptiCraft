#version 450
layout(location=0) in vec2 screenUv;
layout(location=0) out vec4 color;
layout(push_constant) uniform Bodies {
    vec4 sun;   // center xy, semi-axis xy
    vec4 moon;
    vec4 phases; // sun visibility, sun darkness, moon visibility, moon illumination [-1,1]
    vec4 extra;  // x moon darkness, y twilight enabled, z night blend, w cloudiness
    vec4 rayCenter; vec4 rayX; vec4 rayY; vec4 sunDirection; // sunDirection.w = animation time
} bodies;

const float PI = 3.14159265358979323846;
const float INV_TAU = 0.15915494309189535;
const float INV_PI = 0.3183098861837907;

float hash21(vec2 p){
    p = fract(p * vec2(123.34, 345.45));
    p += dot(p, p + 34.345);
    return fract(p.x * p.y);
}
float noise(vec2 p){
    vec2 i=floor(p), f=fract(p);
    float a=hash21(i), b=hash21(i+vec2(1,0)), c=hash21(i+vec2(0,1)), d=hash21(i+vec2(1,1));
    vec2 u=f*f*(3.0-2.0*f);
    return mix(mix(a,b,u.x),mix(c,d,u.x),u.y);
}
float fbm(vec2 p){
    float v=0.0, a=0.5;
    for(int i=0;i<4;i++){ v += noise(p) * a; p = p * 2.03 + vec2(13.1, 7.7); a *= 0.5; }
    return v;
}
vec2 skyUv(vec3 ray){
    ray = normalize(ray);
    return vec2(atan(ray.z, ray.x) * INV_TAU + 0.5,
                acos(clamp(ray.y, -1.0, 1.0)) * INV_PI);
}

void over(inout vec4 acc, vec4 top){
    float a=top.a+acc.a*(1.0-top.a);
    if(a<=0.0)return;
    acc=vec4((top.rgb*top.a+acc.rgb*acc.a*(1.0-top.a))/a,a);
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
    float alpha=light+a*(1.0-light);
    return vec4((gradient*a*(1.0-light)+tint*light)/max(alpha,1e-6),alpha);
}
// CINEMATIC_SKY_END

vec4 haloSquare(vec2 pos, vec4 screen, vec3 tint, float alpha){
    if(alpha<=0.0 || min(screen.z,screen.w)<0.00001)return vec4(0);
    vec2 p=(pos-screen.xy)/screen.zw;
    float d=max(abs(p.x), abs(p.y));
    if(d>=1.0)return vec4(0);
    float ring = (1.0-smoothstep(0.18, 1.0, d)) * smoothstep(0.0, 0.82, d);
    return vec4(tint, ring * alpha * 0.9);
}

vec4 sunSquare(vec2 pos, vec4 screen, float alpha, float finalStage, float sunY){
    if(alpha<=0.0 || min(screen.z,screen.w)<0.00001)return vec4(0);
    vec2 p=(pos-screen.xy)/screen.zw;
    float d=max(abs(p.x), abs(p.y));
    if(d>=1.0)return vec4(0);
    vec2 uv=p*0.5+0.5;
    float edge=1.0-smoothstep(0.88,1.0,d);
    float lowSun=1.0-smoothstep(.02,.38,sunY);
    vec3 tint=mix(vec3(1.0,0.95,0.75),vec3(1.0,.73,.40),lowSun);
    vec3 stripe = mix(vec3(1.0), vec3(0.94,0.88,0.72), step(0.5, fract(uv.y*4.0 + uv.x*2.0)) * 0.18);
    vec3 rgb=tint*stripe;
    if(finalStage>0.5) rgb=vec3(0.02);
    return vec4(rgb, edge*alpha);
}

vec4 moonSquare(vec2 pos, vec4 screen, float alpha, float illumination, float finalStage){
    if(alpha<=0.0 || min(screen.z,screen.w)<0.00001)return vec4(0);
    vec2 p=(pos-screen.xy)/screen.zw;
    float d=max(abs(p.x), abs(p.y));
    if(d>=1.0)return vec4(0);
    vec2 uv=p*0.5+0.5;
    float edge=1.0-smoothstep(0.88,1.0,d);
    vec3 base=vec3(0.88,0.90,0.96);
    float crater1=smoothstep(0.18,0.15,length(uv-vec2(0.35,0.40)));
    float crater2=smoothstep(0.13,0.10,length(uv-vec2(0.62,0.58)));
    float crater3=smoothstep(0.08,0.06,length(uv-vec2(0.48,0.28)));
    base *= 1.0 - crater1*0.18 - crater2*0.12 - crater3*0.10;
    if(finalStage>0.5){
        float radial=length(p);
        float ring=smoothstep(0.15,0.24,radial)*(1.0-smoothstep(0.30,0.40,radial));
        base = base * 0.14 + vec3(0.58,0.70,0.95)*ring*0.95;
    } else {
        float terminator=-illumination*sqrt(max(0.0,1.0-p.y*p.y));
        float lit=smoothstep(terminator-0.03,terminator+0.03,p.x);
        base *= mix(0.14,1.0,lit);
    }
    return vec4(base, edge*alpha);
}

void main(){
    vec2 p=screenUv*2.0-1.0;
    vec4 composed=vec4(0);
    if(bodies.extra.y>0.0){
        vec3 ray=normalize(bodies.rayCenter.xyz+p.x*bodies.rayX.xyz+p.y*bodies.rayY.xyz);
        composed=cinematicSky(ray,bodies.sunDirection.xyz);
        vec2 uv=skyUv(ray);
        float t=bodies.sunDirection.w;

        vec2 starsUv=vec2(fract(uv.x + t*0.0006), uv.y);
        float starField=pow(hash21(floor(starsUv*vec2(220.0,110.0))), 42.0);
        vec3 nightColor=vec3(0.03,0.05,0.11) + vec3(0.10,0.12,0.20)*pow(max(0.0,1.0-uv.y),1.6);
        nightColor += vec3(0.7,0.8,1.0) * starField * 1.8;
        float nightMask=bodies.extra.z * smoothstep(-0.18,0.30,ray.y);
        over(composed, vec4(nightColor, nightMask * 0.92));

        vec2 cloudUv=uv*vec2(3.0,1.35)+vec2(t*0.0012, t*0.00015);
        float field = clamp(fbm(cloudUv*2.0)*0.80 + fbm(cloudUv*4.3+vec2(11.2,5.7))*0.35, 0.0, 1.0);
        float cover=smoothstep(0.48,0.70,field);
        float skyBand=smoothstep(-0.08,0.12,ray.y)*(1.0-smoothstep(0.95,1.0,ray.y));
        float cloudAlpha=cover*bodies.extra.w*skyBand*mix(0.55,0.85,bodies.extra.w);
        vec3 cloudTint=mix(vec3(0.25,0.29,0.37), vec3(0.97,0.97,0.99), 1.0-bodies.extra.z);
        cloudTint=mix(cloudTint, vec3(0.62,0.64,0.68), bodies.extra.w*0.45);
        over(composed, vec4(cloudTint, cloudAlpha));
    }
    if(bodies.phases.x>0.0){
        float finalSun = bodies.phases.y >= 0.999 ? 1.0 : 0.0;
        if(finalSun > 0.5)
            over(composed, haloSquare(p, vec4(bodies.sun.xy, bodies.sun.zw * 1.75), vec3(1.0,0.97,0.84), bodies.phases.x));
        over(composed, sunSquare(p, bodies.sun, bodies.phases.x, finalSun, bodies.sunDirection.y));
    }
    if(bodies.phases.z>0.0){
        float finalMoon = bodies.extra.x >= 0.999 ? 1.0 : 0.0;
        over(composed, moonSquare(p, bodies.moon, bodies.phases.z, bodies.phases.w, finalMoon));
    }
    if(composed.a<=0.0)discard;
    color=composed;
}
