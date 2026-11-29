#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "vulkan_queue_family.h"
#include "vulkan_command_pool_type.h"
#include "vulkan_command_buffer.h"
#include "../../tools/thread_safe_queue.h"
#include "../../tools/thread_pool.h"
#include "../../tools/thread_safe_lookup_table.h"

class VulkanDevice;
class VulkanCommandManager;

class VulkanCommandManager {
public:
    struct CommandBufferPools {
        std::vector<VkCommandPool> primary_buffer_command_pools;
        std::vector<VkCommandPool> secondary_buffer_command_pools;
        std::vector<bool> primary_cmd_pool_clean;
        std::vector<bool> secondary_cmd_pool_clean;
    };

    struct BatchWaitInfo {
        std::vector<VkSemaphore> wait_for_semaphores;
        std::vector<VkPipelineStageFlags> wait_for_stages;
        VkFence signal_fence;
        std::vector<VkSemaphore> signal_semaphores;
    };

    bool init(std::shared_ptr<VulkanDevice> device, size_t max_frames, size_t number_of_threads);
    void destroy();

    static const QueueFamilyIndices& getQueueFamilyIndices();
    static VkSharingMode getBufferSharingMode();
    
    const CommandBufferPools& getCommandPool(PoolTypeEnum pool_type = PoolTypeEnum::GRAPICS) const;
    void setCommandPoolDirty(VkCommandBufferLevel lvl, size_t frame_id, size_t thread_id);
    VkCommandPoolCreateFlags getPrimaryCmdPoolFlags() const;
    VkCommandPoolCreateFlags getSecondaryCmdPoolFlags() const;
    void resetPool(size_t frame_id, PoolTypeEnum pool_type = PoolTypeEnum::GRAPICS, VkCommandBufferLevel lvl = VK_COMMAND_BUFFER_LEVEL_PRIMARY);
    VkQueue getQueue(PoolTypeEnum pool_type = PoolTypeEnum::GRAPICS) const;

    std::shared_ptr<CommandBatch> allocCommandBufferPtr(PoolTypeEnum pool_type, VkCommandBufferLevel command_level, size_t frame_id, size_t thread_id, size_t buffers_count = 1u, VkCommandBufferUsageFlags usage_flags = 0u, std::string name = "no_name");

    void submitCommandBuffer(std::shared_ptr<CommandBatch>& command_buffer, std::shared_ptr<BatchWaitInfo> wait_info = nullptr, size_t index = 0u, VkSubmitInfo* p_submit_info = nullptr);
    void submitCommandBuffer(const std::vector<VkCommandBuffer>& submission_buffers, PoolTypeEnum pool_type = PoolTypeEnum::GRAPICS, std::shared_ptr<BatchWaitInfo> wait_info = nullptr, size_t index = CommandBatch::SELECT_ALL_BUFFERS, VkSubmitInfo* p_submit_info = nullptr);
    void wait(PoolTypeEnum pool_type);

    static void transitionImageLayout(VkCommandBuffer command_buffer, VkImage image, VkFormat format, VkImageLayout old_layout, VkImageLayout new_layout, uint32_t mip_levels);
    static void copyBufferToImage(VkCommandBuffer command_buffer, VkBuffer buffer, VkImage image, VkExtent3D extent, VkImageLayout image_layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    static void generateMipmaps(VkCommandBuffer command_buffer, VkImage image, VkFormat format, VkExtent2D extent, uint32_t mip_levels, VkImageLayout initial_layout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VkImageLayout post_layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    static void copyBuffer(VkCommandBuffer command_buffer, VkBuffer src_buffer, VkBuffer dst_buffer, VkDeviceSize size);

private:
    void createCommandPools(size_t frames_in_flight, size_t number_of_threads);

    std::shared_ptr<VulkanDevice> m_device;
    std::unordered_map<PoolTypeEnum, CommandBufferPools> m_command_pools;
    VkCommandPoolCreateFlags m_primary_cmd_pool_flags;
    VkCommandPoolCreateFlags m_secondary_cmd_pool_flags;

    int m_max_frames;
    int m_max_threads;

    VkQueue m_graphics_queue = VK_NULL_HANDLE;
    VkQueue m_compute_queue = VK_NULL_HANDLE;
    VkQueue m_transfer_queue = VK_NULL_HANDLE;
};