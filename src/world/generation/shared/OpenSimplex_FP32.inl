// Shared CPU/GLSL kernel. Regenerate shader copies with tools/sync_worldgen_kernel.py.
float open_simplex3(vec3 p) WG_CONST {
#ifdef __cplusplus
    if(ridge_noise_){
        const auto seed=uint32_t(permutation[0])|(uint32_t(permutation[1])<<11u);
        return oc::noise::RidgeNoise{seed^0x1d116e29u}.noise3(p.x,p.y,p.z);
    }
#endif
    precise float xz = p.x + p.z;
    precise float s2 = xz * -0.211324865405187f;
    precise float yy = p.y * 0.577350269189626f;
    precise vec3 r = vec3(p.x + s2 - yy,
                     xz * 0.577350269189626f + yy,
                     p.z + s2 - yy);
    ivec3 base = ivec3(floor(r));
    precise vec3 relative = r - vec3(base);
    precise vec3 octant_position = relative + vec3(0.5f);
    ivec3 oct = ivec3(octant_position);
    int node_index = starts[oct.x | (oct.y << 1) | (oct.z << 2)];
    precise float value = 0.0f;
    // Defensive limit protects against corrupt GPU tables without a driver hang.
    for (int n = 0; n < 24 && node_index >= 0; ++n) {
        LatticeNode node = nodes[node_index];
        precise vec3 d = relative + vec3(node.delta);
        precise float attn = 0.75f - d.x*d.x - d.y*d.y - d.z*d.z;
        if (attn < 0.0f) {
            node_index = node.next.x;
        } else {
            ivec3 pos = (base + ivec3(node.offsets)) & 2047;
            // permGrad3[] is already permuted by perm[], so there is no third lookup.
            int gindex = permutation[permutation[pos.x] ^ pos.y] ^ pos.z;
            vec3 grad = vec3(gradients[gindex]);
            precise float extrapolation = grad.x*d.x + grad.y*d.y + grad.z*d.z;
            attn *= attn;
            value += attn * attn * extrapolation;
            node_index = node.next.y;
        }
    }
    return value;
}

float normalized_noise(vec3 p) WG_CONST {
    precise float normalized = open_simplex3(p) * 0.5f + 0.5f;
    return clamp(normalized, 0.0f, 1.0f);
}

// V4 material contract: integer depth, binary32 coordinates and thresholds.
float vein(int x, int y, int z, float frequency, float ox, float oy, float oz) WG_CONST {
    precise vec3 p = vec3(float(x)*frequency+ox, float(y)*frequency+oy, float(z)*frequency+oz);
    return normalized_noise(p);
}
uint sharedMaterial(int x,int y,int z,int depth,uint biome, WG_IDS) WG_CONST {
    float ore=vein(x,y,z,0.11f,0.0f,0.0f,0.0f);
    if(depth>=250)return ore>0.84f?ids[2]:(ore>0.76f?ids[3]:ids[1]);
    if(depth>=90 && ore>0.915f)return ids[3];
    if(depth>=90 && ore>0.86f)return ids[4];
    if(vein(x,y,z,0.13f,31.7f,-4.2f,9.9f)>0.86f)return ids[5];
    if(depth>=90){
        if(vein(x,y,z,0.13f,43.1f,-12.3f,7.4f)>0.88f)return ids[6];
        if(vein(x,y,z,0.13f,-17.3f,12.6f,5.1f)>0.80f)return ids[7];
        return ore>0.74f?ids[8]:ids[0];
    }
    if(vein(x,y,z,0.13f,-17.3f,12.6f,5.1f)>0.80f)return ids[7];
    if(vein(x,y,z,0.13f,43.1f,-12.3f,7.4f)>0.92f)return ids[6];
    return ore>0.82f?ids[8]:((ore>0.70f && biome==4u)?ids[9]:ids[0]);
}
