#pragma once

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <locale>
#include <unordered_set>
#include <vector>

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <pugixml.hpp>

#include "glm_define.h"

#include <glm/glm.hpp>
#include <glm/vec4.hpp>
#include <glm/vec3.hpp>
#include <glm/mat4x4.hpp>

#include "../graphics/pod/vertex_format.h"
#include "../graphics/api/vulkan_command_pool_type.h"

#define STR1(x) #x
#define STR(x) STR1(x)
#define WSTR1(x) L##x
#define WSTR(x) WSTR1(x)

#pragma warning( push )
#pragma warning( disable : 4996)

// std::string w2s(const std::wstring& var);
// std::wstring s2w(const std::string& var);

// std::wstring ConvertString(const std::string& string);
// std::string ConvertString(const std::wstring& wstring);

// std::wstring to_wstring(const std::string& s);
// const std::wstring& to_wstring(const std::wstring& s);
// std::wstring to_wstring(char c);

#pragma warning( pop )

std::string fixedfloat(float value, int precision);
std::ostream& operator<<(std::ostream& os, const glm::vec4& v);
std::ostream& operator<<(std::ostream& os, const glm::vec3& v);
std::ostream& operator<<(std::ostream& os, const glm::vec2& v);
std::ostream& operator<<(std::ostream& os, const glm::mat4& m);

template<typename C, typename T>
auto insert_in_container(C& c, T&& t) -> decltype(c.push_back(std::forward<T>(t)), void()) {
    c.push_back(std::forward<T>(t));
}
template<typename C, typename T>
auto insert_in_container(C& c, T&& t) -> decltype(c.insert(std::forward<T>(t)), void()) {
    c.insert(std::forward<T>(t));
}
template<typename Container>
Container splitR(const std::string& input, const std::string& delims) {
    Container out;
    size_t delims_len = delims.size();
    auto begIdx = 0u;
    auto endIdx = input.find(delims, begIdx);
    if (endIdx == std::string::npos && input.size() != 0u) {
        insert_in_container(out, input);
    }
    else {
        size_t w = 0;
        while (endIdx != std::string::npos) {
            w = endIdx - begIdx;
            if (w != 0) insert_in_container(out, input.substr(begIdx, w));
            begIdx = endIdx + delims_len;
            endIdx = input.find(delims, begIdx);
        }
        w = input.length() - begIdx;
        if (w != 0) insert_in_container(out, input.substr(begIdx, w));
    }
    return out;
}

void stoupper(std::string& s);
std::string stoupper(const std::string& s);

std::string get_uuid();

bool stobool(const std::string& s);
bool ntobool(const pugi::xml_node node_with_bool);
bool ntobool(const pugi::xml_node node_with_bool, bool def);
float ntofloat(const pugi::xml_node node_with_float);
float ntofloat(const pugi::xml_node node_with_float, float def);
int ntoint(const pugi::xml_node node_with_int);
int ntoint(const pugi::xml_node node_with_int, int def);
float attrtofloat(const pugi::xml_attribute attr_with_float);
float attrtofloat(const pugi::xml_attribute attr_with_float, float def);

glm::vec3 colorfromattr3f(const pugi::xml_node& node_with_color);
glm::vec3 colorfromattr3f(const pugi::xml_node& node_with_color, const glm::vec3& def);
glm::vec4 colorfromattr4f(const pugi::xml_node& node_with_color);
glm::vec4 colorfromattr4f(const pugi::xml_node& node_with_color, const glm::vec4& def);
glm::vec3 posfromattr3f(const pugi::xml_node& node_with_pos);
glm::vec3 posfromattr3f(const pugi::xml_node& node_with_pos, const glm::vec3& def);
glm::vec3 anglesfromattr3f(const pugi::xml_node& node_with_angles);
glm::vec3 anglesfromattr3f(const pugi::xml_node& node_with_angles, const glm::vec3& def);

glm::vec3 GetColor3FromFloatVec(const std::vector<float>& gltf_vec);
glm::vec4 GetColor4FromFloatVec(const std::vector<float>& gltf_vec);

template<typename Container>
void printInfo(std::string_view header, Container container) {
    std::cout << header << ": " << std::endl;
    for(const auto& ext : container) {
        std::cout << "\t - " << ext << std::endl;
    }
}

template<typename Container1, typename Container2>
bool checkNamesSupported(const Container1& available_names, const Container2& required_names) {
    bool result = false;
    result = std::all_of(required_names.cbegin(), required_names.cend(), [&available_names](const auto& req_name){ return std::count(available_names.cbegin(), available_names.cend(), req_name); });
    return result;
}

std::unordered_set<std::string> getNamesUnsupported(const std::unordered_set<std::string>& available_names, const std::unordered_set<std::string>& required_names);

class FileStramGuard final {
public:
    FileStramGuard(std::fstream&& stream) : m_stream(std::move(stream)) {}
    ~FileStramGuard() {
        m_stream.close();
    }
    FileStramGuard(const FileStramGuard&) = delete;
    FileStramGuard& operator=(const FileStramGuard&) = delete;
    
    std::fstream& Get() {
        return m_stream;
    }
private:
    std::fstream m_stream;
};

std::vector<char> readFile(const std::string& file_name);
void writeFile(const std::string& file_name, size_t file_size, const void* data);

std::string makeRenderName(const std::string& material_name, const std::string& postfix);

VkShaderCreateFlagBitsEXT getShaderCreateFlagEXT(const std::string& flag_str);
VkPipelineShaderStageCreateFlagBits getPipelineShaderStageCreateFlag(const std::string& flag_str);
VkShaderStageFlagBits getShaderStageFlag(const std::string& stage_str);
VertexAttributeGLSLFormat getInputAttributeGLSLFormat(const std::string& format_str);
VertexAttributeSemantic getVertexAttributeSemantic(const std::string& semantic_str);
VkDescriptorType getDescriptorType(const std::string& desc_str);
VkSamplerCreateFlagBits getSamplerCreateFlag(const std::string& flag_str);
VkFilter getSamplerFilter(const std::string& filter_str);
VkSamplerMipmapMode getSamplerMipmapMode(const std::string& mode_str);
VkSamplerAddressMode getSamplerAddressMode(const std::string& address_str);
VkCompareOp getCompareOp(const std::string& op_str);
VkBorderColor getSamplerBorderColor(const std::string& color_str);
VkPrimitiveTopology getPrimitiveTopology(const std::string& topology_str);
VkPolygonMode getPolygonMode(const std::string& mode_str);
VkCullModeFlagBits getCullModeFlag(const std::string& mode_str);
VkFrontFace getFrontFace(const std::string& face_str);
VkSampleCountFlagBits getSampleCountFlag(const std::string& samples_str);
VkPipelineDepthStencilStateCreateFlagBits getPipelineDepthStencilStateCreateFlag(const std::string& flag_str);
VkStencilOp getStencilOp(const std::string& flag_str);
VkPipelineColorBlendStateCreateFlagBits getPipelineColorBlendStateCreateFlag(const std::string& flag_str);
VkLogicOp getLogicOp(const std::string& op_str);
VkBlendFactor getBlendFactor(const std::string& fac_str);
VkBlendOp getBlendOp(const std::string& op_str);
VkColorComponentFlagBits getColorComponentFlag(const std::string& mask_str);
VkDynamicState getDynamicState(const std::string& dynamic_str);
VkDescriptorSetLayoutCreateFlagBits getDescriptorSetLayoutCreateFlag(const std::string& flag_str);
VkPipelineCreateFlagBits getPipelineCreateFlag(const std::string& flag_str);
VkVertexInputRate getVertexInputRate(const std::string& rate_str);
//VkFormat getAttributeFormat(VertexAttributeFormat attrib_format);
VkDescriptorPoolCreateFlagBits getDescriptorPoolCreateFlag(const std::string& flag_str);
VkPipelineBindPoint getPipelineBindPoint(const std::string& bp_str);
VkSubpassDescriptionFlagBits getSubpassDescriptionFlag(const std::string& flag_str);
VkRenderPassCreateFlagBits getRenderPassCreateFlag(const std::string& flag_str);
VkAttachmentDescriptionFlagBits getAttachmentDescriptionFlag(const std::string& flag_str);
VkFormat getFormat(const std::string& format_str);
VkAttachmentLoadOp getAttachmentLoadOp(const std::string& load_op_str);
VkAttachmentStoreOp getAttachmentStoreOp(const std::string& store_op_str);
VkImageLayout getImageLayout(const std::string& layout_str);
VkPipelineStageFlagBits getPipelineStageFlag(const std::string& flag_str);
VkAccessFlagBits getVkAccessFlag(const std::string& flag_str);
VkDependencyFlagBits getDependencyFlag(const std::string& flag_str);
VkImageCreateFlagBits getVkImageCreateFlag(const std::string& flag_str);
VkImageType getImageType(const std::string& image_type_str);
VkImageTiling getImageTiling(const std::string& tiling_str);
VkImageUsageFlagBits getImageUsageFlag(const std::string& flag_str);
VkMemoryPropertyFlagBits getMemoryPropertyFlag(const std::string& flag_str);
VkImageViewCreateFlagBits getImageViewCreateFlag(const std::string& flag_str);
VkImageViewType getImageViewType(const std::string& view_type_str);
VkComponentSwizzle getComponentSwizzle(const std::string& swizzle_str);
VkImageAspectFlagBits getImageAspectFlag(const std::string& flag_str);
VkFormatFeatureFlagBits getFormatFeatureFlag(const std::string& flag_str);
VkColorSpaceKHR getColorSpace(const std::string& color_space_str);
VkBufferCreateFlagBits getBufferCreateFlag(const std::string& flag_str);
VkBufferUsageFlagBits getBufferUsageFlag(const std::string& flag_str);
VkPresentModeKHR getPresentMode(const std::string& mode_str);
VkSurfaceTransformFlagBitsKHR getSurfaceTransformFlag(const std::string& flag_str);
VkCompositeAlphaFlagBitsKHR getCompositeAlphaFlag(const std::string& flag_str);
VkIndexType getIndexType(const std::string& type_str);
VkFramebufferCreateFlags getFramebufferCreateFlag(const std::string& flag_str);

VkComponentMapping getComponentMapping(const pugi::xml_node& mapping_node);
VkSamplerCreateInfo getSamplerCreateInfo(const pugi::xml_node& sampler_node);
std::vector<VkFormat> getFormatCandidates(const pugi::xml_node& candidates_node);

std::string getPoolTypeEnumStr(PoolTypeEnum pt);
std::string getCommandBufferLevelStr(VkCommandBufferLevel cmd_lvl);