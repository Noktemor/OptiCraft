#version 450
layout(location=0) in vec2 vUV;
layout(location=0) out vec4 FragColor;
layout(set=0,binding=0) uniform sampler2D scene;
layout(push_constant) uniform Post {float grain;float time;int useFxaa;int srgb;} post;
vec2 pixel(){return 1./vec2(textureSize(scene,0));}
vec3 display_rgb(vec3 c) {
    return mix(c*12.92,1.055*pow(max(c,vec3(0.)),vec3(1./2.4))-.055,step(vec3(.0031308),c));
}
vec3 linear_rgb(vec3 c) {
    return mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),step(vec3(.04045),c));
}
vec3 sampleScene(vec2 uv){
    // Keep OpenGL's display-space FXAA thresholds and amplitude on an sRGB swapchain.
    vec3 c=texture(scene,uv).rgb;
    return post.srgb!=0?display_rgb(c):c;
}

const vec3 kLuma = vec3(0.299, 0.587, 0.114);

float luma(vec3 c) {
    return dot(c, kLuma);
}

// Упрощённая FXAA: сглаживает только там, где яркость соседей резко меняется. Прямые участки
// и текстуры без контраста остаются нетронутыми, поэтому мелкие детали блоков не размываются.
vec3 apply_fxaa(vec2 uv) {
    vec3 rgbM = sampleScene( uv).rgb;
    float lumaM = luma(rgbM);
    float lumaNW = luma(sampleScene( uv + vec2(-1.0, -1.0) * pixel()).rgb);
    float lumaNE = luma(sampleScene( uv + vec2( 1.0, -1.0) * pixel()).rgb);
    float lumaSW = luma(sampleScene( uv + vec2(-1.0,  1.0) * pixel()).rgb);
    float lumaSE = luma(sampleScene( uv + vec2( 1.0,  1.0) * pixel()).rgb);

    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
    float lumaRange = lumaMax - lumaMin;
    if (lumaRange < max(0.0312, lumaMax * 0.125)) return rgbM;

    // Направление границы: перпендикулярно градиенту яркости.
    vec2 dir;
    dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
    dir.y =  ((lumaNW + lumaSW) - (lumaNE + lumaSE));
    float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * (0.25 * 0.125), 1.0 / 128.0);
    float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
    dir = clamp(dir * rcpDirMin, vec2(-8.0), vec2(8.0)) * pixel();

    vec3 rgbA = 0.5 * (sampleScene( uv + dir * (1.0 / 3.0 - 0.5)).rgb +
                       sampleScene( uv + dir * (2.0 / 3.0 - 0.5)).rgb);
    vec3 rgbB = rgbA * 0.5 + 0.25 * (sampleScene( uv + dir * -0.5).rgb +
                                     sampleScene( uv + dir * 0.5).rgb);
    float lumaB = luma(rgbB);
    // Если двухшаговая выборка вышла за диапазон соседей, берём более мягкий вариант.
    return (lumaB < lumaMin || lumaB > lumaMax) ? rgbA : rgbB;
}

float hash12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

void main() {
    vec3 col = (post.useFxaa == 1) ? apply_fxaa(vUV) : sampleScene( vUV).rgb;
    if (post.grain > 0.0) {
        // Новый рисунок зерна каждый кадр; смещение по времени не даёт узору "застыть".
        float n = hash12(gl_FragCoord.xy + vec2(fract(post.time * 13.7) * 977.0, fract(post.time * 5.3) * 613.0)) - 0.5;
        col += n * post.grain;
    }
    col=clamp(col,0.,1.);
    FragColor=vec4(post.srgb!=0?linear_rgb(col):col,1.);
}
