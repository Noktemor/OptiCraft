#version 450
layout(location=0) in vec2 screenUv;
layout(location=0) out vec4 color;
layout(set=0,binding=0) uniform sampler2D skyTexture[3];
layout(push_constant) uniform Bodies {
    vec4 sun;   // center xy, semi-axis xy
    vec4 moon;
    vec4 phases; // sun visibility, sun darkness, moon visibility, moon illumination [-1,1]
    vec4 extra;  // x moon darkness, y daylight flag + fractional flash mix, z night blend, w cloudiness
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

// NIGHT_SKY_STYLE_END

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

// LAYERED_CLOUDS_BEGIN
vec4 layeredClouds(sampler2D mask,vec3 ray,vec2 eyeXZ,vec3 sun,float time,float night,float cloudiness){
    if(cloudiness<=0.0 || ray.y<=.045)return vec4(0.0);
    // Layers sit on horizontal planes in world space: the lower deck has
    // stronger parallax and moves faster than the thinner upper wisps.
    vec2 eye=eyeXZ/3200.0;
    vec2 direction=ray.xz/ray.y;
    vec2 lowUv=lowCloudUv(eyeXZ,direction,time);
    vec2 highUv=direction*.214+eye*.83+vec2(time*.00034,-time*.00013)+vec2(.71,.29);
    // Repeating texture coordinates are deliberately not passed through fract.
    float density=texture(mask,lowUv).a;
    float veil=texture(mask,highUv).a;
    float storm=smoothstep(.52,.88,cloudiness);
    float body=lowCloudBody(density,cloudiness);
    float thin=smoothstep(.50,.83,veil);
    float fade=smoothstep(.045,.23,ray.y);
    float lowAlpha=body*fade*mix(.47,.83,cloudiness);
    float highAlpha=thin*fade*mix(.15,.32,cloudiness)*(1.0-.36*storm);
    float day=1.0-night;
    lowAlpha*=mix(.48,1.0,day);
    highAlpha*=mix(.36,1.0,day);

    // A short sample towards the sun lights the edges and gives the body
    // a shaded underside. Warm edges remain subtle at sunrise and sunset.
    vec2 along=sun.xz;
    float toward=texture(mask,lowUv+along*.039).a;
    float edge=smoothstep(.02,.39,density-toward);
    float lit=clamp(.52+.63*edge-.32*body,0.0,1.0);
    float golden=smoothstep(-.12,.09,sun.y)*(1.0-smoothstep(.16,.54,sun.y))*
        smoothstep(-.10,.89,dot(ray,sun));
    vec3 silver=mix(vec3(.98,.97,.98),vec3(1.,.80,.58),golden*.80);
    vec3 shadow=mix(vec3(.65,.73,.84),vec3(.32,.37,.46),storm);
    vec3 lower=mix(vec3(.12,.15,.21),mix(shadow,silver,lit*(1.0-.54*storm)),day);
    vec3 upper=mix(vec3(.14,.17,.25),mix(vec3(.81,.88,.96),silver,golden*.56),day);
    float a=lowAlpha+highAlpha*(1.0-lowAlpha);
    return vec4((lower*lowAlpha+upper*highAlpha*(1.0-lowAlpha))/max(a,1e-6),a);
}
// LAYERED_CLOUDS_END

vec3 skyDisplayToLinear(vec3 c){
    return mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),step(vec3(.04045),c));
}
vec3 skyLinearToDisplay(vec3 c){
    return mix(12.92*c,1.055*pow(max(c,vec3(0.0)),vec3(1.0/2.4))-.055,step(vec3(.0031308),c));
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

// LUNAR_AUREOLE_BEGIN
// The angular envelope stays centred on the moon at every FOV. The night
// outside its support, daylight and the unlit lunar phase are untouched.
vec4 lunarAureole(vec3 ray,vec3 moon,float phase,float visible,float night,float weather){
    float fullness=clamp(phase*.5+.5,0.0,1.0);
    float strength=smoothstep(.24,.92,night)*fullness*fullness*visible
        *(1.0-.78*smoothstep(.47,.85,weather));
    float mu=dot(ray,moon);
    if(strength<=0.0||mu<=.924||ray.y<=0.0)return vec4(0.0);
    float broad=smoothstep(.924,.993,mu);
    float tight=smoothstep(.986,.9997,mu);
    vec3 tint=mix(vec3(.37,.52,.81),vec3(.75,.85,1.0),tight);
    float alpha=strength*smoothstep(0.0,.13,ray.y)*(.245*broad*broad+.48*tight);
    return vec4(tint,alpha);
}
vec4 lunarCloudEdge(vec4 clouds,vec4 aura){
    float veil=clouds.a*(1.0-smoothstep(.24,.59,clouds.a));
    clouds.rgb=mix(clouds.rgb,aura.rgb,aura.a*veil*1.25);
    return clouds;
}
// LUNAR_AUREOLE_END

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

void main(){
    vec2 p=screenUv*2.0-1.0;
    vec4 composed=vec4(0);
    if(bodies.extra.y>0.0||bodies.extra.z>.02||bodies.extra.w>.02){
        vec3 ray=normalize(bodies.rayCenter.xyz+p.x*bodies.rayX.xyz+p.y*bodies.rayY.xyz);
        vec4 day=daylightProfile(ray,bodies.sunDirection.xyz);
        composed=vec4(skyDisplayToLinear(day.rgb),day.a);
        over(composed,cinematicSky(ray,bodies.sunDirection.xyz));
        const float t=bodies.sunDirection.w;
        const float night=bodies.extra.z;
        const float cloudiness=bodies.extra.w;
        if(night>0.0){
            float nightMask=night*smoothstep(-.16,.28,ray.y);
            over(composed,vec4(skyDisplayToLinear(styledNightSky(ray)),nightMask*.97));
        }
        vec4 aura=vec4(0.0);
        if(bodies.phases.z>0.0 && night>.24){
            // Reconstruct the moon's world-space direction from its projected
            // centre and the same ray basis. Keep push constant ABI unchanged.
            vec3 moonDir=normalize(bodies.rayCenter.xyz+
                bodies.moon.x*bodies.rayX.xyz+bodies.moon.y*bodies.rayY.xyz);
            aura=lunarAureole(ray,moonDir,bodies.phases.w,bodies.phases.z,night,cloudiness);
            over(composed,vec4(skyDisplayToLinear(aura.rgb),aura.a));
        }
        vec4 clouds=layeredClouds(skyTexture[2],ray,vec2(bodies.rayCenter.w,bodies.rayX.w),
                                   bodies.sunDirection.xyz,t,night,cloudiness);
        clouds=lunarCloudEdge(clouds,aura);
        over(composed,vec4(skyDisplayToLinear(clouds.rgb),clouds.a));
        vec3 eye=vec3(bodies.rayCenter.w,bodies.rayY.w,bodies.rayX.w);
        float shaft=distantRain(eye,ray,152.0,bodies.sunDirection.xyz,t,cloudiness);
        over(composed,vec4(skyDisplayToLinear(distantRainTint()),shaft));
        // Match OpenGL's display-space tint, then restore the normal linear output.
        float flash=fract(bodies.extra.y);
        if(flash>0.0 && composed.a>0.0){
            float weight=flash*smoothstep(-.14,.26,ray.y);
            composed.rgb=skyDisplayToLinear(mix(skyLinearToDisplay(composed.rgb),vec3(.79,.86,.98),weight));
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
