// Same voxel-coherent dissolve as OpenGL. A covered face writes real depth;
// a hidden face is discarded before the Hi-Z input can claim coverage.
float chunkAppearance(uint startBits,uvec4 sceneHeader){
    float duration=uintBitsToFloat(sceneHeader.w);
    if(startBits<=1u || duration<=0.0)return 1.0;
    float age=uintBitsToFloat(sceneHeader.y)-(uintBitsToFloat(startBits)-1.0);
    return smoothstep(0.0,duration,max(age,0.0));
}
float chunkAppearanceHash(vec3 cell){
    vec3 p=fract(cell*vec3(.1031,.11369,.13787));
    p+=dot(p,p.yzx+19.19);
    return fract((p.x+p.y)*p.z);
}
