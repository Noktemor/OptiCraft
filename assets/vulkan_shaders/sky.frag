#version 450
layout(location=0) in vec2 screenUv;
layout(location=0) out vec4 color;
layout(set=0,binding=0) uniform sampler2D skyTexture[3];
layout(push_constant) uniform Bodies {
    vec4 sun;   // center xy, semi-axis xy
    vec4 moon;
    vec4 phases; // sun visibility, sun darkness, moon visibility, moon illumination [-1,1]
    vec4 extra;  // x moon darkness, y twilight enabled, z night blend, w cloudiness
    vec4 rayCenter; vec4 rayX; vec4 rayY; vec4 sunDirection; // sunDirection.w = animation time
} bodies;

// NIGHT_SKY_STYLE_BEGIN
// Shared GLSL: sparse angular stars, smooth night colors, and horizontal clouds.
uint skyStarHash(uint value){
    value^=value>>16u;value*=0x7feb352du;value^=value>>15u;
    value*=0x846ca68bu;return value^(value>>16u);
}
float skyStarBrightness(vec3 ray){
    vec3 a=abs(ray);
    vec2 faceUV;
    uint face;
    // Project into the nearest cube face (avoids the azimuth singularity at zenith).
    if(a.x>=a.y&&a.x>=a.z){faceUV=ray.yz/a.x;face=ray.x<0.?1u:0u;}
    else if(a.y>=a.z){faceUV=ray.xz/a.y;face=ray.y<0.?3u:2u;}
    else{faceUV=ray.xy/a.z;face=ray.z<0.?5u:4u;}
    vec2 grid=(faceUV*.5+.5)*96.;
    vec2 lattice=floor(grid);
    uvec2 cell=uvec2(clamp(lattice,vec2(0.),vec2(95.)));
    uint h=skyStarHash(cell.x*0x9e3779b9u^cell.y*0x85ebca6bu^face*0xa53c7d19u);
    // Derivatives are evaluated before the stochastic membership branch.
    float aa=clamp(max(fwidth(grid.x),fwidth(grid.y))*.48,.012,.13);
    if(h%1000u>=18u)return 0.;
    vec2 center=vec2(float((h>>10u)&255u),float((h>>18u)&255u))*(.48/255.)+.26;
    vec2 delta=abs(grid-lattice-center);
    float radius=.053+.039*float((h>>26u)&63u)/63.;
    float spot=1.-smoothstep(max(0.,radius-aa),radius+aa,max(delta.x,delta.y));
    return spot*(.55+.40*float((h>>2u)&255u)/255.);
}
vec3 styledNightSky(vec3 ray){
    float h=smoothstep(-.02,.86,ray.y);
    vec3 dark=mix(vec3(.080,.113,.205),vec3(.023,.035,.073),h);
    float stars=skyStarBrightness(ray)*smoothstep(.02,.28,ray.y);
    return mix(dark,vec3(.86,.89,.95),stars);
}
vec2 horizontalCloudUv(vec3 ray,vec2 eyeXZ){
    // A planar layer above the ground. Clamp the projection near the
    // horizon; the cloud opacity fades out there before the clamp.
    return ray.xz*(.155/max(ray.y,.13))+eyeXZ*(1./2700.);
}
// NIGHT_SKY_STYLE_END

vec3 skyDisplayToLinear(vec3 c){
    return mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),step(vec3(.04045),c));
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
    float d=length(p);
    if(d>=1.0)return vec4(0);
    float ring=(1.0-smoothstep(.16,1.0,d))*smoothstep(0.0,.88,d);
    return vec4(tint,ring*alpha*.95);
}

vec4 sunSquare(vec2 pos, vec4 screen, float alpha, float finalStage, float sunY){
    if(alpha<=0.0 || min(screen.z,screen.w)<0.00001)return vec4(0);
    vec2 p=(pos-screen.xy)/screen.zw;
    float d=max(abs(p.x), abs(p.y));
    if(d>=1.0)return vec4(0);
    vec4 texel=texture(skyTexture[0],p*.5+.5);
    if(texel.a<=.01)return vec4(0);
    float lowSun=1.0-smoothstep(.02,.38,sunY);
    vec3 tint=mix(vec3(1.0,.95,.75),vec3(1.0,.73,.40),lowSun);
    vec3 rgb=texel.rgb*tint;
    if(finalStage>.5)rgb=mix(vec3(.01),vec3(.05),texel.rgb*.1);
    return vec4(rgb,texel.a*alpha);
}

vec4 moonSquare(vec2 pos, vec4 screen, float alpha, float illumination, float finalStage){
    if(alpha<=0.0 || min(screen.z,screen.w)<0.00001)return vec4(0);
    vec2 p=(pos-screen.xy)/screen.zw;
    float d=max(abs(p.x), abs(p.y));
    if(d>=1.0)return vec4(0);
    vec4 texel=texture(skyTexture[1],p*.5+.5);
    if(texel.a<=.01)return vec4(0);
    vec3 base=texel.rgb;
    if(finalStage>0.5){
        float radial=length(p);
        float ring=smoothstep(0.15,0.24,radial)*(1.0-smoothstep(0.30,0.40,radial));
        base = base * 0.14 + vec3(0.58,0.70,0.95)*ring*0.95;
    } else {
        float terminator=-illumination*sqrt(max(0.0,1.0-p.y*p.y));
        float lit=smoothstep(terminator-0.03,terminator+0.03,p.x);
        base *= mix(0.14,1.0,lit);
    }
    return vec4(base,texel.a*alpha);
}

void main(){
    vec2 p=screenUv*2.0-1.0;
    vec4 composed=vec4(0);
    if(bodies.extra.y>0.0||bodies.extra.z>.02||bodies.extra.w>.02){
        vec3 ray=normalize(bodies.rayCenter.xyz+p.x*bodies.rayX.xyz+p.y*bodies.rayY.xyz);
        composed=cinematicSky(ray,bodies.sunDirection.xyz);
        const float t=bodies.sunDirection.w;
        const float night=bodies.extra.z;
        const float cloudiness=bodies.extra.w;
        if(night>0.0){
            float nightMask=night*smoothstep(-.16,.28,ray.y);
            over(composed,vec4(skyDisplayToLinear(styledNightSky(ray)),nightMask*.97));
        }
        if(cloudiness>0.0){
            vec2 uv=horizontalCloudUv(ray,vec2(bodies.rayCenter.w,bodies.rayX.w));
            vec2 cloudUv0=fract(uv+vec2(t*.0012,t*.00015));
            vec2 cloudUv1=fract(uv*1.84+vec2(-t*.00065,.17));
            float c0=texture(skyTexture[2],cloudUv0).a;
            float c1=texture(skyTexture[2],cloudUv1).a;
            float field=clamp(c0*.78+c1*.46,0.0,1.0);
            float cover=smoothstep(.38,.84,field);
            float cloudAlpha=cover*cloudiness*smoothstep(.03,.21,ray.y)*mix(.55,.85,cloudiness);
            cloudAlpha*=mix(.32,1.0,1.0-night);
            vec3 tint=mix(vec3(.14,.18,.26),vec3(.97,.97,.99),1.0-night);
            tint=mix(tint,vec3(.62,.64,.68),cloudiness*.32*(1.0-night));
            over(composed,vec4(skyDisplayToLinear(tint),cloudAlpha));
        }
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
