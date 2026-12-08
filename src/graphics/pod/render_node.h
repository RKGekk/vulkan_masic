#pragma once

#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <pugixml.hpp>

#include "render_resource.h"

class VulkanDevice;
class VulkanPipeline;
class GraphicsRenderNodeConfig;
class VulkanImageBuffer;
class VulkanBuffer;
class VulkanDescriptor;
class VulkanSampler;
class RenderGraph;
class CommandBatch;

class RenderNode : public std::enable_shared_from_this<RenderNode> {
public:
    struct AttachmentSlot {
        std::shared_ptr<RenderResource> resource;
        RenderResource::ResourceName attached_as;
    };

    struct DepLvlBatchWaitInfo {
        std::vector<VkSemaphore> wait_for_semaphores;
        std::vector<VkPipelineStageFlags> wait_for_stages;
        VkFence signal_fence;
        std::vector<VkSemaphore> signal_semaphores;
    };

    struct TransitionCommandData {
        std::shared_ptr<CommandBatch> transition_command;
        std::shared_ptr<DepLvlBatchWaitInfo> wait_info;
    };

    enum class RenderNodeType {
        Graphics,
        Compute,
        Present,
        CPU
    };

    using GlobalName = RenderResource::ResourceName;
    using LocalName = RenderResource::ResourceName;

    using ResourceMap = std::unordered_map<GlobalName, AttachmentSlot>;
    using AttachMap = std::unordered_map<LocalName, AttachmentSlot>;

    using UpdateFunctionName = std::string;
    using DescriptorSetSlot = uint32_t;
    using DescSetLayoutBindingName = std::string;
    using UpdateFunctionSigature = std::function<void(std::shared_ptr<VulkanBuffer>&, const DescSetLayoutBindingName&)>;

    //virtual bool init(std::string render_node_name, unsigned frame_index, std::shared_ptr<VulkanDevice> device, const std::string& node_config_name, bool instance_config, std::weak_ptr<RenderGraph> render_graph) = 0;
    virtual void destroy() = 0;

    virtual void render(VkCommandBuffer secondary_command_buffer, uint32_t bind_flags) = 0;

    virtual RenderNodeType getRenderNodeType() const = 0;

    void addReadDependency(std::shared_ptr<RenderResource> resource, LocalName attached_as, bool only_read = true);
    void addWriteDependency(std::shared_ptr<RenderResource> resource, LocalName attached_as);
    void changeReadDependency(std::shared_ptr<RenderResource> resource, LocalName attached_as);
    void changeWriteDependency(std::shared_ptr<RenderResource> resource, LocalName attached_as);

    bool isReadGlobal(const GlobalName& name) const;
    bool isWrittenGlobal(const GlobalName& name) const;
    bool isRWGlobal(const GlobalName& name) const;

    bool isReadAttached(const LocalName& name) const;
    bool isWrittenAttached(const LocalName& name) const;
    bool isRWAttached(const LocalName& name) const;

    const LocalName& getAttachedAsName(const GlobalName& global_name) const;

    const ResourceMap& getReadResourcesMap() const;
    const AttachMap& getReadAttachmentMap() const;

    const ResourceMap& getWrittenResourcesMap() const;
    const AttachMap& getWrittenAttachmentMap() const;

    const std::unordered_map<uint32_t, std::shared_ptr<VulkanDescriptor>>& getDescriptors() const;
    const std::shared_ptr<VulkanDescriptor>& getDescriptor(DescriptorSetSlot slot) const;
    const std::shared_ptr<VulkanDescriptor>& getDescriptor(const std::string& desc_name) const;
    const std::shared_ptr<VulkanDescriptor>& getDescriptorByLayoutName(const std::string& desc_lyout_bind_name) const;
    void setDescriptor(DescriptorSetSlot slot, std::shared_ptr<VulkanDescriptor> desc);
    void add_update_function(const UpdateFunctionName& func_name, UpdateFunctionSigature fn);
    UpdateFunctionSigature& getUpdateFunction(const UpdateFunctionName& func_name);
    const std::unordered_map<UpdateFunctionName, UpdateFunctionSigature>& getUpdateFunctionsMap() const;

    virtual void updateDescriptors() {};
    virtual void updateDescriptor(const std::string& desc_binding_name) {};
    virtual void updateDescriptor(uint32_t desc_slot, uint32_t desc_binding_num) {};
    virtual void finishRenderNode() = 0;

    const std::shared_ptr<RenderResource>& getAttachedResource(const LocalName& attached_as) const;
    std::shared_ptr<VulkanImageBuffer> getAttachedImageResource(const LocalName& attached_as) const;
    std::shared_ptr<VulkanImageBuffer> getWrittenAttachedImageResource(const LocalName& name) const;
    std::shared_ptr<VulkanImageBuffer> getReadAttachedImageResource(const LocalName& name) const;
    std::shared_ptr<VulkanBuffer> getAttachedBufferResource(const LocalName& attached_as) const;
    std::shared_ptr<VulkanBuffer> getWrittenAttachedBufferResource(const LocalName& name) const;
    std::shared_ptr<VulkanBuffer> getReadAttachedBufferResource(const LocalName& name) const;

    virtual void TransitionResourcesToProperState(VkCommandBuffer transition_command_buffer) = 0;

    void setExecutionBypass(bool bypass);
    bool getExecutionBypass() const;

    void setExecutionOrder(size_t order);
    size_t getExecutionOrder() const;

    unsigned getFrameNumber() const;
    const std::string& getRenderNodeName() const;

    bool isDirtyRead() const;
    bool isDirtyWrite() const;
    void setDirtyRead(bool dirty = true);
    void setDirtyWrite(bool dirty = true);

protected:
    std::string m_render_node_name;
    unsigned m_frame_index;
    std::shared_ptr<VulkanDevice> m_device;
    std::weak_ptr<RenderGraph> m_render_graph;
    
    bool m_dirty_read_dependency;
    bool m_dirty_write_dependency;

private:
    ResourceMap m_read_resources;
    AttachMap m_read_attached;

    ResourceMap m_written_resources;
    AttachMap m_written_attached;

    bool m_bypass_execution;
    size_t m_execution_order;

    std::unordered_map<DescriptorSetSlot, std::shared_ptr<VulkanDescriptor>> m_descs;
    std::unordered_map<std::string, DescriptorSetSlot> m_desc_name_to_slot_map;
    std::unordered_map<std::string, DescriptorSetSlot> m_desc_layout_name_to_slot_map;
    std::unordered_map<UpdateFunctionName, UpdateFunctionSigature> m_update_functions;
};