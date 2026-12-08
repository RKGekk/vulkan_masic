#include "render_node.h"

#include "../api/vulkan_render_pass.h"
#include "render_pass_config.h"
#include "graphics_render_node_config.h"
#include "image_buffer_config.h"
#include "buffer_config.h"
#include "render_graph.h"
#include "../api/vulkan_image_buffer.h"
#include "../api/vulkan_buffer.h"
#include "../api/vulkan_device.h"
#include "../api/vulkan_swapchain.h"
#include "../api/vulkan_pipeline.h"
#include "../api/vulkan_descriptor.h"
#include "../api/vulkan_pipelines_manager.h"
#include "../api/vulkan_descriptors_manager.h"
#include "../api/vulkan_command_buffer.h"
#include "../vulkan_renderer.h"
#include "../../application.h"
#include "format_config.h"

#include <utility>

void RenderNode::addReadDependency(std::shared_ptr<RenderResource> resource, LocalName attached_as, bool only_read) {
    AttachmentSlot attachment_slot = {std::move(resource), std::move(attached_as)};
    m_read_resources[attachment_slot.resource->getName()] = attachment_slot;
    m_read_attached[attachment_slot.attached_as] = std::move(attachment_slot);
    m_dirty_read_dependency = true;
}

void RenderNode::addWriteDependency(std::shared_ptr<RenderResource> resource, LocalName attached_as) {
    AttachmentSlot attachment_slot = {resource, attached_as};
    m_written_resources[resource->getName()] = attachment_slot;
    m_written_attached[attached_as] = std::move(attachment_slot);
    m_dirty_write_dependency = true;
}

void RenderNode::changeReadDependency(std::shared_ptr<RenderResource> resource, LocalName attached_as) {
    AttachmentSlot attachment_slot = {resource, attached_as};
    m_read_resources[resource->getName()] = attachment_slot;
    m_read_attached[attached_as] = std::move(attachment_slot);

    updateDescriptors();
    m_dirty_read_dependency = true;
}

void RenderNode::changeWriteDependency(std::shared_ptr<RenderResource> resource, LocalName attached_as) {
    AttachmentSlot attachment_slot = {resource, attached_as};
    m_written_resources[resource->getName()] = attachment_slot;
    m_written_attached[attached_as] = std::move(attachment_slot);
    finishRenderNode();
    m_dirty_write_dependency = true;
}

bool RenderNode::isReadGlobal(const GlobalName& name) const {
    return m_read_resources.count(name);
}

bool RenderNode::isWrittenGlobal(const GlobalName& name) const {
    return m_written_resources.count(name);
}

bool RenderNode::isRWGlobal(const GlobalName& name) const {
    return m_read_resources.contains(name) || m_written_resources.contains(name);
}

bool RenderNode::isReadAttached(const LocalName& name) const {
    return m_read_attached.count(name);
}

bool RenderNode::isWrittenAttached(const LocalName& name) const {
    return m_written_attached.count(name);
}

bool RenderNode::isRWAttached(const LocalName& name) const {
    return m_read_attached.contains(name) || m_written_attached.contains(name);
}

const RenderNode::LocalName& RenderNode::getAttachedAsName(const GlobalName& global_name) const {
    if(m_read_resources.contains(global_name)) {
        return m_read_resources.at(global_name).attached_as;
    }
    return m_written_resources.at(global_name).attached_as;
}

const RenderNode::ResourceMap& RenderNode::getReadResourcesMap() const {
    return m_read_resources;
}

const RenderNode::AttachMap& RenderNode::getReadAttachmentMap() const {
    return m_read_attached;
}

const RenderNode::ResourceMap& RenderNode::getWrittenResourcesMap() const {
    return m_written_resources;
}

const RenderNode::AttachMap& RenderNode::getWrittenAttachmentMap() const {
    return m_written_attached;
}

const std::unordered_map<uint32_t, std::shared_ptr<VulkanDescriptor>>& RenderNode::getDescriptors() const {
    return m_descs;
}

const std::shared_ptr<VulkanDescriptor>& RenderNode::getDescriptor(DescriptorSetSlot slot) const {
    if(!m_descs.contains(slot)) return VulkanDescriptor::NULL_PTR_DESC;
    return m_descs.at(slot);
}

const std::shared_ptr<VulkanDescriptor>& RenderNode::getDescriptor(const std::string& desc_name) const {
    if(m_desc_name_to_slot_map.contains(desc_name)) return VulkanDescriptor::NULL_PTR_DESC;
    return getDescriptor(m_desc_name_to_slot_map.at(desc_name));
}

const std::shared_ptr<VulkanDescriptor>& RenderNode::getDescriptorByLayoutName(const std::string& desc_lyout_bind_name) const {
    if(m_desc_layout_name_to_slot_map.contains(desc_lyout_bind_name)) {
        return m_descs.at(m_desc_layout_name_to_slot_map.at(desc_lyout_bind_name));
    }
    return VulkanDescriptor::NULL_PTR_DESC;
}

void RenderNode::setDescriptor(DescriptorSetSlot slot, std::shared_ptr<VulkanDescriptor> desc) {
    for(const auto& [desc_set_layout_binding_name, binding_num] : desc->getBindings()->getBindingMap()) {
        m_desc_layout_name_to_slot_map[desc_set_layout_binding_name] = slot;
    }
    m_desc_name_to_slot_map[desc->getName()] = slot;
    m_descs[slot] = std::move(desc);
}

void RenderNode::add_update_function(const UpdateFunctionName& func_name, UpdateFunctionSigature fn) {
    m_update_functions[func_name] = fn;
}

RenderNode::UpdateFunctionSigature& RenderNode::getUpdateFunction(const UpdateFunctionName& func_name) {
    return m_update_functions[func_name];
}

const std::unordered_map<RenderNode::UpdateFunctionName, RenderNode::UpdateFunctionSigature>& RenderNode::getUpdateFunctionsMap() const {
    return m_update_functions;
}

const std::shared_ptr<RenderResource>& RenderNode::getAttachedResource(const RenderNode::LocalName& attached_as) const {
    if(isReadAttached(attached_as)) {
        return m_read_attached.at(attached_as).resource;
    }

    if(isWrittenAttached(attached_as)) {
        return m_written_attached.at(attached_as).resource;
    }

    return RenderResource::ROSOURCE_NULL_PTR;
}

std::shared_ptr<VulkanImageBuffer> RenderNode::getAttachedImageResource(const RenderNode::LocalName& attached_as) const {
    if(isReadAttached(attached_as)) {
        return getReadAttachedImageResource(attached_as);
    }

    if(isWrittenAttached(attached_as)) {
        return getWrittenAttachedImageResource(attached_as);
    }

    return VulkanImageBuffer::IMAGE_BUFFER_NULL_PTR;
}

std::shared_ptr<VulkanImageBuffer> RenderNode::getWrittenAttachedImageResource(const RenderNode::LocalName& name) const {
    if(m_written_attached.contains(name)) {
        return std::dynamic_pointer_cast<VulkanImageBuffer>(m_written_attached.at(name).resource);
    }
    return VulkanImageBuffer::IMAGE_BUFFER_NULL_PTR;
}

std::shared_ptr<VulkanImageBuffer> RenderNode::getReadAttachedImageResource(const RenderNode::LocalName& name) const {
    if(m_read_attached.contains(name)) {
        return std::dynamic_pointer_cast<VulkanImageBuffer>(m_read_attached.at(name).resource);
    }
    return VulkanImageBuffer::IMAGE_BUFFER_NULL_PTR;
}

std::shared_ptr<VulkanBuffer> RenderNode::getAttachedBufferResource(const RenderNode::LocalName& attached_as) const {
    if(isReadAttached(attached_as)) {
        return getReadAttachedBufferResource(attached_as);
    }

    if(isWrittenAttached(attached_as)) {
        return getWrittenAttachedBufferResource(attached_as);
    }

    return VulkanBuffer::BUFFER_NULL_PTR;
}

std::shared_ptr<VulkanBuffer> RenderNode::getWrittenAttachedBufferResource(const RenderNode::LocalName& name) const {
    if(m_written_attached.contains(name)) {
        return std::dynamic_pointer_cast<VulkanBuffer>(m_written_attached.at(name).resource);
    }
    return VulkanBuffer::BUFFER_NULL_PTR;
}

std::shared_ptr<VulkanBuffer> RenderNode::getReadAttachedBufferResource(const RenderNode::LocalName& name) const {
    if(m_read_attached.contains(name)) {
        return std::dynamic_pointer_cast<VulkanBuffer>(m_read_attached.at(name).resource);
    }
    return VulkanBuffer::BUFFER_NULL_PTR;
}

void RenderNode::setExecutionBypass(bool bypass) {
    m_bypass_execution = bypass;
}

bool RenderNode::getExecutionBypass() const {
    return m_bypass_execution;
}

void RenderNode::setExecutionOrder(size_t order) {
    m_execution_order = order;
}

size_t RenderNode::getExecutionOrder() const {
    return m_execution_order;
}

unsigned RenderNode::getFrameNumber() const {
    return m_frame_index;
}

const std::string& RenderNode::getRenderNodeName() const {
    return m_render_node_name;
}

bool RenderNode::isDirtyRead() const {
    return m_dirty_read_dependency;
}

bool RenderNode::isDirtyWrite() const {
    return m_dirty_write_dependency;
}

void RenderNode::setDirtyRead(bool dirty) {
    m_dirty_read_dependency = dirty;
}

void RenderNode::setDirtyWrite(bool dirty) {
    m_dirty_write_dependency = dirty;
}