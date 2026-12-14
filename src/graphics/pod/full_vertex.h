#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "../../tools/glm_define.h"

#include <glm/glm.hpp>

#include <mutex>
#include <vector>

struct FullVertex {
    glm::vec4 pos;
    glm::vec4 color;
    glm::vec3 normal;
    glm::vec3 tg;
    glm::vec2 uv;

    FullVertex() : pos(0.0f, 0.0f, 0.0f, 1.0f), color(0.0f, 0.0f, 0.0f, 1.0f), uv(0.0f, 0.0f), normal(1.0f, 0.0f, 0.0f), tg(0.0f, 1.0f, 0.0f) {}
	FullVertex(float x, float y, float z, float r, float g, float b, float u, float v, float nx, float ny, float nz, float tgx, float tgy, float tgz) : pos(x, y, z, 1.0f), color(r, g, b, 1.0f), uv(u, v), normal(nx, ny, nz), tg(tgx, tgy, tgz) {}
	FullVertex(float x, float y, float z, float nx, float ny, float nz, float tgx, float tgy, float tgz, float u, float v) : pos(x, y, z, 1.0f), uv(u, v), normal(nx, ny, nz), tg(tgx, tgy, tgz), color(1.0f, 0.0f, 0.0f, 1.0f) {}
	FullVertex(const glm::vec4& pos) : pos(pos), color(0.0f, 0.0f, 0.0f, 1.0f), uv(0.0f, 0.0f), normal(1.0f, 0.0f, 0.0f), tg(0.0f, 1.0f, 0.0f) {}
	FullVertex(const glm::vec4& pos, const glm::vec3& n) : pos(pos), normal(n), uv(0.0f, 0.0f), color(0.0f, 0.0f, 0.0f, 1.0f), tg(glm::tan(n)) {}
	FullVertex(const glm::vec4& pos, glm::vec3& n, const glm::vec2& uv) : pos(pos), normal(n), uv(uv), color(0.0f, 0.0f, 0.0f, 1.0f), tg(glm::tan(n)) {}
	FullVertex(const glm::vec4& pos, const glm::vec3& n, const glm::vec2& uv, const glm::vec3& tg) : pos(pos), normal(n), uv(uv), color(0.0f, 0.0f, 0.0f, 1.0f), tg(tg) {}
	FullVertex(const glm::vec4& pos, const glm::vec3& n, const glm::vec2& uv, const glm::vec3& tg, const glm::vec4& color) : pos(pos), normal(n), uv(uv), color(color), tg(tg) {}
    
    static const std::vector<VkVertexInputBindingDescription>& getBindingDescriptions() {
        static std::vector<VkVertexInputBindingDescription> binding_desc(1);
        static std::once_flag exe_flag;
        std::call_once(exe_flag, [](){
            binding_desc[0].binding = 0u;
            binding_desc[0].stride = sizeof(FullVertex);
            binding_desc[0].inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
        });
        
        return binding_desc;
    }
    
    static const std::vector<VkVertexInputAttributeDescription>& getAttributeDescritpions() {
        static std::vector<VkVertexInputAttributeDescription> attribute_desc(5);
        static std::once_flag exe_flag;
        std::call_once(exe_flag, [](){
            attribute_desc[0].binding = 0;
            attribute_desc[0].location = 0;
            attribute_desc[0].format = VK_FORMAT_R32G32B32A32_SFLOAT;
            attribute_desc[0].offset = offsetof(FullVertex, pos);
            
            attribute_desc[1].binding = 0;
            attribute_desc[1].location = 1;
            attribute_desc[1].format = VK_FORMAT_R32G32B32A32_SFLOAT;
            attribute_desc[1].offset = offsetof(FullVertex, color);

            attribute_desc[2].binding = 0;
            attribute_desc[2].location = 2;
            attribute_desc[2].format = VK_FORMAT_R32G32B32_SFLOAT;
            attribute_desc[2].offset = offsetof(FullVertex, normal);

            attribute_desc[3].binding = 0;
            attribute_desc[3].location = 3;
            attribute_desc[3].format = VK_FORMAT_R32G32B32_SFLOAT;
            attribute_desc[3].offset = offsetof(FullVertex, tangent);
            
            attribute_desc[4].binding = 0;
            attribute_desc[4].location = 4;
            attribute_desc[4].format = VK_FORMAT_R32G32_SFLOAT;
            attribute_desc[4].offset = offsetof(FullVertex, uv);;
        });
        
        return attribute_desc;
    }

    static VkPipelineVertexInputStateCreateInfo getVertextInputInfo() {
        const std::vector<VkVertexInputBindingDescription>& binding_desc = getBindingDescriptions();
        const std::vector<VkVertexInputAttributeDescription>& attribute_desc = getAttributeDescritpions();

        VkPipelineVertexInputStateCreateInfo vertex_input_info{};
        vertex_input_info.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        vertex_input_info.vertexBindingDescriptionCount = static_cast<uint32_t>(binding_desc.size());
        vertex_input_info.pVertexBindingDescriptions = binding_desc.data();
        vertex_input_info.vertexAttributeDescriptionCount = static_cast<uint32_t>(attribute_desc.size());
        vertex_input_info.pVertexAttributeDescriptions = attribute_desc.data();

        return vertex_input_info;
    }
};