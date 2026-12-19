#version 450

layout(set = 0, binding = 0) uniform CameraBufferObject {
    mat4 view;
    mat4 proj;
    mat4 inv_view;
    mat4 inv_proj;
} camera_ubo;

layout(set = 0, binding = 1) uniform ModelBufferObject {
    mat4 model;
    mat4 inv_model;
} model_ubo;

layout(location = 0) in vec4 in_position;
layout(location = 1) in vec4 in_color;
layout(location = 2) in vec3 in_normal;
layout(location = 3) in vec3 in_tangent;
layout(location = 4) in vec2 in_uv;

layout(location = 0) out vec3 vert_texcoord;

void main() {
    vec3 position = mat3(camera_ubo.view * model_ubo.model) * in_position.xyz;
    gl_Position = (camera_ubo.proj * vec4(position, 0.0f)).xyzz;
    vert_texcoord = in_position.xyz;
}