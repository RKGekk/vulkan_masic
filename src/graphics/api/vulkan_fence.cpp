#include "vulkan_fence.h"

#include "vulkan_device.h"
#include "../../application.h"

bool VulkanFence::init(std::shared_ptr<VulkanDevice> device, bool signaled, std::string name) {
    m_device = device;
    m_free_for_use = !signaled;
    m_name = std::move(name);
	
	VkFenceCreateInfo fen_info{};
    fen_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fen_info.flags = signaled ? VK_FENCE_CREATE_SIGNALED_BIT : 0u;
    VkResult result = vkCreateFence(m_device->getDevice(), &fen_info, nullptr, &m_fence);
    if(result != VK_SUCCESS) {
        throw std::runtime_error("failed to create fence!");
    }

#ifndef NDEBUG
    std::string fence_name = "fence_"s + m_name;
    auto vkSetDebugUtilsObjectNameEXT = (PFN_vkSetDebugUtilsObjectNameEXT)vkGetInstanceProcAddr(Application::GetInstance().getInstance(), "vkSetDebugUtilsObjectNameEXT");
    VkDebugUtilsObjectNameInfoEXT name_info = {};
    name_info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT;
    name_info.objectType = VK_OBJECT_TYPE_FENCE;
    name_info.objectHandle = (uint64_t)m_fence;
    name_info.pObjectName = fence_name.c_str();

    vkSetDebugUtilsObjectNameEXT(m_device->getDevice(), &name_info);
#endif    

	return true;
}

void VulkanFence::destroy() {
	vkDestroyFence(m_device->getDevice(), m_fence, nullptr);
}

VkFence VulkanFence::getFence() const {
	return m_fence;
}

const VkFence* VulkanFence::getFencePtr() const {
    return &m_fence;
}

bool VulkanFence::isFreeForUse() const {
    return m_free_for_use;
}

void VulkanFence::setOccupiedState() {
    m_free_for_use = false;
}

void VulkanFence::wait() const {
	
	VkResult result = vkWaitForFences(m_device->getDevice(), 1u, &m_fence, VK_TRUE, UINT64_MAX);
	if(result != VK_SUCCESS) {
    	throw std::runtime_error("Failed to wait for fence!");
    }
}

void VulkanFence::reset() {
    VkResult result = vkResetFences(m_device->getDevice(), 1u, &m_fence);
    if(result != VK_SUCCESS) {
    	throw std::runtime_error("Failed to wait for fence!");
    }
    m_free_for_use = true;
}