#include "vulkan_resources_manager.h"

#include "vulkan_device.h"
#include "vulkan_image_buffer.h"
#include "vulkan_buffer.h"
#include "vulkan_format_manager.h"
#include "vulkan_sampler.h"
#include "../pod/image_buffer_config.h"
#include "../pod/buffer_config.h"
#include "../pod/framebuffer_config.h"
#include "vulkan_buffer.h"
#include "vulkan_image_buffer.h"
#include "vulkan_swapchain.h"
#include "vulkan_framebuffer.h"
#include "../../window_surface.h"
#include "../pod/push_constant_config.h"
#include "vulkan_push_constant.h"
#include "vulkan_render_pass.h"
#include "cpu_resource.h"

#include "../../tools/string_tools.h"

#include <utility>

VulkanResourcesManager::VulkanResourcesManager(std::shared_ptr<VulkanDevice> device, std::shared_ptr<VulkanFormatManager> format_manager) : m_device(std::move(device)), m_format_manager(std::move(format_manager)) {}

bool VulkanResourcesManager::init(const std::shared_ptr<WindowSurface>& window, const std::string& rg_file_path) {
    pugi::xml_document xml_doc;
	pugi::xml_parse_result parse_res = xml_doc.load_file(rg_file_path.c_str());
	if (!parse_res) { return false;	}

	pugi::xml_node root_node = xml_doc.root();
	if (!root_node) { return false; }
	root_node = root_node.child("RenderGraph");

    pugi::xml_node type_of_resources_node = root_node.child("TypeOfResources");
	if (!type_of_resources_node) return false;
    
	for (pugi::xml_node resource_type_node = type_of_resources_node.first_child(); resource_type_node; resource_type_node = resource_type_node.next_sibling()) {
		std::string name = resource_type_node.attribute("name").as_string();

	    if (pugi::xml_node image_buffer_node = resource_type_node.child("ImageBuffer")) {
			std::shared_ptr<ImageBufferConfig> image_buffer_config_ptr = std::make_shared<ImageBufferConfig>();
			image_buffer_config_ptr->init(m_device, name, image_buffer_node, m_format_manager);
			m_image_buffer_config_map[name] = std::move(image_buffer_config_ptr);
		}
		else if(pugi::xml_node buffer_node = resource_type_node.child("Buffer")) {
			std::shared_ptr<BufferConfig> buffer_config_ptr = std::make_shared<BufferConfig>();
			buffer_config_ptr->init(m_device, name, buffer_node, m_format_manager);
			m_buffer_config_map[name] = std::move(buffer_config_ptr);
		}
		else if(pugi::xml_node push_constant_node = resource_type_node.child("PushConstant")) {
			std::shared_ptr<PushConstantConfig> push_constant_config_ptr = std::make_shared<PushConstantConfig>();
			push_constant_config_ptr->init(name, push_constant_node);
			m_push_constant_config_map[name] = std::move(push_constant_config_ptr);
		}
	}

	pugi::xml_node framebuffers_node = root_node.child("Framebuffers");
	if (!framebuffers_node) return false;

	SwapchainSupportDetails swapchain_support_details = VulkanSwapChain::querySwapChainSupport(m_device->getDeviceAbilities().physical_device, m_device->getSurface());
    
	for (pugi::xml_node framebuffer_node = framebuffers_node.first_child(); framebuffer_node; framebuffer_node = framebuffer_node.next_sibling()) {
		std::string name = framebuffer_node.attribute("name").as_string();

		std::shared_ptr<FramebufferConfig> frame_buffer_config_ptr = std::make_shared<FramebufferConfig>();
		frame_buffer_config_ptr->init(window, swapchain_support_details, framebuffer_node);
		m_framebuffer_config_map[name] = std::move(frame_buffer_config_ptr);
	}

    return true;
}

void VulkanResourcesManager::destroy() {
	for (auto&[image_cfg_name, image_cfg] : m_image_buffer_config_map) {
		image_cfg->destroy();
	}
	for (auto&[image_name, image] : m_image_map) {
		image->destroy();
	}
	for (auto&[buffer_cfg_name, buffer_cfg] : m_buffer_config_map) {
		buffer_cfg->destroy();
	}
	for (auto&[buffer_name, buffer] : m_buffer_map) {
		buffer->destroy();
	}
}

std::shared_ptr<VulkanImageBuffer> VulkanResourcesManager::create_image(VkImage vk_image, std::string image_name, std::string resource_type_name) {
	if(m_image_map.contains(image_name)) return m_image_map[image_name];

	std::shared_ptr<ImageBufferConfig> image_config_template = m_image_buffer_config_map.at(resource_type_name);
	std::string image_buffer_config_name = resource_type_name + "_"s + get_uuid();
	std::shared_ptr<ImageBufferConfig> image_buffer_config = image_config_template->makeInstance(image_buffer_config_name);

	std::shared_ptr<VulkanImageBuffer> image = std::make_shared<VulkanImageBuffer>(m_device, image_name);
	image->init(vk_image, std::move(image_buffer_config));

	m_image_map[image_name] = image;
	//m_image_buffer_config_map[image_buffer_config_name] = std::move(image_buffer_config);

	return image;
}

std::shared_ptr<VulkanImageBuffer> VulkanResourcesManager::create_image(VkImage vk_image, VkExtent2D extent, std::string image_name, std::string resource_type_name) {
	using namespace std::literals;

	if(m_image_map.contains(image_name)) return m_image_map[image_name];

	std::shared_ptr<ImageBufferConfig> image_config_template = m_image_buffer_config_map.at(resource_type_name);
	std::string image_buffer_config_name = resource_type_name + "_"s + get_uuid();
	std::shared_ptr<ImageBufferConfig> image_buffer_config = image_config_template->makeInstance(image_buffer_config_name);

	std::shared_ptr<VulkanImageBuffer> image = std::make_shared<VulkanImageBuffer>(m_device, image_name);
	image->init(vk_image, image_buffer_config);

	m_image_map[image_name] = image;
	m_image_buffer_config_map[image_buffer_config_name] = std::move(image_buffer_config);

	return image;
}

std::shared_ptr<VulkanImageBuffer> VulkanResourcesManager::create_image(const std::string& path_to_file, std::shared_ptr<CommandBatch>& cpy_cmd) {
	if(m_image_map.contains(path_to_file)) return m_image_map[path_to_file];

	std::shared_ptr<ImageBufferConfig> image_config_template = m_image_buffer_config_map.at("basic_image_resource"s);
	std::shared_ptr<VulkanImageBuffer> image = std::make_shared<VulkanImageBuffer>(m_device, path_to_file);
	image->init(cpy_cmd, image_config_template, path_to_file);

	m_image_map[path_to_file] = image;
	m_image_buffer_config_map[image->getImageConfig()->getName()] = image->getImageConfig();

	return image;
}

std::shared_ptr<VulkanImageBuffer> VulkanResourcesManager::create_image(const std::vector<std::string>& layer_files, std::shared_ptr<CommandBatch>& cpy_cmd) {
	if(m_image_map.contains(layer_files[0])) return m_image_map[layer_files[0]];

	std::shared_ptr<ImageBufferConfig> image_config_template = m_image_buffer_config_map.at("cubemap_basic_resource"s);
	std::shared_ptr<VulkanImageBuffer> image = std::make_shared<VulkanImageBuffer>(m_device, layer_files[0]);
	image->init(cpy_cmd, std::move(image_config_template), layer_files);

	m_image_map[layer_files[0]] = image;
	m_image_buffer_config_map[image->getImageConfig()->getName()] = image->getImageConfig();

	return image;
}

std::shared_ptr<VulkanImageBuffer> VulkanResourcesManager::create_image(std::shared_ptr<CpuResource> cpu_resource, std::shared_ptr<CommandBatch>& cpy_cmd, VkExtent2D extent, std::string image_name, std::string resource_type_name) {
	if(m_image_map.contains(image_name)) return m_image_map[image_name];

	std::shared_ptr<ImageBufferConfig> image_config_template = m_image_buffer_config_map.at(resource_type_name);
	std::string image_buffer_config_name = resource_type_name + "_"s + get_uuid();
	std::shared_ptr<ImageBufferConfig> image_buffer_config = image_config_template->makeInstance(image_buffer_config_name, extent);

	std::shared_ptr<VulkanImageBuffer> image = std::make_shared<VulkanImageBuffer>(m_device, image_name);
	image->init(cpy_cmd, {std::move(cpu_resource)}, image_buffer_config);

	m_image_map[image_name] = image;
	//m_image_buffer_config_map[image_buffer_config_name] = std::move(image_buffer_config);

	return image;
}

std::shared_ptr<VulkanImageBuffer> VulkanResourcesManager::create_image(std::string image_name, std::string resource_type_name) {
	if(m_image_map.contains(image_name)) return m_image_map[image_name];

	std::shared_ptr<ImageBufferConfig> image_config_template = m_image_buffer_config_map.at(resource_type_name);
	std::string image_buffer_config_name = resource_type_name + "_"s + get_uuid();
	std::shared_ptr<ImageBufferConfig> image_buffer_config = image_config_template->makeInstance(image_buffer_config_name);

	std::shared_ptr<VulkanImageBuffer> image = std::make_shared<VulkanImageBuffer>(m_device, image_name);
	//image->init(image_buffer_config);
	image->init(std::move(image_buffer_config));

	m_image_map[image_name] = image;
	//m_image_buffer_config_map[image_buffer_config_name] = std::move(image_buffer_config);

	return image;
}

void VulkanResourcesManager::delete_image(const std::string& image_name) {
	m_image_map[image_name]->destroy();
	m_image_map.erase(image_name);
}

void VulkanResourcesManager::delete_image(std::shared_ptr<VulkanImageBuffer> image_ptr) {
	for (auto&[image_name, image] : m_image_map) {
		if(image == image_ptr) {
			image->destroy();
			m_image_map.erase(image_name);
			return;
		}
	}
}

std::shared_ptr<VulkanBuffer> VulkanResourcesManager::create_buffer(std::string buffer_name, std::string resource_type_name, VkDeviceSize buffer_size) {
	using namespace std::literals;

	const std::shared_ptr<BufferConfig>& buffer_config_template = m_buffer_config_map.at(resource_type_name);
	//std::shared_ptr<BufferConfig> buffer_config = buffer_config_template->makeInstance(buffer_name + "_"s + resource_type_name, buffer_size);

	std::shared_ptr<BufferConfig> buffer_config;
	if(buffer_config_template->isSizeDeffered()) {
		buffer_config = buffer_config_template->makeInstance(buffer_name + "_"s + resource_type_name, buffer_size);
	}
	else {
		buffer_config = buffer_config_template->makeInstance(buffer_name + "_"s + resource_type_name, buffer_config_template->getBufferInfo().size);
	}

	std::shared_ptr<VulkanBuffer> buffer = std::make_shared<VulkanBuffer>(m_device, buffer_name);
	buffer->init(std::move(buffer_config));

	m_buffer_map[buffer_name] = buffer;

	return buffer;
}

std::shared_ptr<VulkanBuffer> VulkanResourcesManager::create_buffer(std::string buffer_name, std::string resource_type_name, std::shared_ptr<CpuResource> cpu_resource, const std::shared_ptr<CommandBatch>& cpy_cmd) {
    using namespace std::literals;

	const std::shared_ptr<BufferConfig>& buffer_config_template = m_buffer_config_map.at(resource_type_name);

	std::shared_ptr<BufferConfig> buffer_config;
	if(buffer_config_template->isSizeDeffered()) {
		buffer_config = buffer_config_template->makeInstance(buffer_name + "_"s + resource_type_name, cpu_resource->getSize());
	}
	else {
		buffer_config = buffer_config_template->makeInstance(buffer_name + "_"s + resource_type_name, buffer_config_template->getBufferInfo().size);
	}

	std::shared_ptr<VulkanBuffer> buffer = std::make_shared<VulkanBuffer>(m_device, buffer_name);
    buffer->init(std::move(buffer_config));
	const void* vertices_data = cpu_resource->getData().data();
    buffer->update(cpy_cmd, vertices_data, cpu_resource->getData().size());
    cpy_cmd->addResource(std::move(cpu_resource));

	m_buffer_map[buffer_name] = buffer;

	return buffer;
}

void VulkanResourcesManager::delete_buffer(const std::string& buffer_name) {
	m_buffer_map[buffer_name]->destroy();
	m_buffer_map.erase(buffer_name);
}

void VulkanResourcesManager::delete_buffer(std::shared_ptr<VulkanBuffer> buffer_ptr) {
	for (auto&[buffer_name, buffer] : m_buffer_map) {
		if(buffer == buffer_ptr) {
			buffer->destroy();
			m_buffer_map.erase(buffer_name);
			return;
		}
	}
}

std::shared_ptr<VulkanPushConstant> VulkanResourcesManager::create_push_constant(std::string resource_type_name) {
	using namespace std::literals;

	const std::shared_ptr<PushConstantConfig>& const_config_template = m_push_constant_config_map.at(resource_type_name);
	std::shared_ptr<PushConstantConfig> const_config = const_config_template->makeInstance(resource_type_name + "_"s + get_uuid());

	std::shared_ptr<VulkanPushConstant> push_constant = std::make_shared<VulkanPushConstant>(m_device);
	push_constant->init(std::move(const_config));

	return push_constant;
}

std::shared_ptr<VulkanPushConstant> VulkanResourcesManager::create_push_constant(std::string const_name, std::string resource_type_name) {
	using namespace std::literals;

	const std::shared_ptr<PushConstantConfig>& const_config_template = m_push_constant_config_map.at(resource_type_name);
	//std::shared_ptr<PushConstantConfig> const_config = const_config_template->makeInstance(const_name + "_"s + resource_type_name);
	
	std::shared_ptr<VulkanPushConstant> push_constant = std::make_shared<VulkanPushConstant>(m_device, const_name);
	//push_constant->init(std::move(const_config));
	push_constant->init(const_config_template);

	m_push_constant_map[const_name] = push_constant;

	return push_constant;
}

void VulkanResourcesManager::detete_push_buffer(const std::string& const_name) {
	m_push_constant_map[const_name]->destroy();
	m_push_constant_map.erase(const_name);
}

void VulkanResourcesManager::delete_push_buffer(std::shared_ptr<VulkanPushConstant> const_ptr) {
	for (auto&[const_name, push_const] : m_push_constant_map) {
		if(push_const == const_ptr) {
			push_const->destroy();
			m_buffer_map.erase(const_name);
			return;
		}
	}
}

std::shared_ptr<CpuResource> VulkanResourcesManager::create_cpu_buffer(std::string buffer_name, size_t sz, const void* data) {
	std::shared_ptr<CpuResource> vertex_cpu_buff = std::make_shared<CpuResource>(std::move(buffer_name));
	vertex_cpu_buff->init(sz, data);

	return vertex_cpu_buff;
}

const std::shared_ptr<VulkanImageBuffer>& VulkanResourcesManager::getImageResource(const std::string& resource_global_name) const {
	return m_image_map.at(resource_global_name);
}

const std::shared_ptr<VulkanBuffer>& VulkanResourcesManager::getBufferResource(const std::string& resource_global_name) const {
	return m_buffer_map.at(resource_global_name);
}

const std::shared_ptr<VulkanPushConstant>& VulkanResourcesManager::getPushConstantResource(const std::string& resource_global_name) const {
	return m_push_constant_map.at(resource_global_name);
}

std::shared_ptr<RenderResource> VulkanResourcesManager::getResource(const std::string& resource_global_name) {
	if(m_image_map.contains(resource_global_name)) {
		return m_image_map[resource_global_name];
	}
	else if(m_buffer_map.contains(resource_global_name)) {
		return m_buffer_map[resource_global_name];
	}
	else if(m_push_constant_map.contains(resource_global_name)) {
		return m_push_constant_map[resource_global_name];
	}
	return nullptr;
}

bool VulkanResourcesManager::hasResource(const std::string& resource_global_name) const {
	if(m_image_map.contains(resource_global_name) || m_buffer_map.contains(resource_global_name) || m_push_constant_map.contains(resource_global_name)) {
		return true;
	}
	return false;
}

const std::shared_ptr<ImageBufferConfig>& VulkanResourcesManager::getImageBufferConfigTemplate(const std::string& template_name) const {
	return m_image_buffer_config_map.at(template_name);
}

const std::shared_ptr<BufferConfig>& VulkanResourcesManager::getBufferConfigTemplate(const std::string& template_name) const {
	return m_buffer_config_map.at(template_name);
}

const std::shared_ptr<PushConstantConfig>& VulkanResourcesManager::getPushConstantConfigTemplate(const std::string& template_name) const {
	return m_push_constant_config_map.at(template_name);
}

const std::shared_ptr<FramebufferConfig>& VulkanResourcesManager::getFramebufferConfig(const std::string& framebuffer_cfg_name) const {
	return m_framebuffer_config_map.at(framebuffer_cfg_name);
}

std::shared_ptr<VulkanFramebuffer> VulkanResourcesManager::create_frame_buffer(const std::function<const std::shared_ptr<RenderResource>&(const std::string&)>& attach_map, std::shared_ptr<VulkanRenderPass> render_pass_ptr, std::string framebuffer_name, std::string framebuffer_type_name) {
	if(m_framebuffer_buffer_map.contains(framebuffer_name)) return m_framebuffer_buffer_map[framebuffer_name];

	std::shared_ptr<VulkanFramebuffer> frame_buffer = std::make_shared<VulkanFramebuffer>(m_device, framebuffer_name);
	std::shared_ptr<FramebufferConfig> fb_config_template = m_framebuffer_config_map.at(framebuffer_type_name);
	frame_buffer->init(std::move(fb_config_template), std::move(render_pass_ptr), attach_map);

	m_framebuffer_buffer_map[framebuffer_name] = frame_buffer;

	return frame_buffer;
}

const std::shared_ptr<VulkanFramebuffer>& VulkanResourcesManager::get_frame_buffer(const std::string& fb_global_name) const {
	return m_framebuffer_buffer_map.at(fb_global_name);
}