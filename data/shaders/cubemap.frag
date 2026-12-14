#version 450

layout(set = 0, binding = 1) uniform samplerCube cubemap_texture_sampler;

layout(location = 0) in vec3 vert_texcoord;

layout(location = 0) out vec4 out_color;

void main() {
    out_color = texture(cubemap_texture_sampler, vert_texcoord);
}