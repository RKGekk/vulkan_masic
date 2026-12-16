#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>

#include "../pod/render_resource.h"
#include "../api/cpu_resource.h"
#include "vulkan_command_buffer.h"

class VulkanDevice;
class ImageBufferConfig;
class BufferConfig;
class VulkanImageBuffer;
class VulkanBuffer;
class VulkanSampler;
class VulkanFormatManager;
class FramebufferConfig;
class WindowSurface;
class VulkanPushConstant;
class PushConstantConfig;
class VulkanRenderPass;
class VulkanFramebuffer;
class CpuResource;

class VulkanResourcesManager {
public:
    VulkanResourcesManager(std::shared_ptr<VulkanDevice> device, std::shared_ptr<VulkanFormatManager> format_manager);

    bool init(const std::shared_ptr<WindowSurface>& window, const std::string& rg_file_path);
    void destroy();

    std::shared_ptr<VulkanImageBuffer> create_image(VkImage image, std::string image_name, std::string resource_type_name);
    std::shared_ptr<VulkanImageBuffer> create_image(VkImage image, VkExtent2D extent, std::string image_name, std::string resource_type_name);
    std::shared_ptr<VulkanImageBuffer> create_image(const std::string& path_to_file, std::shared_ptr<CommandBatch>& cpy_cmd);
    std::shared_ptr<VulkanImageBuffer> create_image(const std::vector<std::string>& layer_files, std::shared_ptr<CommandBatch>& cpy_cmd);
    std::shared_ptr<VulkanImageBuffer> create_image(std::shared_ptr<CpuResource> cpu_resource, std::shared_ptr<CommandBatch>& cpy_cmd, VkExtent2D extent, std::string image_name, std::string resource_type_name);
    std::shared_ptr<VulkanImageBuffer> create_image(std::string image_name, std::string resource_type_name);
    void delete_image(const std::string& image_name);
    void delete_image(std::shared_ptr<VulkanImageBuffer> image_ptr);

    std::shared_ptr<VulkanBuffer> create_buffer(std::string buffer_name, std::string resource_type_name, VkDeviceSize buffer_size = 0u);
    std::shared_ptr<VulkanBuffer> create_buffer(std::string buffer_name, std::string resource_type_name, std::shared_ptr<CpuResource> cpu_resource, const std::shared_ptr<CommandBatch>& cpy_cmd);
    void delete_buffer(const std::string& buffer_name);
    void delete_buffer(std::shared_ptr<VulkanBuffer> buffer_ptr);

    std::shared_ptr<VulkanPushConstant> create_push_constant(std::string resource_type_name);
    std::shared_ptr<VulkanPushConstant> create_push_constant(std::string const_name, std::string resource_type_name);
    void detete_push_buffer(const std::string& const_name);
    void delete_push_buffer(std::shared_ptr<VulkanPushConstant> const_ptr);

    std::shared_ptr<CpuResource> create_cpu_buffer(std::string buffer_name, size_t sz, const void* data);

    const std::shared_ptr<VulkanImageBuffer>& getImageResource(const std::string& resource_global_name) const;
    const std::shared_ptr<VulkanBuffer>& getBufferResource(const std::string& resource_global_name) const;
    const std::shared_ptr<VulkanPushConstant>& getPushConstantResource(const std::string& resource_global_name) const;
    std::shared_ptr<RenderResource> getResource(const std::string& resource_global_name);
    bool hasResource(const std::string& resource_global_name) const;

    const std::shared_ptr<ImageBufferConfig>& getImageBufferConfigTemplate(const std::string& template_name) const;
    const std::shared_ptr<BufferConfig>& getBufferConfigTemplate(const std::string& template_name) const;
    const std::shared_ptr<PushConstantConfig>& getPushConstantConfigTemplate(const std::string& template_name) const;

    const std::shared_ptr<FramebufferConfig>& getFramebufferConfig(const std::string& framebuffer_cfg_name) const;
    std::shared_ptr<VulkanFramebuffer> create_frame_buffer(const std::function<const std::shared_ptr<RenderResource>&(const std::string&)>& attach_map, std::shared_ptr<VulkanRenderPass> render_pass_ptr, std::string framebuffer_name, std::string framebuffer_type_name);
    const std::shared_ptr<VulkanFramebuffer>& get_frame_buffer(const std::string& fb_global_name) const;

protected:
    std::shared_ptr<VulkanDevice> m_device;
    std::shared_ptr<VulkanFormatManager> m_format_manager;

    std::unordered_map<std::string, std::shared_ptr<ImageBufferConfig>> m_image_buffer_config_map;
    std::unordered_map<std::string, std::shared_ptr<VulkanImageBuffer>> m_image_map;

    std::unordered_map<std::string, std::shared_ptr<BufferConfig>> m_buffer_config_map;
    std::unordered_map<std::string, std::shared_ptr<VulkanBuffer>> m_buffer_map;

    std::unordered_map<std::string, std::shared_ptr<PushConstantConfig>> m_push_constant_config_map;
    std::unordered_map<std::string, std::shared_ptr<VulkanPushConstant>> m_push_constant_map;

    std::unordered_map<std::string, std::shared_ptr<FramebufferConfig>> m_framebuffer_config_map;
    std::unordered_map<std::string, std::shared_ptr<VulkanFramebuffer>> m_framebuffer_buffer_map;
};
