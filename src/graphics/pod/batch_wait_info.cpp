#include "batch_wait_info.h"

#include "../api/vulkan_semaphore.h"
#include "../api/vulkan_fence.h"
#include "../api/vulkan_fence_manager.h"
#include "../api/vulkan_semaphores_manager.h"
#include "../../application.h"
#include "../vulkan_renderer.h"

BatchWaitInfo::BatchWaitInfo(unsigned image_index, std::string name) : m_image_index(image_index), m_name(std::move(name)) {}

bool BatchWaitInfo::init() {
    Application& app = Application::Get();
    VulkanRenderer& renderer = app.GetRenderer();
    std::shared_ptr<VulkanSemaphoresManager>& semaphore_manager = renderer.getSemaphoreManager();
    std::shared_ptr<VulkanFenceManager>& fence_manager = renderer.getFenceManager();

    m_complete_signal_semaphore = semaphore_manager->getSemaphore(m_name + "_"s + std::to_string(m_image_index) + "_complete_sem");
    m_complete_signal_fence = fence_manager->getFence(m_name + "_"s + std::to_string(m_image_index) + "_complete_fen"s);

    return true;
}

void destroy() {

}

void BatchWaitInfo::begin() {
    if(!m_complete_signal_fence->isFreeForUse()) {
        m_complete_signal_fence->wait();
        m_complete_signal_fence->reset();
    }
    m_wait_for_sem.clear();
    m_wait_for_semaphores.clear();
    m_wait_for_stages.clear();
}

const std::vector<std::shared_ptr<VulkanSemaphore>>& BatchWaitInfo::getWaitSemaphores() const {
    return m_wait_for_sem;
}
    
void BatchWaitInfo::addWaitSemaphore(std::shared_ptr<VulkanSemaphore> wait_semaphore, VkPipelineStageFlags stage) {
    m_wait_for_semaphores.push_back(wait_semaphore->getSemaphore());
    m_wait_for_stages.push_back(stage);
    m_wait_for_sem.push_back(std::move(wait_semaphore));
}

const std::vector<VkSemaphore>& BatchWaitInfo::getVkWaitSemaphores() const {
    return m_wait_for_semaphores;
}

const std::vector<VkPipelineStageFlags>& BatchWaitInfo::getVkWaitStages() const {
    return m_wait_for_stages;
}

const std::shared_ptr<VulkanSemaphore>& BatchWaitInfo::getCompleteSignalSemaphore() const {
    return m_complete_signal_semaphore;
}

const std::shared_ptr<VulkanFence>& BatchWaitInfo::getCompleteSignalFence() const {
    return m_complete_signal_fence;
}

unsigned BatchWaitInfo::getImageIndex() const {
    return m_image_index;
}

const std::string& BatchWaitInfo::getName() const {
    return m_name;
}