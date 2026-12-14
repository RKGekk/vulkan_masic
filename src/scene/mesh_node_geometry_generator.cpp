#include "mesh_node_geometry_generator.h"

#include <numeric>
#include <stack>

#include "../application.h"
#include "../graphics/pod/image_buffer_config.h"
#include "../graphics/pod/buffer_config.h"
#include "../graphics/pod/full_vertex.h"
#include "../graphics/api/vulkan_image_buffer.h"
#include "../graphics/api/vulkan_buffer.h"
#include "../graphics/vulkan_renderer.h"
#include "../graphics/api/vulkan_resources_manager.h"
#include "nodes/mesh_node.h"
#include "nodes/value_bag_node.h"
#include "skeleton_manager.h"

std::shared_ptr<SceneNode> MeshNodeGeometryGenerator::GenerateBoneLine(const std::string& mesh_name, const std::string& skeleton_name, float line_width, const std::shared_ptr<VulkanShadersManager>& shader_manager, const std::shared_ptr<SceneNode>& root_transform) {
    using namespace std::literals;

    Application& app = Application::Get();
    VulkanRenderer& renderer = app.GetRenderer();

    m_device = renderer.GetDevice();
    m_scene = app.GetGameLogic()->GetHumanView()->VGetScene()->getScene();
	m_shader_manager = shader_manager;
	m_default_vertex_shader_name = "line_vertex_shader"s;
    m_root_node = root_transform;
    //m_root_node = root_transform->GetParent();

    std::shared_ptr<SceneNode> new_node = std::make_shared<SceneNode>(m_scene, "BoneLineNode", m_root_node->VGetNodeIndex());
    m_scene->addProperty(new_node);

    const std::shared_ptr<SkeletonManager>& skeleton_manager = m_scene->getSkeletonManager();
    const std::shared_ptr<SkeletonManager::SkinnedData>& skin_data = skeleton_manager->getSkinnedData(skeleton_name, 0);

    size_t total_bones = skin_data->skeleton_structure->bone_to_joint_map.size();
    if(total_bones == 0u) return new_node;

    std::shared_ptr<MeshNode> mesh_node = std::make_shared<MeshNode>(m_scene, new_node->VGetNodeIndex());
	m_scene->addProperty(mesh_node);

    const std::shared_ptr<ShaderSignature>& shader_signature = m_shader_manager->getShader(m_default_vertex_shader_name)->getShaderSignature();
    VertexFormat::BindingNum vertex_binding = shader_signature->getFirstInputAttribute([](const VertexFormat& vf){ return vf.getInputRate() == VkVertexInputRate::VK_VERTEX_INPUT_RATE_VERTEX; });
    std::shared_ptr<ModelData> model_data = std::make_shared<ModelData>();
	model_data->SetPrimitiveTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    const VertexFormat& shader_vertex_format = shader_signature->getInputAttributes(vertex_binding);
    model_data->SetShaderSignature(shader_signature);
    std::shared_ptr<Material> material = std::make_shared<Material>("line");
    model_data->SetMaterial(material);
    
    size_t indices_per_line = 6u;
    size_t vertices_per_line = 4u;
    size_t points_total = total_bones * 2u;
    size_t num_indices = points_total * indices_per_line;
    //std::vector<uint32_t> indices = std::vector<uint32_t>(num_indices);
    std::vector<uint32_t> indices;
    indices.reserve(num_indices);
    //std::iota(indices.begin(), indices.end(), 0u);

    SemanticName pos_semantic_name = {VertexAttributeSemantic::POSITION, 0};
    SemanticName color_semantic_name = {VertexAttributeSemantic::COLOR, 0};
    SemanticName target_semantic_name = {VertexAttributeSemantic::POSITION, 1};
    SemanticName side_semantic_name = {VertexAttributeSemantic::OTHER, 0};
    size_t vertex_stride = shader_vertex_format.getVertexSize() / sizeof(float);
    size_t next_vertex_start = vertex_stride;
    size_t num_vertices = vertices_per_line * points_total;
    size_t total_components_number = vertex_stride * num_vertices;
    std::vector<float> vertex_data(total_components_number);

    size_t pos_offset = shader_vertex_format.getOffset<float>(pos_semantic_name);
    size_t pos_num_of_elements_to_copy = shader_vertex_format.GetNumComponentsInVkType(pos_semantic_name);

    size_t color_offset = shader_vertex_format.getOffset<float>(color_semantic_name);
    size_t color_num_of_elements_to_copy = shader_vertex_format.GetNumComponentsInVkType(color_semantic_name);

    size_t target_offset = shader_vertex_format.getOffset<float>(target_semantic_name);
    size_t target_num_of_elements_to_copy = shader_vertex_format.GetNumComponentsInVkType(target_semantic_name);

    size_t side_offset = shader_vertex_format.getOffset<float>(side_semantic_name);
    size_t side_num_of_elements_to_copy = shader_vertex_format.GetNumComponentsInVkType(side_semantic_name);

    for(size_t b = 0u; BoneNode::JointIndex joint_idx : skin_data->skeleton_structure->root_joints) {
        const std::shared_ptr<BoneNode>& root_bone = skin_data->skeleton_structure->joint_to_bone_map.at(joint_idx);
        if(!root_bone) continue;
        const BoneNode::BoneData bone_data = root_bone->getBoneDataMap().at(skeleton_name);
        glm::mat4 model_from_root = bone_data.mesh_root_node->Get().FromRoot();
        //glm::mat4 root_transform = glm::mat4(1.0f);

        std::stack<std::shared_ptr<BoneNode>> node_stack;
        node_stack.push(root_bone);
        while(!node_stack.empty()) {
            std::shared_ptr<BoneNode> current_bone = node_stack.top();
            node_stack.pop();
            if(!current_bone) continue;
            const Scene::Hierarchy& current_bone_hierarchy = m_scene->getNodeHierarchy(current_bone->VGetNodeIndex());

            const std::shared_ptr<SceneNode>& sibling_node = m_scene->getProperty(current_bone_hierarchy.next_sibling, Scene::NODE_TYPE_FLAG_BONE);
            if(sibling_node) {
                std::shared_ptr<BoneNode> sibling_bone = std::dynamic_pointer_cast<BoneNode>(sibling_node);
                node_stack.push(sibling_bone);

                const std::shared_ptr<SceneNode>& parent_node = m_scene->getProperty(current_bone_hierarchy.parent, Scene::NODE_TYPE_FLAG_BONE);
                std::shared_ptr<BoneNode> parent_bone = std::dynamic_pointer_cast<BoneNode>(parent_node);
                if(skin_data->skeleton_structure->bone_to_joint_map.contains(sibling_bone) && parent_node && skin_data->skeleton_structure->bone_to_joint_map.contains(parent_bone)) {

                    const glm::mat4& to_root0 = sibling_bone->Get().ToRoot();
                    glm::mat4 final_sceleton_space0 = model_from_root * to_root0;
                    glm::vec3 pos0 = glm::vec3(final_sceleton_space0[3]);
                    glm::vec4 color0 = glm::vec4(1.0f, 0.0f, 0.0f, 0.5f);

                    const glm::mat4& to_root1 = parent_bone->Get().ToRoot();
                    glm::mat4 final_sceleton_space1 = model_from_root * to_root1;
                    glm::vec3 pos1 = glm::vec3(final_sceleton_space1[3]);
                    glm::vec4 color1 = glm::vec4(1.0f, 0.0f, 0.0f, 0.5f);

                    size_t line_start = b * vertex_stride * vertices_per_line;

                    size_t vertex0_index = line_start + 0u * 0u;
                    size_t vertex1_index = line_start + next_vertex_start * 1u;
                    size_t vertex2_index = line_start + next_vertex_start * 2u;
                    size_t vertex3_index = line_start + next_vertex_start * 3u;

                    for (size_t current_component_num = 0; current_component_num < pos_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + pos_offset + current_component_num] = pos0[current_component_num];
                        vertex_data[vertex1_index + pos_offset + current_component_num] = pos0[current_component_num];
                        vertex_data[vertex2_index + pos_offset + current_component_num] = pos1[current_component_num];
                        vertex_data[vertex3_index + pos_offset + current_component_num] = pos1[current_component_num];
                    }
                    for (size_t current_component_num = 0; current_component_num < color_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + color_offset + current_component_num] = color0[current_component_num];
                        vertex_data[vertex1_index + color_offset + current_component_num] = color0[current_component_num];
                        vertex_data[vertex2_index + color_offset + current_component_num] = color1[current_component_num];
                        vertex_data[vertex3_index + color_offset + current_component_num] = color1[current_component_num];
                    }
                    for (size_t current_component_num = 0; current_component_num < target_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + target_offset + current_component_num] = pos1[current_component_num];
                        vertex_data[vertex1_index + target_offset + current_component_num] = pos1[current_component_num];
                        vertex_data[vertex2_index + target_offset + current_component_num] = pos0[current_component_num];
                        vertex_data[vertex3_index + target_offset + current_component_num] = pos0[current_component_num];
                    }
                    for (size_t current_component_num = 0; current_component_num < side_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + side_offset + current_component_num] = -1.0f;
                        vertex_data[vertex1_index + side_offset + current_component_num] = 1.0f;
                        vertex_data[vertex2_index + side_offset + current_component_num] = -1.0f;
                        vertex_data[vertex3_index + side_offset + current_component_num] = 1.0f;
                    }

                    indices.push_back(0 + b * vertices_per_line);
                    indices.push_back(1 + b * vertices_per_line);
                    indices.push_back(2 + b * vertices_per_line);
                    indices.push_back(2 + b * vertices_per_line);
                    indices.push_back(0 + b * vertices_per_line);
                    indices.push_back(3 + b * vertices_per_line);

                    ++b;
                }
            }

            const std::shared_ptr<SceneNode>& child_node = m_scene->getProperty(current_bone_hierarchy.first_child, Scene::NODE_TYPE_FLAG_BONE);
            if(child_node) {
                std::shared_ptr<BoneNode> child_bone = std::dynamic_pointer_cast<BoneNode>(child_node);
                node_stack.push(child_bone);

                if(skin_data->skeleton_structure->bone_to_joint_map.contains(child_bone)) {
                    const glm::mat4& to_root0 = current_bone->Get().ToRoot();
                    glm::mat4 final_sceleton_space0 = model_from_root * to_root0;
                    glm::vec3 pos0 = glm::vec3(final_sceleton_space0[3]);
                    glm::vec4 color0 = glm::vec4(1.0f, 0.0f, 0.0f, 0.5f);

                    const glm::mat4& to_root1 = child_bone->Get().ToRoot();
                    glm::mat4 final_sceleton_space1 = model_from_root * to_root1;
                    glm::vec3 pos1 = glm::vec3(final_sceleton_space1[3]);
                    glm::vec4 color1 = glm::vec4(1.0f, 0.0f, 0.0f, 0.5f);

                    size_t line_start = b * vertex_stride * vertices_per_line;

                    size_t vertex0_index = line_start + 0u * 0u;
                    size_t vertex1_index = line_start + next_vertex_start * 1u;
                    size_t vertex2_index = line_start + next_vertex_start * 2u;
                    size_t vertex3_index = line_start + next_vertex_start * 3u;

                    for (size_t current_component_num = 0; current_component_num < pos_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + pos_offset + current_component_num] = pos0[current_component_num];
                        vertex_data[vertex1_index + pos_offset + current_component_num] = pos0[current_component_num];
                        vertex_data[vertex2_index + pos_offset + current_component_num] = pos1[current_component_num];
                        vertex_data[vertex3_index + pos_offset + current_component_num] = pos1[current_component_num];
                    }
                    for (size_t current_component_num = 0; current_component_num < color_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + color_offset + current_component_num] = color0[current_component_num];
                        vertex_data[vertex1_index + color_offset + current_component_num] = color0[current_component_num];
                        vertex_data[vertex2_index + color_offset + current_component_num] = color1[current_component_num];
                        vertex_data[vertex3_index + color_offset + current_component_num] = color1[current_component_num];
                    }
                    for (size_t current_component_num = 0; current_component_num < target_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + target_offset + current_component_num] = pos1[current_component_num];
                        vertex_data[vertex1_index + target_offset + current_component_num] = pos1[current_component_num];
                        vertex_data[vertex2_index + target_offset + current_component_num] = pos0[current_component_num];
                        vertex_data[vertex3_index + target_offset + current_component_num] = pos0[current_component_num];
                    }
                    for (size_t current_component_num = 0; current_component_num < side_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + side_offset + current_component_num] = -1.0f;
                        vertex_data[vertex1_index + side_offset + current_component_num] = 1.0f;
                        vertex_data[vertex2_index + side_offset + current_component_num] = -1.0f;
                        vertex_data[vertex3_index + side_offset + current_component_num] = 1.0f;
                    }

                    indices.push_back(0 + b * vertices_per_line);
                    indices.push_back(1 + b * vertices_per_line);
                    indices.push_back(2 + b * vertices_per_line);
                    indices.push_back(2 + b * vertices_per_line);
                    indices.push_back(0 + b * vertices_per_line);
                    indices.push_back(3 + b * vertices_per_line);

                    ++b;
                }
            }
        }
    }

    size_t vertex_buffer_size = num_vertices * shader_signature->getInputAttributes(vertex_binding).getVertexSize();
    std::shared_ptr<VulkanBuffer> vertex_buffer = renderer.makeTransferCommand(mesh_name + "_line_vertex_buffer_"s, "basic_vertex_resource", vertex_data.data(), vertex_buffer_size);

    size_t index_buffer_size = indices.size() * sizeof(uint32_t);
	std::shared_ptr<VulkanBuffer> index_buffer = renderer.makeTransferCommand(mesh_name + "_line_index_buffer"s, "basic_index_resource", indices.data(), index_buffer_size);

	model_data->SetVertexBuffer(std::move(vertex_buffer), vertex_binding);
	model_data->SetIndexBuffer(std::move(index_buffer));
		
    model_data->SetName(mesh_name);
    //model_data->calculateBoundingBox();

    mesh_node->AddMesh(model_data);
    
    std::shared_ptr<ValueBagNode> value_bag_node = std::make_shared<ValueBagNode>(m_scene, new_node->VGetNodeIndex());
    m_scene->addProperty(value_bag_node);

    glm::vec2 resolution = {};
    resolution.x = (float)Application::Get().GetApplicationOptions().ScreenWidth;
    resolution.y = (float)Application::Get().GetApplicationOptions().ScreenHeight;
    value_bag_node->AppendValue("u_resolution"s, sizeof(glm::vec2), &resolution);
    value_bag_node->AppendValue("u_line_width"s, sizeof(float), &line_width);
    glm::vec4 line_color = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
    value_bag_node->AppendValue("u_color"s, sizeof(glm::vec4), &line_color);

	return new_node;
}

struct BoneInstanceDataType {
    uint32_t parent_joint_idx;
    uint32_t child_joint_idx;
};

std::shared_ptr<SceneNode> MeshNodeGeometryGenerator::GenerateBoneLineInstanced(const std::string& mesh_name, const std::string& skeleton_name, float line_width, const std::shared_ptr<VulkanShadersManager>& shader_manager, const std::shared_ptr<SceneNode>& root_transform) {
    using namespace std::literals;

    Application& app = Application::Get();
    VulkanRenderer& renderer = app.GetRenderer();

    m_device = renderer.GetDevice();
    m_scene = app.GetGameLogic()->GetHumanView()->VGetScene()->getScene();
	m_shader_manager = shader_manager;
	m_default_vertex_shader_name = "line_instanced_dq_vertex_shader"s;
    m_root_node = root_transform;
    //m_root_node = root_transform->GetParent();

    std::shared_ptr<SceneNode> new_node = std::make_shared<SceneNode>(m_scene, "BoneLineNode", m_root_node->VGetNodeIndex());
    m_scene->addProperty(new_node);

    const std::shared_ptr<SkeletonManager>& skeleton_manager = m_scene->getSkeletonManager();
    const std::shared_ptr<SkeletonManager::SkinnedData>& skin_data = skeleton_manager->getSkinnedData(skeleton_name, 0);

    size_t total_bones = skin_data->skeleton_structure->bone_to_joint_map.size();
    if(total_bones == 0u) return new_node;

    std::shared_ptr<MeshNode> mesh_node = std::make_shared<MeshNode>(m_scene, new_node->VGetNodeIndex());
	m_scene->addProperty(mesh_node);
    mesh_node->SetSkinName(skeleton_name);

    const std::shared_ptr<ShaderSignature>& shader_signature = m_shader_manager->getShader(m_default_vertex_shader_name)->getShaderSignature();

    VertexFormat::BindingNum vertex_binding = shader_signature->getFirstInputAttribute([](const VertexFormat& vf){ return vf.getInputRate() == VkVertexInputRate::VK_VERTEX_INPUT_RATE_VERTEX; });
    VertexFormat::BindingNum instance_binding = shader_signature->getFirstInputAttribute([](const VertexFormat& vf){ return vf.getInputRate() == VkVertexInputRate::VK_VERTEX_INPUT_RATE_INSTANCE; });

    std::shared_ptr<ModelData> model_data = std::make_shared<ModelData>();
	model_data->SetPrimitiveTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    model_data->SetShaderSignature(shader_signature);
    std::shared_ptr<Material> material = std::make_shared<Material>("lineinstanceddq");
    model_data->SetMaterial(material);

    std::vector<float> vertex_data = {
    // P<->C,   Side
        0.0f,  -1.0f, // V0
        0.0f,   1.0f, // V1
        1.0f,   1.0f, // V2

        0.0f,  -1.0f, // V0
        1.0f,   1.0f, // V2
        1.0f,  -1.0f  // V3
    };
    std::vector<BoneInstanceDataType> instance_data;
    instance_data.reserve(total_bones);
    
    for(const auto&[current_bone, current_joint_idx] : skin_data->skeleton_structure->bone_to_joint_map) {
        const Scene::Hierarchy& current_bone_hierarchy = m_scene->getNodeHierarchy(current_bone->VGetNodeIndex());

        const std::shared_ptr<SceneNode>& parent_node = m_scene->getProperty(current_bone_hierarchy.parent, Scene::NODE_TYPE_FLAG_BONE);
        std::shared_ptr<BoneNode> parent_bone = std::dynamic_pointer_cast<BoneNode>(parent_node);
        if(parent_bone && skin_data->skeleton_structure->bone_to_joint_map.contains(parent_bone)) {
            BoneInstanceDataType inst_data;
            inst_data.parent_joint_idx = parent_bone->getJointIndex(skeleton_name);
            inst_data.child_joint_idx = current_bone->getJointIndex(skeleton_name);
            instance_data.push_back(inst_data);
        }
    }

    size_t vertex_buffer_size = 6u * shader_signature->getInputAttributes(vertex_binding).getVertexSize();
    std::shared_ptr<VulkanBuffer> vertex_buffer = renderer.makeTransferCommand(mesh_name + "_linedq_vertex_buffer_"s, "static_vertex_resource", vertex_data.data(), vertex_buffer_size);

    size_t instance_buffer_size = total_bones * shader_signature->getInputAttributes(instance_binding).getVertexSize();
    std::shared_ptr<VulkanBuffer> instance_buffer = renderer.makeTransferCommand(mesh_name + "_line_instance_buffer_"s, "basic_instance_resource", instance_data.data(), instance_buffer_size);

	model_data->SetVertexBuffer(std::move(vertex_buffer), vertex_binding);
	model_data->SetVertexBuffer(std::move(instance_buffer), instance_binding);
		
    model_data->SetName(mesh_name);
    //model_data->calculateBoundingBox();

    mesh_node->AddMesh(model_data);
    
    std::shared_ptr<ValueBagNode> value_bag_node = std::make_shared<ValueBagNode>(m_scene, new_node->VGetNodeIndex());
    m_scene->addProperty(value_bag_node);

    glm::vec2 resolution = {};
    resolution.x = (float)Application::Get().GetApplicationOptions().ScreenWidth;
    resolution.y = (float)Application::Get().GetApplicationOptions().ScreenHeight;
    value_bag_node->AppendValue("u_resolution"s, sizeof(glm::vec2), &resolution);
    value_bag_node->AppendValue("u_line_width"s, sizeof(float), &line_width);
    glm::vec4 line_color = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
    value_bag_node->AppendValue("u_color"s, sizeof(glm::vec4), &line_color);

	return new_node;
}

std::shared_ptr<SceneNode> MeshNodeGeometryGenerator::GenerateSceneNodeSpline(const std::string& mesh_name, float line_width, const std::vector<KeyframeMatrixTranslation>& keyframes, size_t points_per_spline, const std::shared_ptr<VulkanShadersManager>& shader_manager, const std::shared_ptr<SceneNode>& root_transform) {
	using namespace std::literals;

    Application& app = Application::Get();
    VulkanRenderer& renderer = app.GetRenderer();

    m_device = renderer.GetDevice();
    m_scene = Application::Get().GetGameLogic()->GetHumanView()->VGetScene()->getScene();
	m_shader_manager = std::move(shader_manager);
	m_default_vertex_shader_name = "line_vertex_shader"s;
    m_root_node = root_transform;
    //m_root_node = root_transform->GetParent();

    std::shared_ptr<SceneNode> new_node = std::make_shared<SceneNode>(m_scene, "LineNode", m_root_node->VGetNodeIndex());
    m_scene->addProperty(new_node);

    //new_node->SetTransform(new_node->Get().FromParent());

    if(!keyframes.size() || keyframes.size() == 1) return new_node;

    std::shared_ptr<MeshNode> mesh_node = std::make_shared<MeshNode>(m_scene, new_node->VGetNodeIndex());
	m_scene->addProperty(mesh_node);

    const std::shared_ptr<ShaderSignature>& shader_signature = m_shader_manager->getShader(m_default_vertex_shader_name)->getShaderSignature();
    VertexFormat::BindingNum vertex_binding = shader_signature->getFirstInputAttribute([](const VertexFormat& vf){ return vf.getInputRate() == VkVertexInputRate::VK_VERTEX_INPUT_RATE_VERTEX; });
    std::shared_ptr<ModelData> model_data = std::make_shared<ModelData>();
	model_data->SetPrimitiveTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    const VertexFormat& shader_vertex_format = shader_signature->getInputAttributes(vertex_binding);
    model_data->SetShaderSignature(shader_signature);
    std::shared_ptr<Material> material = std::make_shared<Material>("line");
    model_data->SetMaterial(material);
    
    size_t indices_per_line = 6u;
    size_t vertices_per_line = 4u;
    size_t num_indices = points_per_spline * indices_per_line * (keyframes.size() - 1u);
    //std::vector<uint32_t> indices = std::vector<uint32_t>(num_indices);
    std::vector<uint32_t> indices;
    indices.reserve(num_indices);
    //std::iota(indices.begin(), indices.end(), 0u);

    SemanticName pos_semantic_name = {VertexAttributeSemantic::POSITION, 0};
    SemanticName color_semantic_name = {VertexAttributeSemantic::COLOR, 0};
    SemanticName target_semantic_name = {VertexAttributeSemantic::POSITION, 1};
    SemanticName side_semantic_name = {VertexAttributeSemantic::OTHER, 0};
    size_t vertex_stride = shader_vertex_format.getVertexSize() / sizeof(float);
    size_t next_vertex_start = vertex_stride;
    size_t num_vertices = vertices_per_line * points_per_spline * (keyframes.size() - 1u);
    size_t total_components_number = vertex_stride * num_vertices;
    std::vector<float> vertex_data(total_components_number);

    size_t pos_offset = shader_vertex_format.getOffset<float>(pos_semantic_name);
    size_t pos_num_of_elements_to_copy = shader_vertex_format.GetNumComponentsInVkType(pos_semantic_name);

    size_t color_offset = shader_vertex_format.getOffset<float>(color_semantic_name);
    size_t color_num_of_elements_to_copy = shader_vertex_format.GetNumComponentsInVkType(color_semantic_name);

    size_t target_offset = shader_vertex_format.getOffset<float>(target_semantic_name);
    size_t target_num_of_elements_to_copy = shader_vertex_format.GetNumComponentsInVkType(target_semantic_name);

    size_t side_offset = shader_vertex_format.getOffset<float>(side_semantic_name);
    size_t side_num_of_elements_to_copy = shader_vertex_format.GetNumComponentsInVkType(side_semantic_name);

    float offset = 1.0f / static_cast<float>(points_per_spline);
    float value = 0.0f;
    
    size_t sz = keyframes.size();
    for(size_t i0 = 0u, i1 = i0 + 1u; i1 < sz; ++i0, ++i1) {
        const KeyframeMatrixTranslation& t0 = keyframes.at(i0);
        const KeyframeMatrixTranslation& t1 = keyframes.at(i1);

        for(size_t j = 0u; j < points_per_spline; ++j) {
            glm::vec3 pos0 = glm::hermite(t0.Translation, t0.inTangent, t1.Translation, t0.outTangent, value);
            glm::vec4 color0 = glm::vec4(1.0f, 0.0f, 0.0f, 0.5f);
            value += offset;
            glm::vec3 pos1 = glm::hermite(t0.Translation, t1.inTangent, t1.Translation, t1.outTangent, value);
            glm::vec4 color1 = glm::vec4(1.0f, 0.0f, 0.0f, 0.5f);

            size_t line_start = j * vertex_stride * vertices_per_line;
            size_t keyframe_start = i0 * vertices_per_line * points_per_spline * vertex_stride;

            size_t vertex0_index = keyframe_start + line_start + 0u * 0u;
            size_t vertex1_index = keyframe_start + line_start + next_vertex_start * 1u;
            size_t vertex2_index = keyframe_start + line_start + next_vertex_start * 2u;
            size_t vertex3_index = keyframe_start + line_start + next_vertex_start * 3u;

            for (size_t current_component_num = 0; current_component_num < pos_num_of_elements_to_copy; ++current_component_num) {
                vertex_data[vertex0_index + pos_offset + current_component_num] = pos0[current_component_num];
                vertex_data[vertex1_index + pos_offset + current_component_num] = pos0[current_component_num];
                vertex_data[vertex2_index + pos_offset + current_component_num] = pos1[current_component_num];
                vertex_data[vertex3_index + pos_offset + current_component_num] = pos1[current_component_num];
            }
            for (size_t current_component_num = 0; current_component_num < color_num_of_elements_to_copy; ++current_component_num) {
                vertex_data[vertex0_index + color_offset + current_component_num] = color0[current_component_num];
                vertex_data[vertex1_index + color_offset + current_component_num] = color0[current_component_num];
                vertex_data[vertex2_index + color_offset + current_component_num] = color1[current_component_num];
                vertex_data[vertex3_index + color_offset + current_component_num] = color1[current_component_num];
            }
            for (size_t current_component_num = 0; current_component_num < target_num_of_elements_to_copy; ++current_component_num) {
                vertex_data[vertex0_index + target_offset + current_component_num] = pos1[current_component_num];
                vertex_data[vertex1_index + target_offset + current_component_num] = pos1[current_component_num];
                vertex_data[vertex2_index + target_offset + current_component_num] = pos0[current_component_num];
                vertex_data[vertex3_index + target_offset + current_component_num] = pos0[current_component_num];
            }
            for (size_t current_component_num = 0; current_component_num < side_num_of_elements_to_copy; ++current_component_num) {
                vertex_data[vertex0_index + side_offset + current_component_num] = -1.0f;
                vertex_data[vertex1_index + side_offset + current_component_num] = 1.0f;
                vertex_data[vertex2_index + side_offset + current_component_num] = -1.0f;
                vertex_data[vertex3_index + side_offset + current_component_num] = 1.0f;
            }

            indices.push_back(0 + j * vertices_per_line + points_per_spline * vertices_per_line * i0);
            indices.push_back(1 + j * vertices_per_line + points_per_spline * vertices_per_line * i0);
            indices.push_back(2 + j * vertices_per_line + points_per_spline * vertices_per_line * i0);
            indices.push_back(2 + j * vertices_per_line + points_per_spline * vertices_per_line * i0);
            indices.push_back(0 + j * vertices_per_line + points_per_spline * vertices_per_line * i0);
            indices.push_back(3 + j * vertices_per_line + points_per_spline * vertices_per_line * i0);
        }
        value = 0.0f;
    }

    size_t vertex_buffer_size = num_vertices * shader_signature->getInputAttributes(vertex_binding).getVertexSize();
    std::shared_ptr<VulkanBuffer> vertex_buffer = renderer.makeTransferCommand(mesh_name + "_line_vertex_buffer_"s, "basic_vertex_resource", vertex_data.data(), vertex_buffer_size);

    size_t index_buffer_size = indices.size() * sizeof(uint32_t);
	std::shared_ptr<VulkanBuffer> index_buffer = renderer.makeTransferCommand(mesh_name + "_line_index_buffer"s, "basic_index_resource", indices.data(), index_buffer_size);

	model_data->SetVertexBuffer(std::move(vertex_buffer), vertex_binding);
	model_data->SetIndexBuffer(std::move(index_buffer));
		
    model_data->SetName(mesh_name);
    //model_data->calculateBoundingBox();

    mesh_node->AddMesh(model_data);
    
    std::shared_ptr<ValueBagNode> value_bag_node = std::make_shared<ValueBagNode>(m_scene, new_node->VGetNodeIndex());
    m_scene->addProperty(value_bag_node);

    glm::vec2 resolution = {};
    resolution.x = (float)Application::Get().GetApplicationOptions().ScreenWidth;
    resolution.y = (float)Application::Get().GetApplicationOptions().ScreenHeight;
    value_bag_node->AppendValue("u_resolution"s, sizeof(glm::vec2), &resolution);
    value_bag_node->AppendValue("u_line_width"s, sizeof(float), &line_width);
    glm::vec4 line_color = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
    value_bag_node->AppendValue("u_color"s, sizeof(glm::vec4), &line_color);

	return new_node;
}

std::shared_ptr<SceneNode> MeshNodeGeometryGenerator::GenerateSceneNodeBox(const std::string& mesh_name, float extent, const std::shared_ptr<VulkanShadersManager>& shader_manager, const std::shared_ptr<SceneNode>& root_transform) {
    using namespace std::literals;

    Application& app = Application::Get();
    VulkanRenderer& renderer = app.GetRenderer();

    m_device = renderer.GetDevice();
    m_scene = app.GetGameLogic()->GetHumanView()->VGetScene()->getScene();
	m_shader_manager = shader_manager;
	m_default_vertex_shader_name = "basic_cubemap_vertex_shader"s;
    m_root_node = root_transform;
    //m_root_node = root_transform->GetParent();

    std::shared_ptr<SceneNode> new_node = std::make_shared<SceneNode>(m_scene, "CubeNode", m_root_node->VGetNodeIndex());
    m_scene->addProperty(new_node);


    std::shared_ptr<MeshNode> mesh_node = std::make_shared<MeshNode>(m_scene, new_node->VGetNodeIndex());
	m_scene->addProperty(mesh_node);

    const std::shared_ptr<ShaderSignature>& shader_signature = m_shader_manager->getShader(m_default_vertex_shader_name)->getShaderSignature();
    VertexFormat::BindingNum vertex_binding = shader_signature->getFirstInputAttribute([](const VertexFormat& vf){ return vf.getInputRate() == VkVertexInputRate::VK_VERTEX_INPUT_RATE_VERTEX; });
    std::shared_ptr<ModelData> model_data = std::make_shared<ModelData>();
	model_data->SetPrimitiveTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
    const VertexFormat& shader_vertex_format = shader_signature->getInputAttributes(vertex_binding);
    model_data->SetShaderSignature(shader_signature);
    std::shared_ptr<Material> material = std::make_shared<Material>("cubemap");
    model_data->SetMaterial(material);
    
    float w = extent;
	float h = extent;
	float d = extent;

    std::vector<FullVertex> v(24);

	// Fill in the front face vertex data.
    //                 pos          normal              tg                 uv
	v[0] =  FullVertex(-w, -h, -d,  0.0f, 0.0f, -1.0f,  1.0f, 0.0f, 0.0f,  0.0f, 1.0f);
	v[1] =  FullVertex(-w, +h, -d,  0.0f, 0.0f, -1.0f,  1.0f, 0.0f, 0.0f,  0.0f, 0.0f);
	v[2] =  FullVertex(+w, +h, -d,  0.0f, 0.0f, -1.0f,  1.0f, 0.0f, 0.0f,  1.0f, 0.0f);
	v[3] =  FullVertex(+w, -h, -d,  0.0f, 0.0f, -1.0f,  1.0f, 0.0f, 0.0f,  1.0f, 1.0f);

	// Fill in the back face vertex data.
	v[4] =  FullVertex(-w, -h, +d,  0.0f, 0.0f, 1.0f,  -1.0f, 0.0f, 0.0f,  1.0f, 1.0f);
	v[5] =  FullVertex(+w, -h, +d,  0.0f, 0.0f, 1.0f,  -1.0f, 0.0f, 0.0f,  0.0f, 1.0f);
	v[6] =  FullVertex(+w, +h, +d,  0.0f, 0.0f, 1.0f,  -1.0f, 0.0f, 0.0f,  0.0f, 0.0f);
	v[7] =  FullVertex(-w, +h, +d,  0.0f, 0.0f, 1.0f,  -1.0f, 0.0f, 0.0f,  1.0f, 0.0f);

	// Fill in the top face vertex data.
	v[8] =  FullVertex(-w, +h, -d,  0.0f, 1.0f, 0.0f,   1.0f, 0.0f, 0.0f,  0.0f, 1.0f);
	v[9] =  FullVertex(-w, +h, +d,  0.0f, 1.0f, 0.0f,   1.0f, 0.0f, 0.0f,  0.0f, 0.0f);
	v[10] = FullVertex(+w, +h, +d,  0.0f, 1.0f, 0.0f,   1.0f, 0.0f, 0.0f,  1.0f, 0.0f);
	v[11] = FullVertex(+w, +h, -d,  0.0f, 1.0f, 0.0f,   1.0f, 0.0f, 0.0f,  1.0f, 1.0f);

	// Fill in the bottom face vertex data.
	v[12] = FullVertex(-w, -h, -d,  0.0f, -1.0f, 0.0f, -1.0f, 0.0f, 0.0f,  1.0f, 1.0f);
	v[13] = FullVertex(+w, -h, -d,  0.0f, -1.0f, 0.0f, -1.0f, 0.0f, 0.0f,  0.0f, 1.0f);
	v[14] = FullVertex(+w, -h, +d,  0.0f, -1.0f, 0.0f, -1.0f, 0.0f, 0.0f,  0.0f, 0.0f);
	v[15] = FullVertex(-w, -h, +d,  0.0f, -1.0f, 0.0f, -1.0f, 0.0f, 0.0f,  1.0f, 0.0f);

	// Fill in the left face vertex data.
	v[16] = FullVertex(-w, -h, +d,  -1.0f, 0.0f, 0.0f,  0.0f, 0.0f, -1.0f,  0.0f, 1.0f);
	v[17] = FullVertex(-w, +h, +d,  -1.0f, 0.0f, 0.0f,  0.0f, 0.0f, -1.0f,  0.0f, 0.0f);
	v[18] = FullVertex(-w, +h, -d,  -1.0f, 0.0f, 0.0f,  0.0f, 0.0f, -1.0f,  1.0f, 0.0f);
	v[19] = FullVertex(-w, -h, -d,  -1.0f, 0.0f, 0.0f,  0.0f, 0.0f, -1.0f,  1.0f, 1.0f);

	// Fill in the right face vertex data.
	v[20] = FullVertex(+w, -h, -d,  1.0f, 0.0f, 0.0f,  0.0f, 0.0f, 1.0f,  0.0f, 1.0f);
	v[21] = FullVertex(+w, +h, -d,  1.0f, 0.0f, 0.0f,  0.0f, 0.0f, 1.0f,  0.0f, 0.0f);
	v[22] = FullVertex(+w, +h, +d,  1.0f, 0.0f, 0.0f,  0.0f, 0.0f, 1.0f,  1.0f, 0.0f);
	v[23] = FullVertex(+w, -h, +d,  1.0f, 0.0f, 0.0f,  0.0f, 0.0f, 1.0f,  1.0f, 1.0f);

	// Create the indices.
	std::vector<uint32_t> indices;

	// Fill in the front face index data
	i[0] = 0; i[1] = 1; i[2] = 2;
	i[3] = 0; i[4] = 2; i[5] = 3;

	// Fill in the back face index data
	i[6] = 4; i[7] = 5; i[8] = 6;
	i[9] = 4; i[10] = 6; i[11] = 7;

	// Fill in the top face index data
	i[12] = 8; i[13] = 9; i[14] = 10;
	i[15] = 8; i[16] = 10; i[17] = 11;

	// Fill in the bottom face index data
	i[18] = 12; i[19] = 13; i[20] = 14;
	i[21] = 12; i[22] = 14; i[23] = 15;

	// Fill in the left face index data
	i[24] = 16; i[25] = 17; i[26] = 18;
	i[27] = 16; i[28] = 18; i[29] = 19;

	// Fill in the right face index data
	i[30] = 20; i[31] = 21; i[32] = 22;
	i[33] = 20; i[34] = 22; i[35] = 23;

    std::vector<uint32_t> indices;
    indices.reserve(num_indices);
    //std::iota(indices.begin(), indices.end(), 0u);

    SemanticName pos_semantic_name = {VertexAttributeSemantic::POSITION, 0};
    SemanticName color_semantic_name = {VertexAttributeSemantic::COLOR, 0};
    SemanticName target_semantic_name = {VertexAttributeSemantic::POSITION, 1};
    SemanticName side_semantic_name = {VertexAttributeSemantic::OTHER, 0};
    size_t vertex_stride = shader_vertex_format.getVertexSize() / sizeof(float);
    size_t next_vertex_start = vertex_stride;
    size_t num_vertices = vertices_per_line * points_total;
    size_t total_components_number = vertex_stride * num_vertices;
    std::vector<float> vertex_data(total_components_number);

    size_t pos_offset = shader_vertex_format.getOffset<float>(pos_semantic_name);
    size_t pos_num_of_elements_to_copy = shader_vertex_format.GetNumComponentsInVkType(pos_semantic_name);

    size_t color_offset = shader_vertex_format.getOffset<float>(color_semantic_name);
    size_t color_num_of_elements_to_copy = shader_vertex_format.GetNumComponentsInVkType(color_semantic_name);

    size_t target_offset = shader_vertex_format.getOffset<float>(target_semantic_name);
    size_t target_num_of_elements_to_copy = shader_vertex_format.GetNumComponentsInVkType(target_semantic_name);

    size_t side_offset = shader_vertex_format.getOffset<float>(side_semantic_name);
    size_t side_num_of_elements_to_copy = shader_vertex_format.GetNumComponentsInVkType(side_semantic_name);

    for(size_t b = 0u; BoneNode::JointIndex joint_idx : skin_data->skeleton_structure->root_joints) {
        const std::shared_ptr<BoneNode>& root_bone = skin_data->skeleton_structure->joint_to_bone_map.at(joint_idx);
        if(!root_bone) continue;
        const BoneNode::BoneData bone_data = root_bone->getBoneDataMap().at(skeleton_name);
        glm::mat4 model_from_root = bone_data.mesh_root_node->Get().FromRoot();
        //glm::mat4 root_transform = glm::mat4(1.0f);

        std::stack<std::shared_ptr<BoneNode>> node_stack;
        node_stack.push(root_bone);
        while(!node_stack.empty()) {
            std::shared_ptr<BoneNode> current_bone = node_stack.top();
            node_stack.pop();
            if(!current_bone) continue;
            const Scene::Hierarchy& current_bone_hierarchy = m_scene->getNodeHierarchy(current_bone->VGetNodeIndex());

            const std::shared_ptr<SceneNode>& sibling_node = m_scene->getProperty(current_bone_hierarchy.next_sibling, Scene::NODE_TYPE_FLAG_BONE);
            if(sibling_node) {
                std::shared_ptr<BoneNode> sibling_bone = std::dynamic_pointer_cast<BoneNode>(sibling_node);
                node_stack.push(sibling_bone);

                const std::shared_ptr<SceneNode>& parent_node = m_scene->getProperty(current_bone_hierarchy.parent, Scene::NODE_TYPE_FLAG_BONE);
                std::shared_ptr<BoneNode> parent_bone = std::dynamic_pointer_cast<BoneNode>(parent_node);
                if(skin_data->skeleton_structure->bone_to_joint_map.contains(sibling_bone) && parent_node && skin_data->skeleton_structure->bone_to_joint_map.contains(parent_bone)) {

                    const glm::mat4& to_root0 = sibling_bone->Get().ToRoot();
                    glm::mat4 final_sceleton_space0 = model_from_root * to_root0;
                    glm::vec3 pos0 = glm::vec3(final_sceleton_space0[3]);
                    glm::vec4 color0 = glm::vec4(1.0f, 0.0f, 0.0f, 0.5f);

                    const glm::mat4& to_root1 = parent_bone->Get().ToRoot();
                    glm::mat4 final_sceleton_space1 = model_from_root * to_root1;
                    glm::vec3 pos1 = glm::vec3(final_sceleton_space1[3]);
                    glm::vec4 color1 = glm::vec4(1.0f, 0.0f, 0.0f, 0.5f);

                    size_t line_start = b * vertex_stride * vertices_per_line;

                    size_t vertex0_index = line_start + 0u * 0u;
                    size_t vertex1_index = line_start + next_vertex_start * 1u;
                    size_t vertex2_index = line_start + next_vertex_start * 2u;
                    size_t vertex3_index = line_start + next_vertex_start * 3u;

                    for (size_t current_component_num = 0; current_component_num < pos_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + pos_offset + current_component_num] = pos0[current_component_num];
                        vertex_data[vertex1_index + pos_offset + current_component_num] = pos0[current_component_num];
                        vertex_data[vertex2_index + pos_offset + current_component_num] = pos1[current_component_num];
                        vertex_data[vertex3_index + pos_offset + current_component_num] = pos1[current_component_num];
                    }
                    for (size_t current_component_num = 0; current_component_num < color_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + color_offset + current_component_num] = color0[current_component_num];
                        vertex_data[vertex1_index + color_offset + current_component_num] = color0[current_component_num];
                        vertex_data[vertex2_index + color_offset + current_component_num] = color1[current_component_num];
                        vertex_data[vertex3_index + color_offset + current_component_num] = color1[current_component_num];
                    }
                    for (size_t current_component_num = 0; current_component_num < target_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + target_offset + current_component_num] = pos1[current_component_num];
                        vertex_data[vertex1_index + target_offset + current_component_num] = pos1[current_component_num];
                        vertex_data[vertex2_index + target_offset + current_component_num] = pos0[current_component_num];
                        vertex_data[vertex3_index + target_offset + current_component_num] = pos0[current_component_num];
                    }
                    for (size_t current_component_num = 0; current_component_num < side_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + side_offset + current_component_num] = -1.0f;
                        vertex_data[vertex1_index + side_offset + current_component_num] = 1.0f;
                        vertex_data[vertex2_index + side_offset + current_component_num] = -1.0f;
                        vertex_data[vertex3_index + side_offset + current_component_num] = 1.0f;
                    }

                    indices.push_back(0 + b * vertices_per_line);
                    indices.push_back(1 + b * vertices_per_line);
                    indices.push_back(2 + b * vertices_per_line);
                    indices.push_back(2 + b * vertices_per_line);
                    indices.push_back(0 + b * vertices_per_line);
                    indices.push_back(3 + b * vertices_per_line);

                    ++b;
                }
            }

            const std::shared_ptr<SceneNode>& child_node = m_scene->getProperty(current_bone_hierarchy.first_child, Scene::NODE_TYPE_FLAG_BONE);
            if(child_node) {
                std::shared_ptr<BoneNode> child_bone = std::dynamic_pointer_cast<BoneNode>(child_node);
                node_stack.push(child_bone);

                if(skin_data->skeleton_structure->bone_to_joint_map.contains(child_bone)) {
                    const glm::mat4& to_root0 = current_bone->Get().ToRoot();
                    glm::mat4 final_sceleton_space0 = model_from_root * to_root0;
                    glm::vec3 pos0 = glm::vec3(final_sceleton_space0[3]);
                    glm::vec4 color0 = glm::vec4(1.0f, 0.0f, 0.0f, 0.5f);

                    const glm::mat4& to_root1 = child_bone->Get().ToRoot();
                    glm::mat4 final_sceleton_space1 = model_from_root * to_root1;
                    glm::vec3 pos1 = glm::vec3(final_sceleton_space1[3]);
                    glm::vec4 color1 = glm::vec4(1.0f, 0.0f, 0.0f, 0.5f);

                    size_t line_start = b * vertex_stride * vertices_per_line;

                    size_t vertex0_index = line_start + 0u * 0u;
                    size_t vertex1_index = line_start + next_vertex_start * 1u;
                    size_t vertex2_index = line_start + next_vertex_start * 2u;
                    size_t vertex3_index = line_start + next_vertex_start * 3u;

                    for (size_t current_component_num = 0; current_component_num < pos_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + pos_offset + current_component_num] = pos0[current_component_num];
                        vertex_data[vertex1_index + pos_offset + current_component_num] = pos0[current_component_num];
                        vertex_data[vertex2_index + pos_offset + current_component_num] = pos1[current_component_num];
                        vertex_data[vertex3_index + pos_offset + current_component_num] = pos1[current_component_num];
                    }
                    for (size_t current_component_num = 0; current_component_num < color_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + color_offset + current_component_num] = color0[current_component_num];
                        vertex_data[vertex1_index + color_offset + current_component_num] = color0[current_component_num];
                        vertex_data[vertex2_index + color_offset + current_component_num] = color1[current_component_num];
                        vertex_data[vertex3_index + color_offset + current_component_num] = color1[current_component_num];
                    }
                    for (size_t current_component_num = 0; current_component_num < target_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + target_offset + current_component_num] = pos1[current_component_num];
                        vertex_data[vertex1_index + target_offset + current_component_num] = pos1[current_component_num];
                        vertex_data[vertex2_index + target_offset + current_component_num] = pos0[current_component_num];
                        vertex_data[vertex3_index + target_offset + current_component_num] = pos0[current_component_num];
                    }
                    for (size_t current_component_num = 0; current_component_num < side_num_of_elements_to_copy; ++current_component_num) {
                        vertex_data[vertex0_index + side_offset + current_component_num] = -1.0f;
                        vertex_data[vertex1_index + side_offset + current_component_num] = 1.0f;
                        vertex_data[vertex2_index + side_offset + current_component_num] = -1.0f;
                        vertex_data[vertex3_index + side_offset + current_component_num] = 1.0f;
                    }

                    indices.push_back(0 + b * vertices_per_line);
                    indices.push_back(1 + b * vertices_per_line);
                    indices.push_back(2 + b * vertices_per_line);
                    indices.push_back(2 + b * vertices_per_line);
                    indices.push_back(0 + b * vertices_per_line);
                    indices.push_back(3 + b * vertices_per_line);

                    ++b;
                }
            }
        }
    }

    size_t vertex_buffer_size = num_vertices * shader_signature->getInputAttributes(vertex_binding).getVertexSize();
    std::shared_ptr<VulkanBuffer> vertex_buffer = renderer.makeTransferCommand(mesh_name + "_line_vertex_buffer_"s, "basic_vertex_resource", vertex_data.data(), vertex_buffer_size);

    size_t index_buffer_size = indices.size() * sizeof(uint32_t);
	std::shared_ptr<VulkanBuffer> index_buffer = renderer.makeTransferCommand(mesh_name + "_line_index_buffer"s, "basic_index_resource", indices.data(), index_buffer_size);

	model_data->SetVertexBuffer(std::move(vertex_buffer), vertex_binding);
	model_data->SetIndexBuffer(std::move(index_buffer));
		
    model_data->SetName(mesh_name);
    //model_data->calculateBoundingBox();

    mesh_node->AddMesh(model_data);
    
    std::shared_ptr<ValueBagNode> value_bag_node = std::make_shared<ValueBagNode>(m_scene, new_node->VGetNodeIndex());
    m_scene->addProperty(value_bag_node);

    glm::vec2 resolution = {};
    resolution.x = (float)Application::Get().GetApplicationOptions().ScreenWidth;
    resolution.y = (float)Application::Get().GetApplicationOptions().ScreenHeight;
    value_bag_node->AppendValue("u_resolution"s, sizeof(glm::vec2), &resolution);
    value_bag_node->AppendValue("u_line_width"s, sizeof(float), &line_width);
    glm::vec4 line_color = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
    value_bag_node->AppendValue("u_color"s, sizeof(glm::vec4), &line_color);

	return new_node;
}