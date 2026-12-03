#version 330 core
layout (location = 0) in vec2 aPos; // -1..1 quad in local billboard space

out vec2 vLocalPos;
out vec2 vUv;

uniform int atmospherePass;
uniform mat4 view;
uniform mat4 projection;
uniform vec3 center;
uniform vec3 right;
uniform vec3 up;

void main() {
    vLocalPos = aPos;
    vUv = aPos * 0.5 + 0.5;
    if (atmospherePass != 0) {
        gl_Position = vec4(aPos, 0.0, 1.0);
        return;
    }
    vec3 world_pos = center + right * aPos.x + up * aPos.y;
    gl_Position = projection * view * vec4(world_pos, 1.0);
}
