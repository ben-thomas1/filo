#version 450

layout(location = 0) in vec2 v_uv;
layout(location = 1) in vec4 v_color;
layout(location = 0) out vec4 frag;

layout(binding = 0) uniform sampler2D atlas;

void main() {
    float coverage = texture(atlas, v_uv).r;
    frag = vec4(v_color.rgb, v_color.a * coverage);
}
