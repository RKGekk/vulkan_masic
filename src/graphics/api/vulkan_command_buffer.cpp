#include "vulkan_command_buffer.h"

#include <iterator>

#include "../../application.h"
#include "vulkan_fence_manager.h"
#include "vulkan_semaphores_manager.h"
#include "vulkan_fence.h"
#include "vulkan_semaphore.h"
#include "vulkan_command_manager.h"
#include "../vulkan_renderer.h"
#include "../../tools/string_tools.h"

const std::shared_ptr<CommandBatch> CommandBatch::NO_COMMAND = nullptr;

CommandBatch::CommandBatch(VkDevice device, std::string name) : m_device(device), m_name(name) {
    m_cmd_mgr = Application::Get().GetRenderer().getCommandManager();
}

bool CommandBatch::init(std::vector<VkCommandBuffer> command_buffers, std::shared_ptr<CommandBatchInfo> batch_info) {
    m_batch_info = std::move(batch_info);
    m_command_buffers = std::move(command_buffers);
    // if(m_batch_info->command_level == VK_COMMAND_BUFFER_LEVEL_PRIMARY) {
    //     m_wait_info = std::make_shared<VulkanCommandManager::BatchWaitInfo>();
    //     m_wait_info->init(batch_info->frame_id, m_name);
    // }
    return true;
}

bool CommandBatch::init(size_t count, std::shared_ptr<CommandBatchInfo> batch_info) {
    using namespace std::literals;

    m_batch_info = std::move(batch_info);
    m_command_buffers.resize(count);

    m_allocate_info = {};
    m_allocate_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    m_allocate_info.commandPool = m_batch_info->command_pool;
    m_allocate_info.level = m_batch_info->command_level;
    m_allocate_info.commandBufferCount = static_cast<uint32_t>(count);

	VkResult result = vkAllocateCommandBuffers(m_device, &m_allocate_info, m_command_buffers.data());
    if(result != VK_SUCCESS) {
        throw std::runtime_error("failed to allocate command buffers!");
    }

#ifndef NDEBUG
    std::string pt_str = getPoolTypeEnumStr(m_batch_info->pool_type);
    std::string cmd_lvl_str = getCommandBufferLevelStr(m_batch_info->command_level);
    for (size_t i = 0u; i < count; ++i) {
        std::string cmd_buff_name = "command_buffer_"s
                                  + cmd_lvl_str
                                  + "_"s
                                  + m_name
                                  + "_"s 
                                  + pt_str 
                                  + "("s
                                  + std::to_string(m_batch_info->frame_id)
                                  + ","s
                                  + std::to_string(m_batch_info->thread_id)
                                  + ")"s
                                  + "_ct"s
                                  + std::to_string(i);
        auto vkSetDebugUtilsObjectNameEXT = (PFN_vkSetDebugUtilsObjectNameEXT)vkGetInstanceProcAddr(Application::GetInstance().getInstance(), "vkSetDebugUtilsObjectNameEXT");
        VkDebugUtilsObjectNameInfoEXT name_info = {};
        name_info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT;
        name_info.objectType = VK_OBJECT_TYPE_COMMAND_BUFFER;
        name_info.objectHandle = (uint64_t)m_command_buffers[i];
        name_info.pObjectName = cmd_buff_name.c_str();

        vkSetDebugUtilsObjectNameEXT(m_device, &name_info);
    }
#endif

    // if(m_batch_info->command_level == VK_COMMAND_BUFFER_LEVEL_PRIMARY) {
    //     m_wait_info = std::make_shared<VulkanCommandManager::BatchWaitInfo>();
    //     m_wait_info->init(batch_info->frame_id, m_name);
    // }

    return true;
}

void CommandBatch::destroy() {}

VkCommandBuffer CommandBatch::getCommandBufer(size_t index) const {
    return m_command_buffers[index];
}

const VkCommandBuffer* CommandBatch::getCommandBuferPtr(size_t index) const {
    return &m_command_buffers[index];
}

size_t CommandBatch::getCommandBuferCount() const {
    return m_command_buffers.size();
}

const std::vector<VkCommandBuffer>& CommandBatch::getCommandBufers() const {
    return m_command_buffers;
}

const std::vector<std::shared_ptr<RenderResource>>& CommandBatch::getResources() const {
    return m_resources;
}

const std::shared_ptr<CommandBatch::CommandBatchInfo>& CommandBatch::getCommandBatchInfo() const {
    return m_batch_info;
}

// const std::shared_ptr<CommandBatch::BatchWaitInfo>& CommandBatch::getWaitInfo() const {
//     return m_wait_info;
// }

const VkCommandBufferAllocateInfo& CommandBatch::getAllocateInfo() const {
    return m_allocate_info;
}

void CommandBatch::addResource(std::shared_ptr<RenderResource> resource) {
    m_resources.push_back(std::move(resource));
}

void CommandBatch::addCommandBufer(VkCommandBuffer command_buffer) {
    m_command_buffers.push_back(command_buffer);
}

void CommandBatch::addCommandBufer(std::vector<VkCommandBuffer> command_buffers) {
    m_command_buffers.insert(
        m_command_buffers.end(),
        std::make_move_iterator(command_buffers.begin()),
        std::make_move_iterator(command_buffers.end())
    );
}

// void CommandBatch::addWaitForSemaphore(VkSemaphore semaphore, VkPipelineStageFlags stage) {
//     m_wait_info->wait_for_semaphores.push_back(semaphore);
//     m_wait_info->wait_for_stages.push_back(stage);
// }

// void CommandBatch::setSignalFence(VkFence fence) {
//     m_wait_info->signal_fence = fence;
// }

// void CommandBatch::addSignalSemaphore(VkSemaphore semaphore) {
//     m_wait_info->signal_semaphores.push_back(semaphore);
// }

void CommandBatch::beginCommandBuffer(VkCommandBufferBeginInfo* p_begin_info, VkCommandBufferUsageFlags usage_flags, size_t index) const {
    m_cmd_mgr->setCommandPoolDirty(m_batch_info->command_level, m_batch_info->frame_id, m_batch_info->thread_id);

    if (p_begin_info) {
        if(index == SELECT_ALL_BUFFERS) {
            size_t sz = m_command_buffers.size();
            for (size_t i = 0u; i < sz; ++i) {
                VkResult result = vkBeginCommandBuffer(m_command_buffers[i], p_begin_info);
		        if(result != VK_SUCCESS) {
                    throw std::runtime_error("failed to begin recording commandbuffer!");
                }
            }
        }
        else {
            VkResult result = vkBeginCommandBuffer(m_command_buffers[index], p_begin_info);
		    if(result != VK_SUCCESS) {
                throw std::runtime_error("failed to begin recording commandbuffer!");
            }
        }
		return;
	}

    if(m_batch_info->command_level == VK_COMMAND_BUFFER_LEVEL_SECONDARY) return;

    VkCommandBufferBeginInfo begin_info = {};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.pNext = nullptr;
    begin_info.flags = usage_flags | m_batch_info->usage_flags;
    begin_info.pInheritanceInfo = NULL;

    if(index == SELECT_ALL_BUFFERS) {
        size_t sz = m_command_buffers.size();
        for (size_t i = 0u; i < sz; ++i) {
            VkResult result = vkBeginCommandBuffer(m_command_buffers[i], &begin_info);
            if(result != VK_SUCCESS) {
               throw std::runtime_error("failed to begin recording commandbuffer!");
            }
        }
    }
    else {
        VkResult result = vkBeginCommandBuffer(m_command_buffers[index], &begin_info);
        if(result != VK_SUCCESS) {
            throw std::runtime_error("failed to begin recording commandbuffer!");
        }
    }
}

void CommandBatch::endCommandBuffer(size_t index) const {
    if(index == SELECT_ALL_BUFFERS) {
        size_t sz = m_command_buffers.size();
        for (size_t i = 0u; i < sz; ++i) {
            VkResult result = vkEndCommandBuffer(m_command_buffers[i]);
	        if(result != VK_SUCCESS) {
                throw std::runtime_error("failed to record command buffer!");
            }
        }
    }
    else {
	    VkResult result = vkEndCommandBuffer(m_command_buffers[index]);
	    if(result != VK_SUCCESS) {
            throw std::runtime_error("failed to record command buffer!");
        }
    }
}

PoolTypeEnum CommandBatch::getPoolType() const {
    return m_batch_info->pool_type;
}

const uint32_t CommandBatch::getFamilyIndex() const {
    return m_batch_info->family_index;
}

const std::string& CommandBatch::getName() const {
    return m_name;
}

void CommandBatch::reset(size_t index, VkCommandBufferResetFlags flags) {
    if(index == SELECT_ALL_BUFFERS) {
        for(VkCommandBuffer buffer : m_command_buffers) {
            vkResetCommandBuffer(buffer, flags);
            //vkResetCommandBuffer(buffer, VK_COMMAND_BUFFER_RESET_RELEASE_RESOURCES_BIT);
        }
    }
    else {
        vkResetCommandBuffer(m_command_buffers.at(index), flags);
    }
    m_resources.clear();
}