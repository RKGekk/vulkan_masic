#include "dependency_level.h"

#include "render_node.h"
#include "present_render_node.h"
#include "present_render_node_config.h"
#include "graphics_render_node.h"
#include "graphics_render_node_config.h"
#include "framebuffer_config.h"
#include "render_pass_config.h"
#include "pipeline_config.h"
#include "composite_command_batch.h"
#include "../api/vulkan_framebuffer.h"
#include "../api/vulkan_pipeline.h"
#include "../api/vulkan_render_pass.h"
#include "composite_command_batch.h"
#include "../api/vulkan_command_buffer.h"
#include "../../application.h"
#include "../api/vulkan_command_manager.h"

#include <algorithm>
#include <utility>

bool DependencyLevel::NodeCompare::operator()(const std::shared_ptr<RenderNode>& node_a, const std::shared_ptr<RenderNode>& node_b) const {
    return node_a->getExecutionOrder() < node_b->getExecutionOrder();
}

DependencyLevel::DependencyLevel(int level, uint32_t image_index) : m_level(level), m_image_index(image_index) {
    m_command_manager = Application::Get().GetRenderer().getCommandManager();
}

bool DependencyLevel::init() {
    using namespace std::literals;
    m_fb_transit_cmds = m_command_manager->allocCommandBufferPtr(PoolTypeEnum::GRAPICS, VK_COMMAND_BUFFER_LEVEL_PRIMARY, m_image_index, 0u, 1u, 0u, "dep_lvl"s + std::to_string(m_level) + "_fb_transition"s);
    return true;
}

void DependencyLevel::destroy() {
    // for(const auto&[fb, command_batch] : m_fb_to_command_buffer_map) {
    //     command_batch->destroy();
    // }
}

void DependencyLevel::begin() {
    recordCommandBuffer();
    TransitionFBToProperState();
}

const std::unordered_set<std::shared_ptr<RenderNode>>& DependencyLevel::getNodes() const {
    return m_nodes;
}

const std::unordered_set<std::shared_ptr<GraphicsRenderNode>>& DependencyLevel::getGraphicsNodes() const {
    return m_graphics_nodes;
}

const std::unordered_set<std::shared_ptr<PresentRenderNode>>& DependencyLevel::getPresentNodes() const {
    return m_present_nodes;
}

const std::unordered_set<std::shared_ptr<RenderNode>>& DependencyLevel::getComputeNodes() const {
    return m_compute_nodes;
}

const std::map<size_t, std::unordered_set<std::shared_ptr<VulkanFramebuffer>>>& DependencyLevel::getOrderToFBmap() const {
    return m_order_to_fb_map;
}

const std::unordered_map<std::shared_ptr<VulkanFramebuffer>,  std::unordered_set<std::shared_ptr<GraphicsRenderNode>>>& DependencyLevel::getFBtoNodeMap() const {
    return m_fb_to_node_map;
}

const std::unordered_map<std::shared_ptr<VulkanFramebuffer>, std::unordered_set<std::shared_ptr<VulkanPipeline>>>& DependencyLevel::getFBtoPipelineMap() const {
    return m_fb_to_pipeline_map;
}

const std::unordered_map<std::shared_ptr<VulkanPipeline>, std::set<std::shared_ptr<GraphicsRenderNode>, DependencyLevel::NodeCompare>>& DependencyLevel::getPipelineToNodeMap() const {
    return m_pipeline_to_node_map;
}

const std::unordered_map<std::shared_ptr<VulkanFramebuffer>, std::shared_ptr<CompositeCommandBatch>> DependencyLevel::getFBtoCmdBufferMap() const {
    return m_fb_to_command_buffer_map;
}

const std::shared_ptr<CommandBatch>& DependencyLevel::getFBTransitionCommands() const {
    return m_fb_transit_cmds;
}

int DependencyLevel::getLevel() const {
    return m_level;
}

void DependencyLevel::addNode(std::shared_ptr<RenderNode> node) {
    
    m_nodes.insert(node);

    if(std::shared_ptr<GraphicsRenderNode> graphics_node = std::dynamic_pointer_cast<GraphicsRenderNode>(node)) {
        m_graphics_nodes.insert(graphics_node);
        std::shared_ptr<VulkanFramebuffer> framebuffer = graphics_node->getFB();
        std::shared_ptr<VulkanPipeline> pipeline = graphics_node->getPipeline();
        m_order_to_fb_map[framebuffer->getRenderpass()->getRenderPassConfig()->getPriority()].insert(framebuffer);
        m_fb_to_node_map[framebuffer].insert(graphics_node);
        m_fb_to_pipeline_map[framebuffer].insert(pipeline);
        m_pipeline_to_node_map[pipeline].insert(graphics_node);
    }
    else if(std::shared_ptr<PresentRenderNode> present_node = std::dynamic_pointer_cast<PresentRenderNode>(node)) {
        m_present_nodes.insert(present_node);
    }
    else {
        m_compute_nodes.insert(node);
    }
}

// void DependencyLevel::TransitionResourcesToProperState() {
//     for(const auto&[fb, cmd_batch] : m_fb_to_command_buffer_map) {
//         for(const std::shared_ptr<RenderNode>& render_node : m_fb_to_node_map.at(fb)) {
//             render_node->TransitionResourcesToProperState(cmd_batch->getPrimaryCommandBuffer()->getCommandBufer());
//         }
//     }

//     for(const std::shared_ptr<PresentRenderNode>& present_render_node : m_present_nodes) {
//         present_render_node->TransitionResourcesToProperState(m_fb_transit_cmds->getCommandBufer());
//     }
// }

void DependencyLevel::TransitionFBToProperState() {
    m_fb_transit_cmds->reset();
    m_fb_transit_cmds->beginCommandBuffer();
    for(const std::shared_ptr<PresentRenderNode>& present_render_node : m_present_nodes) {
        present_render_node->TransitionResourcesToProperState(m_fb_transit_cmds->getCommandBufer());
    }
    m_fb_transit_cmds->endCommandBuffer();
}

void DependencyLevel::TransitionResourcesToProperState(VkCommandBuffer transition_command_buffer, const std::shared_ptr<VulkanFramebuffer>& fb) const {
    for(const std::shared_ptr<RenderNode>& render_node : m_fb_to_node_map.at(fb)) {
        render_node->TransitionResourcesToProperState(transition_command_buffer);
    }
}

void DependencyLevel::recordCommandBuffer() {
    using namespace std::literals;

    static GraphicsRenderNode::BindFlags pipeline_bind_all_flags = GraphicsRenderNode::ALL_BIND_FLAGS;
    static GraphicsRenderNode::BindFlags no_pipeline_bind_flags = pipeline_bind_all_flags & ~GraphicsRenderNode::BindFlags::Pipeline;

    for (const auto&[rp_order, fb_set] : m_order_to_fb_map) {
        for(const std::shared_ptr<VulkanFramebuffer>& fb : fb_set) {

            if(!m_fb_to_command_buffer_map.contains(fb)) {
                std::string command_batch_name = fb->getName() + "_composite_command_batch"s + std::to_string(m_image_index);
                std::shared_ptr<CompositeCommandBatch> command_batch = std::make_shared<CompositeCommandBatch>();
                command_batch->init(fb, m_image_index, 0u, m_fb_to_pipeline_map.at(fb).size(), command_batch_name);
                m_fb_to_command_buffer_map[fb] = std::move(command_batch);
            }

            const std::shared_ptr<CompositeCommandBatch>& cmd_batch = m_fb_to_command_buffer_map[fb];

            size_t pipeline_num = 0u;
            for(const auto& pipeline : m_fb_to_pipeline_map.at(fb)) {
                GraphicsRenderNode::BindFlags pipeline_bind_flags = pipeline_bind_all_flags;
                bool is_recorded = cmd_batch->isRecorded(VK_COMMAND_BUFFER_LEVEL_SECONDARY, pipeline_num);
                bool is_dirty_read = isDirtyRead(pipeline);
                bool need_record_cmd = !is_recorded || is_dirty_read;
                if(need_record_cmd) {
                    cmd_batch->beginSecondaryCommandBuffer(fb->getRenderpass()->getRenderPassConfig()->getSubpassName(0u), pipeline_num);
                    for(const std::shared_ptr<GraphicsRenderNode>& graphics_node : m_pipeline_to_node_map.at(pipeline)) {
                        graphics_node->render(cmd_batch->getSecondaryCommandBuffer()->getCommandBufer(pipeline_num), static_cast<uint32_t>(pipeline_bind_flags));
                        pipeline_bind_flags = no_pipeline_bind_flags;
                    }
                    cmd_batch->endSecondaryCommandBuffer(pipeline_num);
                }
                ++pipeline_num;
            }

            bool is_dirty_write = isDirtyWrite(fb);
            cmd_batch->beginPrimaryCommandBuffer(
                [this, &fbuff = fb]
                (VkCommandBuffer transition_command_buffer){
                    TransitionResourcesToProperState(transition_command_buffer, fbuff);
                }
            );
            cmd_batch->endPrimaryCommandBuffer();
        }
    }
}

bool DependencyLevel::isDirtyWrite(const std::shared_ptr<VulkanFramebuffer>& fb) const {
    for(const std::shared_ptr<GraphicsRenderNode>& gnode : m_fb_to_node_map.at(fb)) {
        if (gnode->isDirtyWrite()) return true;
    }
    return false;
}

bool DependencyLevel::isDirtyRead(const std::shared_ptr<VulkanPipeline>& pipeline) const {
    for(const std::shared_ptr<GraphicsRenderNode>& gnode : m_pipeline_to_node_map.at(pipeline)) {
        if (gnode->isDirtyRead()) return true;
    }
    return false;
}