#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class RenderNode;
class GraphicsRenderNode;
class PresentRenderNode;
class VulkanFramebuffer;
class VulkanPipeline;
class CompositeCommandBatch;
class CommandBatch;
class VulkanCommandManager;

class DependencyLevel {
public:
    struct NodeCompare {
        bool operator()(const std::shared_ptr<RenderNode>& node_a, const std::shared_ptr<RenderNode>& node_b) const;
    };

    DependencyLevel(int level, uint32_t image_index);
    bool init();
    void destroy();

    void begin();

    const std::unordered_set<std::shared_ptr<RenderNode>>& getNodes() const;
    const std::unordered_set<std::shared_ptr<GraphicsRenderNode>>& getGraphicsNodes() const;
    const std::unordered_set<std::shared_ptr<PresentRenderNode>>& getPresentNodes() const;
    const std::unordered_set<std::shared_ptr<RenderNode>>& getComputeNodes() const;

    const std::map<size_t, std::unordered_set<std::shared_ptr<VulkanFramebuffer>>>& getOrderToFBmap() const;
    const std::unordered_map<std::shared_ptr<VulkanFramebuffer>, std::unordered_set<std::shared_ptr<GraphicsRenderNode>>>& getFBtoNodeMap() const;
    const std::unordered_map<std::shared_ptr<VulkanFramebuffer>, std::unordered_set<std::shared_ptr<VulkanPipeline>>>& getFBtoPipelineMap() const;
    const std::unordered_map<std::shared_ptr<VulkanPipeline>, std::set<std::shared_ptr<GraphicsRenderNode>, NodeCompare>>& getPipelineToNodeMap() const;
    const std::unordered_map<std::shared_ptr<VulkanFramebuffer>, std::shared_ptr<CompositeCommandBatch>> getFBtoCmdBufferMap() const;
    const std::shared_ptr<CommandBatch>& getFBTransitionCommands() const;

    int getLevel() const;
    void addNode(std::shared_ptr<RenderNode> node);
    //void TransitionResourcesToProperState();
    void TransitionFBToProperState();
    void TransitionResourcesToProperState(VkCommandBuffer transition_command_buffer, const std::shared_ptr<VulkanFramebuffer>& fb) const;

    void recordCommandBuffer();

    bool isDirtyWrite(const std::shared_ptr<VulkanFramebuffer>& fb) const;
    bool isDirtyRead(const std::shared_ptr<VulkanPipeline>& pipeline) const;

private:
    std::shared_ptr<VulkanCommandManager> m_command_manager;

    std::unordered_set<std::shared_ptr<RenderNode>> m_nodes;
    std::unordered_set<std::shared_ptr<GraphicsRenderNode>> m_graphics_nodes;
    std::unordered_set<std::shared_ptr<RenderNode>> m_compute_nodes;
    std::unordered_set<std::shared_ptr<PresentRenderNode>> m_present_nodes;

    std::map<size_t, std::unordered_set<std::shared_ptr<VulkanFramebuffer>>> m_order_to_fb_map;
    std::unordered_map<std::shared_ptr<VulkanFramebuffer>, std::unordered_set<std::shared_ptr<GraphicsRenderNode>>> m_fb_to_node_map;
    std::unordered_map<std::shared_ptr<VulkanFramebuffer>, std::unordered_set<std::shared_ptr<VulkanPipeline>>> m_fb_to_pipeline_map;
    std::unordered_map<std::shared_ptr<VulkanPipeline>, std::set<std::shared_ptr<GraphicsRenderNode>, NodeCompare>> m_pipeline_to_node_map;
    int m_level;
    uint32_t m_image_index;

    std::unordered_map<std::shared_ptr<VulkanFramebuffer>, std::shared_ptr<CompositeCommandBatch>> m_fb_to_command_buffer_map;
    std::shared_ptr<CommandBatch> m_fb_transit_cmds;
};