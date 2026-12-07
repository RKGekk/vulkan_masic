#pragma once

#include <memory>
#include <stdint.h>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

class VulkanSemaphore;
class VulkanFence;

class BatchWaitInfo {
public:
    BatchWaitInfo(unsigned image_index, std::string name);

    bool init();
    void destroy();

    void begin();

    const std::vector<std::shared_ptr<VulkanSemaphore>>& getWaitSemaphores() const;
    void addWaitSemaphore(std::shared_ptr<VulkanSemaphore> wait_semaphore, VkPipelineStageFlags stage);

    const std::vector<VkSemaphore>& getVkWaitSemaphores() const;
    const std::vector<VkPipelineStageFlags>& getVkWaitStages() const;

    const std::shared_ptr<VulkanSemaphore>& getCompleteSignalSemaphore() const;
    const std::shared_ptr<VulkanFence>& getCompleteSignalFence() const;

    unsigned getImageIndex() const;
    const std::string& getName() const;

private:
    std::vector<std::shared_ptr<VulkanSemaphore>> m_wait_for_sem;
    std::vector<VkSemaphore> m_wait_for_semaphores;
    std::vector<VkPipelineStageFlags> m_wait_for_stages;

    std::shared_ptr<VulkanSemaphore> m_complete_signal_semaphore;
    std::shared_ptr<VulkanFence> m_complete_signal_fence;

    unsigned m_image_index;
    std::string m_name;
};