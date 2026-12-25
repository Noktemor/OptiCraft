#version 430 core
// Вершинный шейдер GPU-мешера для блоков формы, флоры и жидкости (записи из mesh_misc.comp).
// Раскладка записи и порядок граней описаны в mesh_misc.comp. Вызов — как у terrain_gpu_vertex.glsl:
// first = номер первого квада потока * 6, baseInstance = ручка*4 + секция (атрибут aSection).
//
// Геометрия и UV повторяют бывшие CPU-эмиттеры (emit_shape_box / add_flora_block_data /
// add_liquid_face_data), включая покачивание верха флоры и волну поверхности воды.
layout(location = 0) in uint aSection;
layout(std430, binding = 2) readonly buffer Quads { uvec4 quads[]; };
layout(std430, binding = 8) readonly buffer Rects { vec4 rects[]; };
layout(std430, binding = 9) readonly buffer Origins { vec4 origins[]; };

// Готовая projection * view (model здесь всегда единичная): одно умножение на вершину вместо трёх.
uniform mat4 view_projection;
uniform float time;
uniform vec2 cloudFrame; // shared simulation clock, cloudiness
uniform vec3 cameraPosition;
// Длительность появления чанка (сек), задаётся из настроек игры.
uniform float appearDuration;
uniform int waterMistPass;
uniform int u_kind;   // 1 shaped, 2 flora, 3 liquid

out vec2 Local;       // shaped: 0..1 по грани бокса
out vec2 TexCoord;    // flora/liquid: готовая UV в атласе
out float NormalY;
out vec3 FragPos;
out vec3 WorldNormal;
out float BlockLight;
out float SkyLight;
out float Appearance;
flat out vec4 Rect;
flat out uint LiquidIsLava;
flat out uint LiquidFalls;

// Порядок вершин квада по коду угла c = fu + 2*fv. Обычный обход (0,1,3),(0,3,2) — наружу у граней
// -X, -Y, +Z; у +X, +Y, -Z нужен перевёрнутый (0,3,1),(0,2,3) (проверено по векторному произведению).
const int kOrder[6]     = int[6](0, 1, 3, 0, 3, 2);
const int kOrderFlip[6] = int[6](0, 3, 1, 0, 2, 3);

// MEADOW_GUST_BEGIN
// One world-cell anchor for both crossed plant cards. Bend only their tips;
// roots, texture UVs and the light-sampling position stay fixed.
vec2 meadowGust(vec3 plantBase,vec3 eye,float seconds){
    vec3 d=plantBase+vec3(.5)-eye;
    float distance2=dot(d,d);
    if(distance2>=5184.0)return vec2(0.0);
    const vec2 wind=vec2(.94,.342);
    const vec2 side=vec2(-.342,.94);
    vec2 anchor=plantBase.xz;
    // A slow crosswind bows the front and changes its timing along the slope.
    float eddy=sin(dot(anchor,side)*.10+seconds*.37);
    float front=sin(dot(anchor,wind)*.105-seconds*.91+.76*eddy);
    float swell=smoothstep(.22,.91,front);
    float plant=.80+.30*fract(dot(anchor,vec2(.75488,.56984)));
    float fade=1.0-smoothstep(2304.0,5184.0,distance2);
    return fade*plant*(wind*(.025+.32*swell)
                         +side*eddy*(.018+.024*swell));
}
// MEADOW_GUST_END

void main() {
    const uint vid = uint(gl_VertexID);
    const uint qi = vid / 6u;
    const uint k = vid - qi * 6u;
    const uint sec = aSection;

    const uvec4 rec = quads[qi];
    const uint w0 = rec.x;
    const vec3 cell = vec3(float(w0 & 31u), float((w0 >> 5u) & 31u), float((w0 >> 10u) & 31u));
    const uint face = (w0 >> 15u) & 7u;
    const uint packed_light = (w0 >> 18u) & 0xFFu;
    const vec4 rect = rects[rec.y & 0x7FFFu];
    const vec4 chunk_origin = origins[sec >> 2u];
    const vec3 base = chunk_origin.xyz + cell;

    vec3 p;
    vec2 tc_param;      // (u, v) в долях спрайта
    float normal_y = 1.0;
    vec3 world_normal = vec3(0.0, 1.0, 0.0);

    const bool potted=u_kind==1&&face>=6u;
    if (u_kind == 2 || potted) {
        // Флора: диагональ 6 идёт (x0,z0)->(x1,z1), диагональ 7 — (x1,z0)->(x0,z1).
        const int code = kOrder[k];
        const float fu = float(code & 1);
        const float fv = float((code >> 1) & 1);
        const float px = (face == 7u) ? (1.0 - fu) : fu;
        const float pz = fu;
        p = base + (potted ? vec3(.25,.1875,.25)+.5*vec3(px,fv,pz) : vec3(px,fv,pz));
        if(!potted&&(rec.z&4u)!=0u)p.y-=.0625;
        const uint tallHalf=rec.z&3u;
        if(!potted&&tallHalf!=0u){
            const float halfIndex=float(tallHalf-1u);
            p.xz+=meadowGust(base-vec3(0,halfIndex,0),cameraPosition,cloudFrame.x)*(.5*(halfIndex+fv));
        }else if (!potted && fv > 0.5) {
            p.xz += meadowGust(base,cameraPosition,cloudFrame.x);
        }
        tc_param = vec2(fu, fv);
        normal_y = 1.0;
    } else {
        const bool flip = (face == 0u || face == 2u || face == 5u);
        const int code = flip ? kOrderFlip[k] : kOrder[k];
        const float fu = float(code & 1);
        const float fv = float((code >> 1) & 1);
        const bool pos = (face & 1u) == 0u;
        const uint axis = face >> 1u;
        world_normal = vec3(0.0);
        if (axis == 0u) world_normal.x = pos ? 1.0 : -1.0;
        else if (axis == 1u) world_normal.y = pos ? 1.0 : -1.0;
        else world_normal.z = pos ? 1.0 : -1.0;
        if (u_kind == 1 || (u_kind==3 && (rec.y&0x200000u)!=0u)) {
            // Бокс в 1/64 клетки.
            const vec3 lo = vec3(float(rec.z & 127u), float((rec.z >> 7u) & 127u), float((rec.z >> 14u) & 127u)) / 64.0;
            vec3 hi = vec3(float((rec.z >> 21u) & 127u), float(rec.w & 127u), float((rec.w >> 7u) & 127u)) / 64.0;
            if(u_kind==1&&(rec.y&0x10000u)!=0u)hi.y*=2.0;
            const float plane = pos ? 1.0 : 0.0;
            vec3 r;                                         // положение угла внутри бокса, 0..1 по осям
            if (axis == 0u)      r = vec3(plane, fv, fu);
            else if (axis == 1u) r = vec3(fu, plane, fv);
            else                 r = vec3(fu, fv, plane);
            const vec3 box_point=mix(lo,hi,r);
            p = base + box_point;
            tc_param = (rec.y&0x8000u)!=0u ? vec2(fv,1.0-fu) : vec2(fu,fv);
            if(u_kind==3)tc_param=axis==0u?box_point.zy:axis==1u?vec2(box_point.x,1.0-box_point.z):box_point.xy;
            if(u_kind==1&&(rec.y&0x20000u)!=0u)tc_param=axis==0u?box_point.zy:axis==1u?box_point.xz:box_point.xy;
            normal_y = (axis == 1u) ? (pos ? 1.0 : -1.0) : 0.0;
        } else {
            // Жидкость: высоты углов (fu + 2*fv) лежат в z/w, по 16 бит.
            const uint c = uint(code);
            const uint hw = (c < 2u) ? rec.z : rec.w;
            const float h = float((hw >> ((c & 1u) * 16u)) & 0xFFFFu) / 65535.0;
            // Bottom vertices of a spill share the lower surface's exact elevation.
            const float side_y = (fv == 0.0 && (w0 & (1u << 26u)) != 0u) ? h - 1.0 : fv * h;
            const float plane = pos ? 1.0 : 0.0;
            if (axis == 0u) {            // ±X: u вдоль Z, v вдоль Y (верх — высота поверхности)
                p = base + vec3(plane, side_y, fu);
                tc_param = vec2(fu, side_y);
            } else if (axis == 1u) {     // ±Y: u вдоль X, v вдоль Z (V перевёрнут, как в push_face_impl)
                // Верх воды дальних чанков может быть слитой полосой клеток по X: rec.y >> 16 = длина - 1
                // (см. mesh_misc.comp; у остальных граней 0, то есть одна клетка). Текстура воды
                // повторяется по клеткам через mod() в фрагментном шейдере.
                const float run_len = float(((rec.y >> 16u) & 31u) + 1u);
                p = base + vec3(fu * run_len, plane * h, fv);
                tc_param = vec2(fu * run_len, 1.0 - fv);
            } else {                     // ±Z
                p = base + vec3(fu, side_y, plane);
                tc_param = vec2(fu, side_y);
            }
            normal_y = (axis == 1u) ? (pos ? 1.0 : -1.0) : 0.0;
            // Texture UV flow animates water instead of moving only its upper vertices:
            // side faces and surface now share exact edges, including at chunk boundaries.
        }
    }

    // Block-space reveal keeps the exact positions shared by neighboring chunks.
    float appear = (chunk_origin.w < 0.0 || appearDuration <= 0.0) ? 1.0
        : clamp((time - chunk_origin.w) / max(appearDuration, 0.05), 0.0, 1.0);
    Appearance = appear * appear * (3.0 - 2.0 * appear);

    Local = tc_param;
    TexCoord = mix(rect.xy, rect.zw, tc_param);
    NormalY = normal_y;
    FragPos = p;
    WorldNormal = world_normal;
    SkyLight = float(packed_light >> 4u);
    BlockLight = float(packed_light & 15u);
    Rect = rect;
    LiquidIsLava = (u_kind == 3) ? ((rec.y >> 15u) & 1u) : 0u;
    LiquidFalls=(u_kind==3)?((w0>>27u)&1u):0u;
    gl_Position = waterMistPass!=0
            ? ((u_kind==3 && normal_y>.9 && ((rec.y>>15u)&1u)==0u && (packed_light>>4u)>=12u)
                ? view_projection*vec4(p+vec3(0,.85,0),1.0) : vec4(2,0,0,1))
            : view_projection*vec4(p,1.0);
}
