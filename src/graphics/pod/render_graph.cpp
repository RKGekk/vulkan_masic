#include "render_graph.h"

#include "../api/vulkan_device.h"
#include "../api/vulkan_pipeline.h"
#include "../api/vulkan_render_pass.h"
#include "../pod/render_pass_config.h"
#include "../api/vulkan_framebuffer.h"
#include "../api/vulkan_resources_manager.h"
#include "../api/vulkan_swapchain.h"
#include "render_node.h"
#include "graphics_render_node_config.h"
#include "graphics_render_node.h"
#include "present_render_node_config.h"
#include "present_render_node.h"
#include "../../application.h"
#include "../../window_surface.h"

#include <pugixml.hpp>

#include <algorithm>
#include <filesystem>

const RenderGraph::RenderNodePtr RenderGraph::NO_RENDER_NODE = nullptr;

bool RenderGraph::init(std::shared_ptr<VulkanDevice> device, const std::shared_ptr<WindowSurface>& window, uint32_t image_index) {
    using namespace std::literals;

    m_device = std::move(device);
    m_sorted = false;
    m_image_index = image_index;

    pugi::xml_document xml_doc;
	pugi::xml_parse_result parse_res = xml_doc.load_file("graphics_pipelines.xml");
	if (!parse_res) { return false;	}

	pugi::xml_node root_node = xml_doc.root();
	if (!root_node) { return false; }
	root_node = root_node.child("RenderGraph");

    pugi::xml_node render_nodes_node = root_node.child("RenderNodes");
	if (!render_nodes_node) return false;

    for (pugi::xml_node render_node = render_nodes_node.first_child(); render_node; render_node = render_node.next_sibling()) {
        std::string render_node_type = render_node.name();
        std::string node_name = render_node.attribute("name").as_string();
        
        if(render_node_type == "GraphicsRenderNode"s) {
            std::shared_ptr<GraphicsRenderNodeConfig> render_node_config = std::make_shared<GraphicsRenderNodeConfig>();
            render_node_config->init(
                m_device,
                window,
                VulkanSwapChain::querySwapChainSupport(m_device->getDeviceAbilities().physical_device, m_device->getSurface()),
                Application::GetRenderer().getResourcesManager(),
                Application::GetRenderer().getPipelinesManager(),
                render_node
            );
            m_graphics_cfg_name_map[node_name] = std::move(render_node_config);
        }
        else if(render_node_type == "PresentRenderNode"s) {
            std::shared_ptr<PresentRenderNodeConfig> present_node_config = std::make_shared<PresentRenderNodeConfig>();
            present_node_config->init(m_device, render_node);
            m_present_cfg_name_map[node_name] = std::move(present_node_config);
        }
    }

    return true;
}

void RenderGraph::destroy() {
    for(const std::shared_ptr<DependencyLevel>& dep : m_dependency_levels) {
        dep->destroy();
    }

    size_t sz = m_render_nodes.size();
    for(size_t i = 0u; i < sz; ++i) {
        RenderNodePtr& render_node = m_render_nodes[i];
        render_node->destroy();
    }
    m_render_nodes.clear();
    m_read_map.clear();
    m_written_map.clear();
    m_adjency_list.clear();
    m_rev_adjency_list.clear();
    m_topologically_sorted_nodes.clear();
    m_render_node_sort_idx.clear();
    m_dependency_levels.clear();
}

bool RenderGraph::hasGraphicsRenderNodeConfig(const std::string& config_name) const {
    return m_graphics_cfg_name_map.contains(config_name);
}

const std::shared_ptr<GraphicsRenderNodeConfig>& RenderGraph::getGraphicsRenderNodeConfig(const std::string& config_name) const {
    return m_graphics_cfg_name_map.at(config_name);
}

std::shared_ptr<GraphicsRenderNodeConfig> RenderGraph::makeGraphicsRenderNodeCfgInstance(const std::string& config_name, const std::string& config_extension) {
    return m_graphics_cfg_name_map.at(config_name)->makeInstance(config_name + config_extension, m_image_index);
}

bool RenderGraph::hasPresentRenderNodeConfig(const std::string& config_name) const {
    return m_present_cfg_name_map.contains(config_name);
}

const std::shared_ptr<PresentRenderNodeConfig>& RenderGraph::getPresentRenderNodeConfig(const std::string& config_name) const {
    return m_present_cfg_name_map.at(config_name);
}

std::shared_ptr<PresentRenderNodeConfig> RenderGraph::makePresentRenderNodeCfgInstance(const std::string& config_name, const std::string& config_extension) {
    return m_present_cfg_name_map.at(config_name)->makeInstance(config_name + config_extension, m_image_index);
}

void RenderGraph::add_pass(std::shared_ptr<RenderNode> render_node) {
    for(const auto&[written_resource_name, written_resource_ptr] : render_node->getWrittenResourcesMap()) {
        m_written_map[written_resource_name].insert(render_node);
    }
    
    for(const auto&[read_resource_name, read_resource_ptr] : render_node->getReadResourcesMap()) {
        m_read_map[read_resource_name].insert(render_node);
    }

    m_render_nodes.push_back(std::move(render_node));
    m_sorted = false;
}

void RenderGraph::topological_sort() {
    if(m_render_nodes.size() == 1u) {
        m_topologically_sorted_nodes.clear();
        m_topologically_sorted_nodes.push_back(m_render_nodes.front());
        m_render_node_sort_idx.clear();
        m_render_node_sort_idx[m_topologically_sorted_nodes.front()] = 0u;
        m_sorted = true;
        return;
    }

    std::unordered_map<RenderNodePtr, int> count_edges_to_node;
    std::unordered_map<RenderNodePtr, int> count_edges_from_node;

    for(const RenderNodePtr& render_node : m_render_nodes) {
        if(!count_edges_to_node.contains(render_node)) {
            count_edges_to_node[render_node] = 0;
        }
        if(!count_edges_from_node.contains(render_node)) {
            count_edges_from_node[render_node] = 0;
        }
        for(const auto&[written_resource_name, written_resource_ptr] : render_node->getWrittenResourcesMap()) {
            if(!m_read_map.contains(written_resource_name)) continue;
            for(const RenderNodePtr& reader_node : m_read_map.at(written_resource_name)) {
                m_adjency_list[render_node].insert(reader_node);
                m_rev_adjency_list[reader_node].insert(render_node);
                count_edges_to_node[reader_node]++;
                count_edges_from_node[render_node]++;
            }
        }
        // for(const auto&[written_resource_name, written_resource_ptr] : render_node->getWrittenResourcesMap()) {
        //     if(!m_read_map.contains(written_resource_name)) continue;
        //     for(const RenderNodePtr& reader_node : m_read_map.at(written_resource_name)) {
        //         m_adjency_list[render_node].insert(reader_node);
        //         m_rev_adjency_list[reader_node].insert(render_node);
        //         count_edges_to_node[reader_node]++;
        //         count_edges_from_node[render_node]++;
        //     }
        // }
        // for(const auto&[read_resource_name, read_resource_ptr] : render_node->getReadResourcesMap()) {
        //     if(!m_written_map.contains(read_resource_name)) continue;
        //     for(const RenderNodePtr& write_node : m_written_map.at(read_resource_name)) {
        //         m_adjency_list[write_node].insert(render_node);
        //         m_rev_adjency_list[render_node].insert(write_node);
        //     }
        // }
    }

    if(m_adjency_list.size() == 0u) {
        m_topologically_sorted_nodes.clear();
        m_topologically_sorted_nodes.insert(m_topologically_sorted_nodes.end(), m_render_nodes.begin(), m_render_nodes.end());
        m_render_node_sort_idx.clear();
        for(size_t i = 0; i < m_topologically_sorted_nodes.size(); ++i) {
            const RenderNodePtr& render_node = m_topologically_sorted_nodes.at(i);
            m_render_node_sort_idx[render_node] = i;
        }
        m_sorted = true;
        return;
    }

    m_topologically_sorted_nodes.clear();
    m_render_node_sort_idx.clear();
    m_topologically_sorted_nodes.reserve(m_render_nodes.size());

    std::stack<std::pair<RenderNodePtr, bool>> stack;
    for (const auto&[node_ptr, ct] : count_edges_from_node) {
        if (!ct) {
            stack.push({ node_ptr, false });
        }
    }

    std::unordered_set<RenderNodePtr> visited_set;
    visited_set.reserve(m_render_nodes.size());

    while (stack.size()) {
        auto [node_ptr, is_processed] = stack.top();
        stack.pop();

        if (is_processed) {
            m_topologically_sorted_nodes.push_back(node_ptr);
            continue;
        }

        if (!visited_set.count(node_ptr)) {
            visited_set.insert(node_ptr);
            stack.push({node_ptr, true});

            if(m_rev_adjency_list.contains(node_ptr)){
                std::for_each(
                    m_rev_adjency_list.at(node_ptr).begin(),
                    m_rev_adjency_list.at(node_ptr).end(),
                    [&stack, &visited_set]
                    (const RenderNodePtr& new_node_ptr) {
                        if (!visited_set.count(new_node_ptr)) {
                            stack.push({ new_node_ptr, false });
                        }
                    }
                );
            }
        }
    }

    std::reverse(m_topologically_sorted_nodes.begin(), m_topologically_sorted_nodes.end());
    for(size_t i = 0u; i < m_topologically_sorted_nodes.size(); ++i) {
        const RenderNodePtr& render_node = m_topologically_sorted_nodes.at(i);
        m_render_node_sort_idx[render_node] = i;
    }

    m_sorted = true;
}

void RenderGraph::build_dependency_levels() {
    m_dependency_levels.clear();

    std::unordered_map<RenderNodePtr, int> node_dist_to_start;
    for (const RenderNodePtr& node_ptr : m_topologically_sorted_nodes) {
        node_dist_to_start[node_ptr] = 0;
    }

    int dependency_level_count = 0;

    for (RenderNodeList::iterator it = m_topologically_sorted_nodes.begin(); it != m_topologically_sorted_nodes.end(); ++it) {
        const RenderNodePtr& node_ptr = *it;
        int max_neighbor_dist = -1;

        if(!m_rev_adjency_list.contains(node_ptr)) continue;
        for (const RenderNodePtr& adj_node_ptr : m_rev_adjency_list.at(node_ptr)) {
            max_neighbor_dist = std::max(max_neighbor_dist, node_dist_to_start[adj_node_ptr]);
        }

        if (max_neighbor_dist != -1) {
            node_dist_to_start[node_ptr] = 1 + max_neighbor_dist;
            dependency_level_count = std::max(1 + max_neighbor_dist, dependency_level_count);
        }
    }

    int max_lvl = dependency_level_count + 1;
    m_dependency_levels.resize(max_lvl);
    for (int level = 0; level < max_lvl; ++level) {
        std::shared_ptr<DependencyLevel> dependency_level = std::make_shared<DependencyLevel>(level, m_image_index);
        m_dependency_levels[level] = std::move(dependency_level);
    }

    for (const auto&[node_ptr, level] : node_dist_to_start) {
        m_dependency_levels[level]->addNode(node_ptr);
        m_render_node_dependency_level[node_ptr] = level;
    }
    if(m_topologically_sorted_nodes.size() <= 1u) return;

    RenderNodeList new_topologically_sorted_nodes;
    new_topologically_sorted_nodes.reserve(m_topologically_sorted_nodes.size());
    for(const std::shared_ptr<DependencyLevel>& dependency_level : m_dependency_levels) {
        for (const auto&[rp_order, fb_set] : dependency_level->getOrderToFBmap()) {
            for(const std::shared_ptr<VulkanFramebuffer>& fb : fb_set) {
                for(const auto& pipeline : dependency_level->getFBtoPipelineMap().at(fb)) {
                    for(const std::shared_ptr<GraphicsRenderNode>& graphics_node : dependency_level->getPipelineToNodeMap().at(pipeline)) {
                        new_topologically_sorted_nodes.push_back(graphics_node);
                    }
                }
            }
        }
        for (const auto& compute_node : dependency_level->getComputeNodes()) {
            new_topologically_sorted_nodes.push_back(compute_node);
        }
        for(const std::shared_ptr<PresentRenderNode>& present_node : dependency_level->getPresentNodes()) {
            new_topologically_sorted_nodes.push_back(present_node);
        }
    }

    std::reverse(new_topologically_sorted_nodes.begin(), new_topologically_sorted_nodes.end());
    std::swap(m_topologically_sorted_nodes, new_topologically_sorted_nodes);
    for(size_t i = 0; i < m_topologically_sorted_nodes.size(); ++i) {
        const RenderNodePtr& render_node = m_topologically_sorted_nodes.at(i);
        m_render_node_sort_idx[render_node] = i;
    }

    // for (int level = 0; level < (dependency_level_count + 1); ++level) {
    //     m_dependency_levels[level]->sortPipelineNodes();
    // }
}

const RenderGraph::RenderNodeList& RenderGraph::getTopologicallySortedNodes() {
    if(!m_sorted) {
        topological_sort();
        build_dependency_levels();
    }
    return m_topologically_sorted_nodes;
}

const RenderGraph::RenderNodePtr& RenderGraph::getRenderNodeByID(size_t id) const {
    return m_topologically_sorted_nodes.at(id);
}

const std::vector<std::shared_ptr<DependencyLevel>>& RenderGraph::getDependencyLevels() {
    if(!m_sorted) {
        topological_sort();
        build_dependency_levels();
    }
    return m_dependency_levels;
}

const RenderGraph::RenderNodePtr& RenderGraph::getMostRecentWritten(const RenderNodePtr& render_node, const std::string& gloabal_resuorce_name) const {
    size_t current_idx = getMostRecentWrittenIdentity(render_node, gloabal_resuorce_name);
    if(current_idx == NO_ID) {
        return NO_RENDER_NODE;
    }
    else {
        return m_topologically_sorted_nodes.at(current_idx);
    }
}

RenderGraph::RenderNodePtr RenderGraph::getAnyWritten(const std::string& global_resource_name) const {
    return *m_written_map.at(global_resource_name).begin();
}

size_t RenderGraph::getMostRecentWrittenIdentity(const RenderNodePtr& render_node, const std::string& global_resource_name) const {
    int most_recent_idx = NO_ID;
    if(!m_written_map.contains(global_resource_name)) return most_recent_idx;

    int my_render_node_pos = m_render_node_sort_idx.at(render_node);
    for(const std::shared_ptr<RenderNode>& write_node : m_written_map.at(global_resource_name)) {
        if(write_node->getExecutionBypass()) continue;

        int write_node_idx = m_render_node_sort_idx.at(write_node);
        int current_distance = write_node_idx - my_render_node_pos;
        bool write_before_my = current_distance > 0;
        int distance_to_most_recent = most_recent_idx - my_render_node_pos;
        if(write_before_my && distance_to_most_recent > current_distance) {
            most_recent_idx = write_node_idx;
        }
    }

    return most_recent_idx;
}

size_t RenderGraph::getLastWrittenIdentity(const std::string& global_resource_name) const {
    int last_idx = NO_ID;
    if(!m_written_map.contains(global_resource_name)) return last_idx;

    last_idx = static_cast<int>(m_topologically_sorted_nodes.size()) - 1;
    int max_distance = 0;
    for(const std::shared_ptr<RenderNode>& write_node : m_written_map.at(global_resource_name)) {
        if(write_node->getExecutionBypass()) continue;

        int write_node_idx = m_render_node_sort_idx.at(write_node);
        int current_distance = last_idx - write_node_idx;
        if(max_distance < current_distance) {
            max_distance = current_distance;
            last_idx = write_node_idx;
        }
    }

    return last_idx;
}

size_t RenderGraph::getFirstWrittenIdentity(const std::string& global_resource_name) const {
    int first_idx = NO_ID;
    if(!m_written_map.contains(global_resource_name)) return first_idx;

    first_idx = 0;
    int max_distance = static_cast<int>(m_topologically_sorted_nodes.size()) - 1;
    for(const std::shared_ptr<RenderNode>& write_node : m_written_map.at(global_resource_name)) {
        if(write_node->getExecutionBypass()) continue;

        int write_node_idx = m_render_node_sort_idx.at(write_node);
        int current_distance = first_idx - write_node_idx;;
        if(max_distance > current_distance) {
            max_distance = current_distance;
            first_idx = write_node_idx;
        }
    }

    return first_idx;
}

bool RenderGraph::isWrittenInGraph(const std::string& global_resource_name) const {
    return m_written_map.contains(global_resource_name);
}

bool RenderGraph::isWrittenInSameState(const std::string& global_resource_name) const {
    const std::shared_ptr<RenderNode>& any_render_node = getAnyWritten(global_resource_name);
    const std::string& any_local_name = any_render_node->getAttachedAsName(global_resource_name);
    std::shared_ptr<GraphicsRenderNode> any_graphics_node = std::dynamic_pointer_cast<GraphicsRenderNode>(any_render_node);
    VkAttachmentDescription any_att_desc = any_graphics_node->GetWrittenAsInRenderPass(any_local_name);

    int render_node_ct = 0;
    for(const std::shared_ptr<RenderNode>& render_node : m_written_map.at(global_resource_name)) {
        const std::string& local_name = render_node->getAttachedAsName(global_resource_name);

        std::shared_ptr<GraphicsRenderNode> graphics_node = std::dynamic_pointer_cast<GraphicsRenderNode>(render_node);
        const VkAttachmentDescription& att_desc = graphics_node->GetWrittenAsInRenderPass(local_name);
        if(att_desc.finalLayout != any_att_desc.initialLayout) return false;
        any_att_desc = att_desc;
        ++render_node_ct;
    }
    return true;
}

const RenderGraph::RenderNodeSet& RenderGraph::getWrittenBy(const std::string& global_resource_name) const {
    return m_written_map.at(global_resource_name);
}

RenderGraph::RenderNodePtr RenderGraph::getMostRecentRead(const RenderNodePtr& render_node, const std::string& global_resource_name) const {
    size_t current_idx = getMostRecentReadIdentity(render_node, global_resource_name);
    if(current_idx == NO_ID) {
        return nullptr;
    }
    else {
        return m_topologically_sorted_nodes.at(current_idx);
    }
}

size_t RenderGraph::getMostRecentReadIdentity(const RenderNodePtr& render_node, const std::string& global_resource_name) const {
    int most_recent_idx = NO_ID;
    if(!m_read_map.contains(global_resource_name)) return most_recent_idx;

    int my_render_node_pos = m_render_node_sort_idx.at(render_node);
    for(const std::shared_ptr<RenderNode>& read_node : m_read_map.at(global_resource_name)) {
        if(read_node->getExecutionBypass()) continue;

        int write_node_idx = m_render_node_sort_idx.at(read_node);
        int current_distance = write_node_idx - my_render_node_pos;
        bool is_read_before = current_distance > 0;
        int distance_to_most_recent = most_recent_idx - my_render_node_pos;
        if(is_read_before && current_distance > distance_to_most_recent) {
            most_recent_idx = write_node_idx;
        }
    }

    return most_recent_idx;
}

bool RenderGraph::isReadInGraph(const std::string& global_resource_name) const {
    return m_read_map.contains(global_resource_name);
}

const RenderGraph::RenderNodeSet& RenderGraph::getReadBy(const std::string& global_resource_name) const {
    return m_read_map.at(global_resource_name);
}

size_t RenderGraph::getTopologicalIdentity(const RenderNodePtr& render_node) const {
    return m_render_node_sort_idx.at(render_node);
}

size_t RenderGraph::getMostRecentRWIdentity(const RenderNodePtr& render_node, const std::string& global_resource_name) const {
    size_t last_written_by_node_id = getMostRecentWrittenIdentity(render_node, global_resource_name);
    size_t last_read_by_node_id = getMostRecentReadIdentity(render_node, global_resource_name);
    if(last_written_by_node_id < last_read_by_node_id) {    
        return last_written_by_node_id;
    }
    return last_read_by_node_id;
}