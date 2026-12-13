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
