#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <pugixml.hpp>

#include "render_node.h"

class VulkanSwapChain;
class PresentRenderNodeConfig;

class PresentRenderNode : public RenderNode {
public:
    bool init(std::string render_node_name, std::shared_ptr<PresentRenderNodeConfig> node_config, std::weak_ptr<RenderGraph> render_graph);
    virtual void destroy() override;

    virtual void render(VkCommandBuffer secondary_command_buffer, uint32_t bind_flags) override;
    void present();
    virtual RenderNodeType getRenderNodeType() const override;
    virtual void finishRenderNode() override;

    virtual void TransitionResourcesToProperState(VkCommandBuffer transition_command_buffer) override;

    void addWaitSemaphore(VkSemaphore present_wait_for_semaphore);
    void clearWaitSemaphores();

private:
    std::shared_ptr<VulkanSwapChain> m_swapchain;
    std::vector<VkSemaphore> m_present_wait_sem;
    VkPresentInfoKHR m_present_info;
    size_t m_present_count;
    std::shared_ptr<PresentRenderNodeConfig> m_node_config;
};