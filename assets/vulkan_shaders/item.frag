#version 450
#extension GL_GOOGLE_include_directive : require
#define SCENE_LIGHT_SET 1
#include "dynamic_light.glsl"
#include "object_light.glsl"
layout(set=0,binding=0) uniform sampler2D atlas;
layout(set=2,binding=0,std430) readonly buffer WallMaps { uint wallPixels[]; };
layout(location=0) in vec2 texCoord;
layout(location=1) in vec3 n;
layout(location=2) in float light;
layout(location=3) in vec3 worldPos;
layout(location=4) flat in uint itemPigment;
layout(location=0) out vec4 color;
layout(push_constant) uniform View {mat4 vp; vec4 eyeAmbient; vec4 fogColorStart; vec4 fogEnd; vec4 heldLight;} camera;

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




// Same Wall_Map_Visual tag and cell orientation as the OpenGL item pass.
void main(){
    bool farVoxel=camera.heldLight.w<-2.0&&camera.heldLight.x<0.0;
    bool naturalFar=farVoxel&&camera.heldLight.y<0.0;
    // 256 is unspecified water depth, 321..326 are analytic sea-bottom
    // depth bands, only in the distant natural terrain pass.
    bool farDepth=naturalFar&&light>320.5&&light<326.5;
    bool farWater=naturalFar&&(abs(light-256.0)<.25||farDepth);
    // 331..409 encode four terrain-bank directions and size 1..16.
    // These are dry-top visual tags, not gameplay light channels.
    bool farShelter=naturalFar&&light>330.5&&light<409.5;
    vec2 farTile=vec2(0),farDx=vec2(0),farDy=vec2(0);
    if(naturalFar){
        vec3 a=abs(n);
        vec2 plane=a.y>0.5?worldPos.xz:(a.x>0.5?vec2(worldPos.z,-worldPos.y):vec2(worldPos.x,-worldPos.y));
        farTile=farWater?plane:plane/max(length(n),1.0);
        // Evaluate gradients before the per-column visibility mask diverges.
        farDx=dFdx(farTile);farDy=dFdy(farTile);
    }
    // The disconnected distant visual terrain is clipped outside the
    // authoritative streaming window. Other item passes never use this tag.
    if(camera.heldLight.w<-2.0){
        if(wallPixels.length()>=4&&(wallPixels[0]==0x4f434648u||wallPixels[0]==0x4f434653u||
                                    wallPixels[0]==0x4f434645u||wallPixels[0]==0x4f434654u||
                                    wallPixels[0]==0x4f434655u||wallPixels[0]==0x4f434656u)){
            bool sectionMode=wallPixels[0]==0x4f434653u||wallPixels[0]==0x4f434654u||wallPixels[0]==0x4f434656u;
            bool cutMode=wallPixels[0]==0x4f434655u||wallPixels[0]==0x4f434656u;
            bool emptyMode=wallPixels[0]==0x4f434645u||wallPixels[0]==0x4f434654u;
            ivec2 origin=ivec2(int(wallPixels[1]),int(wallPixels[2]));
            int side=int(wallPixels[3]);
            vec3 maskPos=worldPos;
            if(farVoxel)maskPos-=normalize(n)*.015625;
            if(emptyMode&&farVoxel&&side>0&&maskPos.y>=192.0){
                uint cells=uint(side)*uint(side);
                uint start=(sectionMode?5u:4u)+((cells+31u)>>5u)+(sectionMode?cells*2u:0u);
                ivec3 key=ivec3(floor(maskPos/32.0));
                uint h=uint(key.x)*0x9e3779b9u^uint(key.y)*0x85ebca6bu^uint(key.z)*0xc2b2ae35u;
                h^=h>>16;h*=0x7feb352du;h^=h>>15;
                uint slot=h&63u;
                for(uint probe=0u;probe<64u;probe++,slot=(slot+1u)&63u){
                    uint at=start+slot*4u;
                    if(at+3u>=uint(wallPixels.length())||wallPixels[at+3u]==0u)break;
                    if(wallPixels[at]==uint(key.x)&&wallPixels[at+1u]==uint(key.y)&&wallPixels[at+2u]==uint(key.z))discard;
                }
            }
            if(cutMode&&farVoxel&&side>0){
                uint cells=uint(side)*uint(side);
                uint base=(sectionMode?5u:4u)+((cells+31u)>>5u)+(sectionMode?cells*2u:0u);
                ivec3 key=ivec3(floor(maskPos/32.0));
                if(base+1u<uint(wallPixels.length())&&key.y>=int(wallPixels[base])&&key.y<=int(wallPixels[base+1u])){
                    uint start=base+2u;
                    uint h=uint(key.x)*0x9e3779b9u^uint(key.y)*0x85ebca6bu^uint(key.z)*0xc2b2ae35u;
                    h^=h>>16;h*=0x7feb352du;h^=h>>15;
                    uint slot=h&63u;
                    for(uint probe=0u;probe<64u;probe++,slot=(slot+1u)&63u){
                        uint pos=start+slot*4u;
                        if(pos+3u>=uint(wallPixels.length()))break;
                        uint tag=wallPixels[pos+3u];
                        if(tag==0u)break;
                        if(wallPixels[pos]==uint(key.x)&&wallPixels[pos+1u]==uint(key.y)&&wallPixels[pos+2u]==uint(key.z)){
                            if(tag==1u)discard;
                            ivec3 v=ivec3(floor(maskPos))-key*32;
                            if(all(greaterThanEqual(v,ivec3(0)))&&all(lessThan(v,ivec3(32)))){
                                uint k=uint(v.z*32+v.x);
                                uint at=start+256u+(tag-2u)*256u+(k>>2u);
                                if(at<uint(wallPixels.length())&&uint(v.y)>=((wallPixels[at]>>((k&3u)*8u))&255u))discard;
                            }
                            break;
                        }
                    }
                }
            }
            ivec2 local=ivec2(floor(maskPos.xz/32.0))-origin;
            if(side>0&&all(greaterThanEqual(local,ivec2(0)))&&all(lessThan(local,ivec2(side)))){
                uint k=uint(local.y*side+local.x),word=(sectionMode?5u:4u)+(k>>5u);
                if(word>=uint(wallPixels.length())||(wallPixels[word]&(1u<<(k&31u)))==0u)discard;
                if(sectionMode&&wallPixels.length()>=5){
                    int y=int(floor(maskPos.y/32.0))-int(wallPixels[4]);
                    if(y>=0&&y<64){
                        uint at=5u+((uint(side*side)+31u)>>5u)+2u*k+(uint(y)>>5u);
                        if(at<uint(wallPixels.length())&&(wallPixels[at]&(1u<<(uint(y)&31u)))!=0u)discard;
                    }
                }
            }
        }else if(max(abs(worldPos.x-camera.eyeAmbient.x),abs(worldPos.z-camera.eyeAmbient.z))< -camera.heldLight.w)discard;
    }
    int wallTag=int(floor(light+.5))-4096;
    bool chart=wallTag>=0 && wallTag<65536;
    if(!chart && light>269.5 && light<270.5){
        vec4 mote=crownFleck(vec2(texCoord.x,1.0-texCoord.y),n.xy);
        color=vec4(profileDisplayToLinear(mote.rgb),mote.a);return;
    }
    if(!chart && light>267.5 && light<268.5){
        vec4 drop=caveDrip(vec2(texCoord.x,1.0-texCoord.y),n.xy);
        color=vec4(profileDisplayToLinear(drop.rgb),drop.a);return;
    }
    if(!chart && light>265.5 && light<266.5){
        vec4 firefly=shoreFirefly(texCoord,n.xy);
        color=vec4(profileDisplayToLinear(firefly.rgb),firefly.a);return;
    }
    if(!chart && light>263.5 && light<264.5){
        vec4 dust=caveDust(texCoord,n.xy);
        color=vec4(profileDisplayToLinear(dust.rgb),dust.a);return;
    }
    if(!chart && !farWater && !farShelter && light>261.5 && light<262.5){
        color=vec4(profileDisplayToLinear(vec3(.94,.96,1.0)),texCoord.x);return;
    }
    if(!chart && !farWater && !farShelter && light>257.0){
        float t=clamp(1.0-texCoord.y,0.0,1.0);
        bool impact=light>260.5;
        float taper=smoothstep(0.0,.12,t)*(1.0-smoothstep(.38,1.0,t));
        color=vec4(impact?vec3(.621,.748,.869):vec3(.420,.554,.730),texCoord.x*(impact?1.0:taper));return;
    }
    if(light<0.0){
        float power=clamp(-light/15.0,0.0,1.0);
        vec3 copper=mix(vec3(.25,.105,.035),vec3(1.0,.68,.24),power);
        vec3 delta=worldPos-camera.eyeAmbient.xyz;
        if(camera.fogColorStart.w<0.0){color=vec4(waterOptics(copper,camera.fogColorStart.rgb,length(delta),camera.fogEnd.x),1.0);return;}
        float fogAmount=smoothstep(camera.fogColorStart.w,camera.fogEnd.x,length(delta));
        color=vec4(mix(copper,atmosphericFogColor(camera.fogColorStart.rgb,delta,camera.fogEnd.yzw,fogAmount),fogAmount),1.0);return;
    }
    vec4 c;
    vec3 waterRipple=vec3(0.0);
    if(chart){
        // item.vert flips V for the PNG atlas; the map buffer is row-major.
        ivec2 at=ivec2(clamp(floor(vec2(texCoord.x,1.0-texCoord.y)*48.0),vec2(0),vec2(47)));
        int index=(wallTag/256)*2304+at.y*48+at.x;
        uint rgb=index<wallPixels.length()?wallPixels[index]:0xc5a16au;
        c=vec4(profileDisplayToLinear(vec3(float((rgb>>16u)&255u),float((rgb>>8u)&255u),float(rgb&255u))/255.0),1.0);
    }else if(farVoxel){
        // For distant voxel terraces UV is the sprite center, not a stretched
        // image. Repeat the atlas sprite in globally aligned world space.
        vec2 dims=vec2(textureSize(atlas,0));
        vec2 base=floor(texCoord*dims/16.0)*16.0;
        vec3 a=abs(n);
        vec2 plane=a.y>0.5?worldPos.xz:(a.x>0.5?vec2(worldPos.z,-worldPos.y):vec2(worldPos.x,-worldPos.y));
        if(naturalFar){
            const float distanceToEye=length(worldPos-camera.eyeAmbient.xyz);
            const float coarseTexel=distanceToEye>=320.0?4.0:(distanceToEye>=128.0?2.0:1.0);
            if(farWater)waterRipple=waterSurfaceRipple(worldPos.xz,uintBitsToFloat(sceneCount.y),distanceToEye);
            vec2 pixel=clamp(base+fract(farTile+waterRipple.xy*.90)*16.0,base+vec2(.5*coarseTexel),base+vec2(16.0-.5*coarseTexel));
            c=textureGrad(atlas,pixel/dims,farDx*16.0*coarseTexel/dims,farDy*16.0*coarseTexel/dims);
        }else{
            vec2 pixel=base+vec2(.5)+floor(fract(plane/max(length(n),1.0))*16.0);
            c=textureLod(atlas,pixel/dims,0.0);
        }
    }else c=texture(atlas,texCoord);
    if(itemPigment!=0u)c.rgb*= (vec3(16.0)+vec3(float((itemPigment>>16u)&255u),float((itemPigment>>8u)&255u),float(itemPigment&255u)))/271.0;
    if(c.a<0.1)discard;
    float mapLight=chart?float(wallTag%256):((farWater||farShelter)?240.0:light);
    vec2 channels=objectLightChannels(mapLight);
    vec3 normal=normalize(n),delta=worldPos-camera.eyeAmbient.xyz;
    float range2=dot(delta,delta),range=sqrt(range2);
    vec3 brightness=naturalFar?atmosphericLight(channels.x,channels.y,camera.eyeAmbient.w,normal,
        camera.fogEnd.yzw,atmosphericDistance(range)):objectLightmap(channels,camera.eyeAmbient.w,normal);
    vec3 directLight=scenePointLightingAtRange(worldPos,normal,channels.y,range2);
    // Light >255 is reserved for emissive dynamic sprites, not voxel light.
    vec3 lit=!chart && !farWater && !farShelter && light>255.5?c.rgb:c.rgb*max(min(brightness+.40*directLight,vec3(1.55)),dynamicLightAtRange(worldPos,normal,camera.eyeAmbient.xyz,camera.heldLight,range));
    if(naturalFar)lit+=c.rgb*sceneSolarLighting(worldPos,normal);
    // Fade the read-only approximate sky obstruction into the distant
    // view, without darkening exact meshes, liquids or authored silhouettes.
    if(farShelter){
        uint code=uint(light+.5)-330u,edges=code&15u;
        float width=exp2(float(code>>4u));
        vec2 uv=fract(worldPos.xz/width);
        float shade=0.0;
        if((edges&1u)!=0u)shade=max(shade,1.0-smoothstep(.025,.48,uv.x));
        if((edges&2u)!=0u)shade=max(shade,1.0-smoothstep(.025,.48,1.0-uv.x));
        if((edges&4u)!=0u)shade=max(shade,1.0-smoothstep(.025,.48,uv.y));
        if((edges&8u)!=0u)shade=max(shade,1.0-smoothstep(.025,.48,1.0-uv.y));
        lit*=1.0-.30*shade*smoothstep(80.0,224.0,range);
    }
    if(farWater){
        // Close-to-player overlap remains the exact water appearance.
        // Deeper sea absorbs the green/red part of reflected light; shallow
        // banks retain a gentler turquoise tint. Existing ripple/glint stays.
        if(farDepth&&camera.fogColorStart.w>=0.0){
            float depth=clamp((light-321.0)/5.0,0.0,1.0);
            float strength=smoothstep(96.0,384.0,range);
            vec3 tint=mix(vec3(.96,1.23,1.06),vec3(.64,.77,.93),depth);
            lit=mix(lit,lit*tint+vec3(.008,.022,.008)*(1.0-depth),strength);
            // Approximate the missing shallow seabed in the opaque far pass.
            // Use the existing analytical depth tag; unknown water, deep
            // water and underwater views retain the original treatment.
            if(camera.heldLight.z<0.0 && depth<.51){
                float approximateDepth=depth<.1?1.0:depth<.3?3.5:7.5;
                float incidence=max(.22,abs(delta.y)/max(range,.001));
                float transmission=.32*exp2(-.22*approximateDepth/incidence);
                // Fade the bottom contribution beyond the near streaming
                // square, rather than painting broad shallow patches all the
                // way out into the coarse overview.
                float edge=max(64.0,-camera.heldLight.w);
                float planarRange=max(abs(delta.x),abs(delta.z));
                transmission*=1.0-smoothstep(edge+16.0,edge+144.0,planarRange);
                float grain=mix(.90,1.06,mistNoise(worldPos.xz*.18));
                vec3 bed=profileDisplayToLinear(vec3(.73,.70,.53))*grain*
                    vec3(.68,.86,1.10)*brightness;
                lit=mix(lit,bed,transmission);
            }
        }
        lit*=1.0+.155*waterRipple.z;
        if(camera.fogColorStart.w>=0.0)
            lit+=waterSunGlint(delta,camera.fogEnd.yzw,channels.x,camera.eyeAmbient.w,waterRipple.xy);
    }
    if(camera.fogColorStart.w<0.0){color=vec4(waterOptics(lit,camera.fogColorStart.rgb,range,camera.fogEnd.x),c.a);return;}
    float fogAmount=smoothstep(camera.fogColorStart.w,camera.fogEnd.x,range);
    if(naturalFar){
        // Extend haze only past the ordinary near-streaming range.
        float start=max(384.0,-camera.heldLight.w);
        float haze=.48*smoothstep(start,start+3500.0,range);
        fogAmount=1.0-(1.0-fogAmount)*(1.0-haze);
        // The same lowland layer must cover both exact and approximate
        // terrain where they overlap, or the transition exposes a hard fog boundary.
        float mist=mix(1.0,.5,smoothstep(1024.0,3500.0,range))*
            lowlandDawnMist(worldPos.y,range,channels.x,camera.fogEnd.yzw);
        if(!farWater&&mist>0.0)lit=mix(lit,atmosphericFogColor(mix(camera.fogColorStart.rgb,vec3(.76,.80,.81),.55),
            delta,camera.fogEnd.yzw,mist),mist);
    }
    vec3 fogTint=atmosphericFogColor(camera.fogColorStart.rgb,worldPos-camera.eyeAmbient.xyz,camera.fogEnd.yzw,fogAmount);
    vec3 shaded=mix(lit,fogTint,fogAmount);
    if(farWater){
        float mist=waterMorningMist(worldPos,camera.eyeAmbient.xyz,camera.fogEnd.yzw);
        shaded=mix(shaded,atmosphericFogColor(mix(camera.fogColorStart.rgb,vec3(.76,.80,.81),.55),
            delta,camera.fogEnd.yzw,mist),mist);
    }
    color=vec4(shaded,c.a);
}
