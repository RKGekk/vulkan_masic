#include "cubemap_component.h"

#include "transform_component.h"
#include "../../application.h"
#include "../../graphics/vulkan_renderer.h"
#include "../../scene/mesh_node_geometry_generator.h"

#include <cassert>
#include <unordered_map>

const std::string CubemapComponent::g_name = "CubemapComponent";

CubemapComponent::CubemapComponent() {}

CubemapComponent::CubemapComponent(const pugi::xml_node& data) {
    Init(data);
}

CubemapComponent::~CubemapComponent() {}

bool CubemapComponent::VInit(const pugi::xml_node& data) {
    return Init(data);
}

void CubemapComponent::VDelegatePostInit() {}

const std::string& CubemapComponent::VGetName() const {
	return CubemapComponent::g_name;
}

pugi::xml_node CubemapComponent::VGenerateXml() {
	return pugi::xml_node();
}

std::shared_ptr<SceneNode> CubemapComponent::VGetSceneNode() {
    return m_loaded_scene_node;
}

const ComponentDependecyList& CubemapComponent::VGetComponentDependecy() const {
	static const ComponentDependecyList component_dep = {TransformComponent::g_name};
    return component_dep;
}

const std::string& CubemapComponent::GetMXResourceName() {
    return m_mx_resource_name;
}

const std::string& CubemapComponent::GetPXResourceName() {
    return m_px_resource_name;
}

const std::string& CubemapComponent::GetMYResourceName() {
    return m_my_resource_name;
}

const std::string& CubemapComponent::GetPYResourceName() {
    return m_py_resource_name;
}

const std::string& CubemapComponent::GetMZResourceName() {
    return m_mz_resource_name;
}
const std::string& CubemapComponent::GetPZResourceName() {
    return m_pz_resource_name;
}

const std::string& CubemapComponent::GetResourceDirecory() {
    return m_resource_directory;
}

float CubemapComponent::getExtentSize() const {
    return m_extent;
}

void CubemapComponent::setExtentSize(float extent_size) {
    m_extent = extent_size;
}

bool CubemapComponent::Init(const pugi::xml_node& data) {
    using namespace std::literals;

    std::vector<std::string> cubemap_files;
    cubemap_files.reserve(6);

    m_px_resource_name = data.child("cubemap_px_file").child_value();
	if (m_px_resource_name.empty()) return false;
    cubemap_files.push_back(m_px_resource_name);

    m_mx_resource_name = data.child("cubemap_mx_file").child_value();
	if (m_mx_resource_name.empty()) return false;
    cubemap_files.push_back(m_mx_resource_name);

    m_py_resource_name = data.child("cubemap_py_file").child_value();
	if (m_py_resource_name.empty()) return false;
    cubemap_files.push_back(m_py_resource_name);

    m_my_resource_name = data.child("cubemap_my_file").child_value();
	if (m_my_resource_name.empty()) return false;
    cubemap_files.push_back(m_my_resource_name);

    m_pz_resource_name = data.child("cubemap_pz_file").child_value();
	if (m_pz_resource_name.empty()) return false;
    cubemap_files.push_back(m_pz_resource_name);

    m_mz_resource_name = data.child("cubemap_mz_file").child_value();
	if (m_mz_resource_name.empty()) return false;
    cubemap_files.push_back(m_mz_resource_name);

    std::string s_extent = data.child("extent_size").child_value();
    m_extent = std::stof(s_extent);

	std::filesystem::path p(m_px_resource_name);
	m_resource_directory = p.parent_path().string();

    Application& app = Application::Get();
    VulkanRenderer& renderer = Application::GetRenderer();
    const std::shared_ptr<VulkanShadersManager>& shader_manager = renderer.getShadersManager();

    std::shared_ptr<Actor> act = GetOwner();
	std::shared_ptr<TransformComponent> tc = act->GetComponent<TransformComponent>(ActorComponent::GetIdFromName("TransformComponent")).lock();

	const std::shared_ptr<Scene>& scene = tc->GetSceneNode()->GetScene();
	std::shared_ptr<SceneNode> cubemap_transform_scene_node = std::make_shared<SceneNode>(scene, "cubemap_transform"s, glm::mat4(1.0f));
    scene->addProperty(cubemap_transform_scene_node);
	scene->recalculateGlobalTransforms();
	
	MeshNodeGeometryGenerator geometry_gen;
	std::string skin_name = "basic_sky";
	std::shared_ptr<SceneNode> new_node = geometry_gen.GenerateSceneNodeBox(act->GetName() + "_cubemap"s, m_extent, shader_manager, cubemap_transform_scene_node);
	std::shared_ptr<MeshNode> mesh_node = std::dynamic_pointer_cast<MeshNode>(new_node->GetScene()->getProperty(new_node->VGetNodeIndex(), Scene::NODE_TYPE_FLAG_MESH));

    std::shared_ptr<VulkanImageBuffer> cubemap_texture = renderer.makeTransferImgCommand(cubemap_files);

    const std::shared_ptr<ModelData>& cube_model = mesh_node->GetMesh();
    const std::shared_ptr<Material>& cube_material = cube_model->GetMaterial();
    cube_material->SetTexture(Material::TextureType::Diffuse, std::move(cubemap_texture));

	m_loaded_scene_node = new_node;
	Application::Get().GetGameLogic()->GetHumanView()->VGetScene()->AddRenderNode(mesh_node);

	m_initialized = true;

	return !!m_loaded_scene_node;
}