#ifndef OPTICRAFT_LOCAL_LIGHT_CHROMA_GLSL
#define OPTICRAFT_LOCAL_LIGHT_CHROMA_GLSL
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
#endif
