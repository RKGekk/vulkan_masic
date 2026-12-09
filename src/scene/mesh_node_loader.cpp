#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_IMPLEMENTATION
//#include "stb_image_write.h"

#define TINYGLTF_IMPLEMENTATION
#include "mesh_node_loader.h"

#include "../application.h"
#include "../graphics/api/vulkan_device.h"
#include "../graphics/pod/image_buffer_config.h"
#include "../graphics/pod/buffer_config.h"
#include "../graphics/pod/graphics_render_node_config.h"
#include "../graphics/pod/graphics_render_node.h"
#include "../graphics/api/vulkan_image_buffer.h"
#include "../graphics/api/vulkan_buffer.h"
#include "../graphics/vulkan_renderer.h"
#include "../graphics/api/vulkan_resources_manager.h"
#include "../graphics/api/vulkan_command_buffer.h"
#include "../graphics/api/vulkan_command_manager.h"
#include "../tools/memory_utility.h"
#include "light_manager.h"
#include "skeleton_manager.h"
#include "animation_manager.h"

struct TextureMatInfo {
	int index = -1; // required.
	int texCoord; // The set index of texture's TEXCOORD attribute used for
    
	TextureMatInfo() : index(-1), texCoord(0) {}
	bool operator==(const TextureMatInfo&) const;
};

struct SpecularGlossinessMat {
	std::vector<double> diffusefactor; // len = 4. default [1,1,1,1]
	TextureMatInfo diffuseTexture;
	std::vector<double> specularFactor; // len = 3. default [1,1,1]
	double glossinessFactor; // default 1
	TextureMatInfo specularGlossinessTexture;

	SpecularGlossinessMat() : diffusefactor(std::vector<double>{1.0, 1.0, 1.0, 1.0}), specularFactor(std::vector<double>{1.0, 1.0, 1.0}), glossinessFactor(1.0) {}
	bool operator==(const SpecularGlossinessMat&) const;
};

std::unordered_map<MeshNodeLoader::NodeIdx, MeshNodeLoader::NodeIdx> MeshNodeLoader::make_parent_map() const {
    std::unordered_map<NodeIdx, NodeIdx> node_parent_map;
    size_t num_nodes = m_gltf_model.nodes.size();
    for (int node_ct = 0; node_ct < num_nodes; ++node_ct) {
    	const tinygltf::Node& gltf_node = m_gltf_model.nodes.at(node_ct);
        int num_childs = gltf_node.children.size();
        for (int child_ct = 0; child_ct < num_childs; ++child_ct) {
            node_parent_map[gltf_node.children.at(child_ct)] = node_ct;
        }
    }
    return node_parent_map;
}

std::shared_ptr<SceneNode> MeshNodeLoader::ImportSceneNode(const std::filesystem::path& model_path, const std::shared_ptr<VulkanShadersManager>& shader_manager, std::shared_ptr<SceneNode> root_transform) {
	using namespace std::literals;

	Application& app = Application::Get();
    VulkanRenderer& renderer = app.GetRenderer();

	m_model_path = model_path;
	m_import_cpy_cmd_frame = renderer.getLastFrame();
    
    m_device = renderer.GetDevice();
    m_scene = Application::Get().GetGameLogic()->GetHumanView()->VGetScene()->getScene();
	m_shader_manager = shader_manager;
	m_default_vertex_shader_name = "basic_diffuse_vertex_shader"s;

    bool store_original_json_for_extras_and_extensions = true;
    m_gltf_ctx.SetStoreOriginalJSONForExtrasAndExtensions(store_original_json_for_extras_and_extensions);

    bool load_result = false;
    std::string ext = model_path.extension().string().c_str();
    std::string load_error;
    std::string load_warning;
    if (ext.compare(".glb") == 0) {
    	load_result = m_gltf_ctx.LoadBinaryFromFile(&m_gltf_model, &load_error, &load_warning, model_path.string().c_str());
    }
    else {
    	load_result = m_gltf_ctx.LoadASCIIFromFile(&m_gltf_model, &load_error, &load_warning, model_path.string().c_str());
    }

    if (!load_result || m_gltf_model.scenes.empty()) return nullptr;
    
    m_root_node = root_transform;

    if(!m_gltf_model.extensions.empty()) {
	    m_extensions = nlohmann::json::parse(m_gltf_model.extensions_json_string.begin(), m_gltf_model.extensions_json_string.end());
    }

    m_node_parent = make_parent_map();

	if(m_gltf_model.extensions.count("KHR_lights_punctual")) {
		nlohmann::json light_ext = m_extensions["KHR_lights_punctual"];
		for(auto light_el : light_ext["lights"]) {
			m_lights.push_back(GetLightPunctual(light_el));
		}
	}

	if (!m_gltf_model.skins.empty()) {
		for (int skin_ct = 0; const tinygltf::Skin& gltf_skin : m_gltf_model.skins) {
			std::vector<glm::mat4x4> inv_matrices = GetMatrices(gltf_skin);
			for (int joint_ct = 0; int bone_node_idx : gltf_skin.joints) {
				std::string skin_name = m_model_path.string() + "/skin_"s + std::to_string(skin_ct) + "_"s + gltf_skin.name;
				BoneIdentity bone_identity{};
				bone_identity.joint = joint_ct;
				bone_identity.bind_matrix = glm::inverse(inv_matrices[joint_ct]);
				bone_identity.inv_matrix = inv_matrices[joint_ct];
				bone_identity.skin_name = std::move(skin_name);
				bone_identity.skin_id = skin_ct;
				m_skin_inv_map[bone_node_idx].push_back(bone_identity);
				++joint_ct;
			}
			++skin_ct;
		}
	}

	if(!m_gltf_model.animations.empty()) {
		m_node_to_anim_map = make_node_to_anim_map();
		m_node_to_matrix_map = make_node_to_matrix_map();
	}

	if (!m_gltf_model.meshes.empty()) {
		size_t mesh_ct = m_gltf_model.meshes.size();
		m_meshes.resize(mesh_ct);
		for(size_t mesh_idx = 0; mesh_idx < mesh_ct; ++mesh_idx) {
			const tinygltf::Mesh& gltf_mesh = m_gltf_model.meshes[mesh_idx];
			const std::string& mesh_name = gltf_mesh.name;
			size_t num_primitives = gltf_mesh.primitives.size();
			m_meshes[mesh_idx].name = mesh_name;
			m_meshes[mesh_idx].primitives.resize(num_primitives);
    		for (size_t prim_idx = 0; prim_idx < num_primitives; ++prim_idx) {
				const tinygltf::Primitive& primitive = gltf_mesh.primitives[prim_idx];
    			if (!PrimitiveSupported(primitive.mode)) continue;
				std::shared_ptr<ModelData> mesh_model = GetMeshModel(mesh_idx, prim_idx);
				m_meshes[mesh_idx].primitives[prim_idx] = std::move(mesh_model);
			}
		}
	}

	size_t num_scenes = m_gltf_model.scenes.size();
    for (int scene_idx = 0; scene_idx < num_scenes; ++scene_idx) {
    	const tinygltf::Scene gltf_current_scene = m_gltf_model.scenes[scene_idx];
    	size_t num_nodes = gltf_current_scene.nodes.size();
    	for (int node_ct = 0; node_ct < num_nodes; ++node_ct) {
    		NodeIdx node_idx = gltf_current_scene.nodes[node_ct];
    		MakeNodesHierarchy(node_idx, m_root_node);
    	}
    }

	for (int skin_ct = 0; const tinygltf::Skin& gltf_skin : m_gltf_model.skins) {
		std::string skin_name = m_model_path.string() + "/skin_"s + std::to_string(skin_ct) + "_"s + gltf_skin.name;
		m_scene->getSkeletonManager()->recalculate_root_joints(skin_name);
	}

	for (int animation_ct = 0; animation_ct < m_gltf_model.animations.size(); ++animation_ct) {
		const tinygltf::Animation& gltf_current_animation = m_gltf_model.animations[animation_ct];
		m_scene->getAnimationManager()->CalcAnimRoots(gltf_current_animation.name);
	}

	return m_root_node;
}

bool MeshNodeLoader::PrimitiveSupported(int GLTF_primitive_mode) const {
	switch (GLTF_primitive_mode) {
		//case TINYGLTF_MODE_POINTS : return false;
		//case TINYGLTF_MODE_LINE : return false;
		case TINYGLTF_MODE_LINE_LOOP: return false;
		//case TINYGLTF_MODE_LINE_STRIP : return false;
		//case TINYGLTF_MODE_TRIANGLES : return false;
		//case TINYGLTF_MODE_TRIANGLE_STRIP : return false;
		//case TINYGLTF_MODE_TRIANGLE_FAN : return false;
		default: return true;
	}
}

int32_t MeshNodeLoader::getNumVertices(size_t mesh_idx, size_t primitive_idx, const tinygltf::Model& gltf_model) const {
    const tinygltf::Mesh& mesh = gltf_model.meshes[mesh_idx];
    const tinygltf::Primitive& primitive = mesh.primitives[primitive_idx];
	auto pos_semantic_accessor_idx = primitive.attributes.at("POSITION");
	const tinygltf::Accessor& pos_vertex_attrib_accessor = gltf_model.accessors[pos_semantic_accessor_idx];
	int32_t num_vertices = pos_vertex_attrib_accessor.count;
	return num_vertices;
}

int32_t MeshNodeLoader::GetNumVertices(const tinygltf::Primitive& primitive) const {
	auto pos_semantic_accessor_idx = primitive.attributes.at("POSITION");
	const tinygltf::Accessor& pos_vertex_attrib_accessor = m_gltf_model.accessors.at(pos_semantic_accessor_idx);
	int32_t num_vertices = pos_vertex_attrib_accessor.count;
	return num_vertices;
}

int32_t MeshNodeLoader::GetNumPrimitives(const tinygltf::Primitive& primitive) const {
	if(primitive.indices != -1) {
		const tinygltf::Accessor& indices_accessor = m_gltf_model.accessors.at(primitive.indices);
		switch (primitive.mode) {
			case TINYGLTF_MODE_POINTS : return indices_accessor.count;
			case TINYGLTF_MODE_LINE : return indices_accessor.count / 2u;
			case TINYGLTF_MODE_LINE_LOOP: return indices_accessor.count + 1u;
			case TINYGLTF_MODE_LINE_STRIP : return indices_accessor.count;
			case TINYGLTF_MODE_TRIANGLES : return indices_accessor.count / 3u;
			case TINYGLTF_MODE_TRIANGLE_STRIP : return indices_accessor.count - 2u;
			case TINYGLTF_MODE_TRIANGLE_FAN : return indices_accessor.count - 2u;
			default: return 0u;
		}
	}
	else {
		int32_t num_vertices = GetNumVertices(primitive);
		switch (primitive.mode) {
			case TINYGLTF_MODE_POINTS: return num_vertices;
			case TINYGLTF_MODE_LINE: return num_vertices - 1u;
			case TINYGLTF_MODE_LINE_LOOP: return num_vertices;
			case TINYGLTF_MODE_LINE_STRIP: return num_vertices - 1u;
			case TINYGLTF_MODE_TRIANGLES: return num_vertices / 3u;
			case TINYGLTF_MODE_TRIANGLE_STRIP: return num_vertices + 2u;
			case TINYGLTF_MODE_TRIANGLE_FAN: return num_vertices + 2u;
		default: return 0u;
		}
	}
}

VertexAttributeGLSLFormat MeshNodeLoader::getAttribGLSLFormat(const tinygltf::Accessor& gltf_accessor) const {
	if(gltf_accessor.type == TINYGLTF_TYPE_SCALAR && gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_INT) {
		return VertexAttributeGLSLFormat::INT;
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_VEC2 && gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_INT) {
		return VertexAttributeGLSLFormat::INT_VEC2;
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_VEC3 && gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_INT) {
		return VertexAttributeGLSLFormat::INT_VEC3;
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_VEC4 && gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_INT) {
		return VertexAttributeGLSLFormat::INT_VEC4;
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_SCALAR && gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
		return VertexAttributeGLSLFormat::UINT;
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_VEC2 && gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
		return VertexAttributeGLSLFormat::UINT_VEC2;
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_VEC3 && gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
		return VertexAttributeGLSLFormat::UINT_VEC3;
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_VEC4 && gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
		return VertexAttributeGLSLFormat::UINT_VEC4;
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_SCALAR && gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
		return VertexAttributeGLSLFormat::FLOAT;
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_VEC2 && gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
		return VertexAttributeGLSLFormat::FLOAT_VEC2;
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_VEC3 && gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
		return VertexAttributeGLSLFormat::FLOAT_VEC3;
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_VEC4 && gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
		return VertexAttributeGLSLFormat::FLOAT_VEC4;
	}
	else {
		return VertexAttributeGLSLFormat::FLOAT;
	}
}


VkFormat MeshNodeLoader::getAttribVkFormat(const tinygltf::Accessor& gltf_accessor) const {
	if(gltf_accessor.type == TINYGLTF_TYPE_SCALAR) {
		if(gltf_accessor.normalized) {
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
				return VK_FORMAT_R8_UNORM;
			}
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_BYTE) {
				return VK_FORMAT_R8_SNORM;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
				return VK_FORMAT_R16_UNORM;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_SHORT) {
				return VK_FORMAT_R16_SNORM;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
				return VK_FORMAT_R32_UINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_INT) {
				return VK_FORMAT_R32_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
				return VK_FORMAT_R32_SFLOAT;
			}
		}
		else {
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
			return VK_FORMAT_R8_UINT;
			}
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_BYTE) {
				return VK_FORMAT_R8_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
				return VK_FORMAT_R16_UINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_SHORT) {
				return VK_FORMAT_R16_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
				return VK_FORMAT_R32_UINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_INT) {
				return VK_FORMAT_R32_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
				return VK_FORMAT_R32_SFLOAT;
			}
		}
		
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_VEC2) {
		if(gltf_accessor.normalized) {
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
				return VK_FORMAT_R8G8_UNORM;
			}
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_BYTE) {
				return VK_FORMAT_R8G8_SNORM;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
				return VK_FORMAT_R16G16_UNORM;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_SHORT) {
				return VK_FORMAT_R16G16_SNORM;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
				return VK_FORMAT_R32G32_UINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_INT) {
				return VK_FORMAT_R32G32_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
				return VK_FORMAT_R32G32_SFLOAT;
			}
		}
		else {
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
				return VK_FORMAT_R8G8_UINT;
			}
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_BYTE) {
				return VK_FORMAT_R8G8_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
				return VK_FORMAT_R16G16_UINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_SHORT) {
				return VK_FORMAT_R16G16_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
				return VK_FORMAT_R32G32_UINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_INT) {
				return VK_FORMAT_R32G32_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
				return VK_FORMAT_R32G32_SFLOAT;
			}
		}
		
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_VEC3) {
		if(gltf_accessor.normalized) {
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
				return VK_FORMAT_R8G8B8_UNORM;
			}
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_BYTE) {
				return VK_FORMAT_R8G8B8_SNORM;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
				return VK_FORMAT_R16G16B16_UNORM;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_SHORT) {
				return VK_FORMAT_R16G16B16_SNORM;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
				return VK_FORMAT_R32G32B32_UINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_INT) {
				return VK_FORMAT_R32G32B32_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
				return VK_FORMAT_R32G32B32_SFLOAT;
			}
		}
		else {
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
				return VK_FORMAT_R8G8B8_UINT;
			}
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_BYTE) {
				return VK_FORMAT_R8G8B8_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
				return VK_FORMAT_R16G16B16_UINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_SHORT) {
				return VK_FORMAT_R16G16B16_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
				return VK_FORMAT_R32G32B32_UINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_INT) {
				return VK_FORMAT_R32G32B32_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
				return VK_FORMAT_R32G32B32_SFLOAT;
			}
		}
	}
	else if(gltf_accessor.type == TINYGLTF_TYPE_VEC4) {
		if(gltf_accessor.normalized) {
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
				return VK_FORMAT_R8G8B8A8_UNORM;
			}
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_BYTE) {
				return VK_FORMAT_R8G8B8A8_SNORM;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
				return VK_FORMAT_R16G16B16A16_UNORM;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_SHORT) {
				return VK_FORMAT_R16G16B16A16_SNORM;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
				return VK_FORMAT_R32G32B32A32_UINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_INT) {
				return VK_FORMAT_R32G32B32A32_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
				return VK_FORMAT_R32G32B32A32_SFLOAT;
			}
		}
		else {
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE) {
				return VK_FORMAT_R8G8B8A8_UINT;
			}
			if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_BYTE) {
				return VK_FORMAT_R8G8B8A8_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) {
				return VK_FORMAT_R16G16B16A16_UINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_SHORT) {
				return VK_FORMAT_R16G16B16A16_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT) {
				return VK_FORMAT_R32G32B32A32_UINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_INT) {
				return VK_FORMAT_R32G32B32A32_SINT;
			}
			else if(gltf_accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT) {
				return VK_FORMAT_R32G32B32A32_SFLOAT;
			}
		}
	}
	return VK_FORMAT_R8G8B8A8_UNORM;
}


VertexFormat MeshNodeLoader::GetVertexFormatFromMesh(std::map<std::string, int> attributes) const {
	VertexFormat format{};
	std::vector<std::string> attributes_seq(attributes.size());
	for (const auto &[semantic_name_str, accessor] : attributes) {
		const tinygltf::Accessor& pos_vertex_attrib_accessor = m_gltf_model.accessors.at(accessor);
		VkFormat attrib_vk_format = getAttribVkFormat(pos_vertex_attrib_accessor);
		VertexAttributeGLSLFormat attrib_glsl_format = getAttribGLSLFormat(pos_vertex_attrib_accessor);
		SemanticName semantic_name;
		semantic_name.init(semantic_name_str);
		format.addVertexAttribute(semantic_name, attrib_glsl_format, attrib_vk_format, "");
	}
	return format;
}

VkIndexType MeshNodeLoader::getIndexType(int accessor_component_type) const {
    switch (accessor_component_type) {
        case TINYGLTF_COMPONENT_TYPE_BYTE : return VK_INDEX_TYPE_UINT8_EXT;
        case TINYGLTF_COMPONENT_TYPE_SHORT : return VK_INDEX_TYPE_UINT16;
        case TINYGLTF_COMPONENT_TYPE_INT : return VK_INDEX_TYPE_UINT32;

        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE : return VK_INDEX_TYPE_UINT8_EXT;
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT : return VK_INDEX_TYPE_UINT16;
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT : return VK_INDEX_TYPE_UINT32;
        
        default: return VK_INDEX_TYPE_UINT32;
    }
}

VkPrimitiveTopology MeshNodeLoader::getTopology(int gltf_topology_mode) const {
	switch(gltf_topology_mode) {
		case TINYGLTF_MODE_POINTS : return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
		case TINYGLTF_MODE_LINE : return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
		//case TINYGLTF_MODE_LINE_LOOP : return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
		case TINYGLTF_MODE_LINE_STRIP : return VK_PRIMITIVE_TOPOLOGY_LINE_STRIP;
		case TINYGLTF_MODE_TRIANGLES : return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
		case TINYGLTF_MODE_TRIANGLE_STRIP : return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
		case TINYGLTF_MODE_TRIANGLE_FAN : return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN;
		default : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	}
	return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
}

std::shared_ptr<ModelData> MeshNodeLoader::GetMeshModel(size_t mesh_idx, size_t prim_idx) const {
	Application& app = Application::Get();
    VulkanRenderer& renderer = app.GetRenderer();
	std::shared_ptr<VulkanResourcesManager>& resources_manager = renderer.getResourcesManager();

	const tinygltf::Mesh& gltf_mesh = m_gltf_model.meshes[mesh_idx];
	const tinygltf::Primitive& gltf_primitive = gltf_mesh.primitives[prim_idx];

	std::shared_ptr<ModelData> model_data = std::make_shared<ModelData>();
	if(gltf_primitive.mode != -1) {
		model_data->SetPrimitiveTopology(getTopology(gltf_primitive.mode));
	}
	else {
		model_data->SetPrimitiveTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
	}

	size_t num_vertices = GetNumVertices(gltf_primitive);
	const std::string& mesh_name = gltf_mesh.name;

	int gltf_material_idx = gltf_primitive.material;
	const tinygltf::Material& gltf_material = m_gltf_model.materials[gltf_material_idx];
	std::string gltf_material_name = gltf_material.name.c_str();
	std::string render_name = GraphicsRenderNode::makeRenderNodeName(gltf_material_name);
	const std::shared_ptr<GraphicsRenderNodeConfig>& render_node_cfg = renderer.getFrameData(0)->render_graph->getGraphicsRenderNodeConfig(render_name);
	const std::shared_ptr<VulkanPipeline>& pipeline = render_node_cfg->getPipeline();
	const std::shared_ptr<ShaderSignature>& shader_signature = pipeline->getShader(VK_SHADER_STAGE_VERTEX_BIT)->getShaderSignature();
	VertexFormat::BindingNum vertex_binding = shader_signature->getFirstInputAttribute([](const VertexFormat& vf){ return vf.getInputRate() == VkVertexInputRate::VK_VERTEX_INPUT_RATE_VERTEX; });

	std::string idx_buff_name = m_model_path.string() + "/"s + mesh_name + "_index_buffer_primitive_"s + std::to_string(prim_idx);
	std::string idx_buff_type_name = shader_signature->getIndexBufferResourceType();
	VkIndexType idx_type = shader_signature->getIndexType();
	if (gltf_primitive.indices != -1 && render_node_cfg->getDrawType() == GraphicsRenderNodeConfig::DrawType::DRAW_INDEXED) {
		int indices_accessor_idx = gltf_primitive.indices;
    	const tinygltf::Accessor& indices_accessor = m_gltf_model.accessors[indices_accessor_idx];
		int indices_component_type = indices_accessor.componentType;
    	std::shared_ptr<CpuResource> indices = GetIndices(indices_accessor, idx_type);
		std::shared_ptr<VulkanBuffer> index_buffer = renderer.makeTransferCommand(idx_buff_name, idx_buff_type_name, indices);
		model_data->SetIndexBuffer(std::move(index_buffer));
    }
	else if (render_node_cfg->getDrawType() == GraphicsRenderNodeConfig::DrawType::DRAW_INDEXED){
		size_t raw_sz = idx_type == VK_INDEX_TYPE_UINT16 ? num_vertices * 2u : num_vertices * 4u;
		std::vector<char> raw_idx_buff(raw_sz);
		if(idx_type == VK_INDEX_TYPE_UINT16) {
			for(uint16_t i = 0u; i < num_vertices; ++i) {
				pack_uint16_le(raw_idx_buff, i);
			}
		}
		else if (idx_type == VK_INDEX_TYPE_UINT32) {
			for(uint32_t i = 0u; i < num_vertices; ++i) {
				pack_uint16_le(raw_idx_buff, i);
			}
		}
		std::shared_ptr<CpuResource> idx_buff = std::make_shared<CpuResource>(idx_buff_name + "CPU"s);
		idx_buff->init(raw_idx_buff);
		std::shared_ptr<VulkanBuffer> index_buffer = renderer.makeTransferCommand(idx_buff_name, idx_buff_type_name, idx_buff);
		model_data->SetIndexBuffer(std::move(index_buffer));
    }

	model_data->SetShaderSignature(shader_signature);
    std::shared_ptr<Material> prop_set = MakePropertySet(gltf_primitive);
    //VertexFormat vertex_format = GetVertexFormat(primitive.attributes);
	model_data->SetMaterial(std::move(prop_set));

	std::shared_ptr<CpuResource> vtx_resource = GetVertices(gltf_primitive, shader_signature->getInputAttributes(vertex_binding));
	std::string vtx_buff_name = m_model_path.string() + "/"s + mesh_name + "_vertex_buffer_primitive_"s + std::to_string(prim_idx);
	std::shared_ptr<VulkanBuffer> vertex_buffer = renderer.makeTransferCommand(vtx_buff_name, "basic_vertex_resource", vtx_resource);
	model_data->SetVertexBuffer(std::move(vertex_buffer), vertex_binding);
		
    model_data->SetName(m_model_path.string() + "/node_"s + mesh_name + "/primitive_"s + std::to_string(prim_idx));
    //model_data->calculateBoundingBox();

	return model_data;
}

std::shared_ptr<MeshNode> MeshNodeLoader::MakeRenderNode(const tinygltf::Node& gltf_node, Scene::NodeIndex node) {
	using namespace std::literals;

	if(gltf_node.mesh == -1) return nullptr;
	const tinygltf::Mesh& gltf_mesh = m_gltf_model.meshes[gltf_node.mesh];

    std::shared_ptr<MeshNode> mesh_node = std::make_shared<MeshNode>(m_scene, node);
	m_scene->addProperty(mesh_node);
    const std::string& mesh_name = gltf_mesh.name;
	
	if(gltf_node.skin != -1) {
		const tinygltf::Skin& gltf_skin = m_gltf_model.skins[gltf_node.skin];
		//mesh_node->SetSkinName(gltf_skin.name);
		std::string skin_name = m_model_path.string() + "/skin_"s + std::to_string(gltf_node.skin) + "_"s + gltf_skin.name;
		mesh_node->SetSkinName(std::move(skin_name));
	}
    size_t num_primitives = gltf_mesh.primitives.size();
    for (size_t prim_idx = 0; prim_idx < num_primitives; ++prim_idx) {
		std::shared_ptr<ModelData> model_data = m_meshes[gltf_node.mesh].primitives[prim_idx];
    	mesh_node->AddMesh(std::move(model_data));
    }

	std::shared_ptr<ValueBagNode> value_bag_node = std::make_shared<ValueBagNode>(m_scene, node);
    m_scene->addProperty(value_bag_node);

    glm::vec2 resolution = {};
    resolution.x = (float)Application::Get().GetApplicationOptions().ScreenWidth;
    resolution.y = (float)Application::Get().GetApplicationOptions().ScreenHeight;
    value_bag_node->AppendValue("u_resolution"s, sizeof(glm::vec2), &resolution);

    return mesh_node;
}

std::shared_ptr<BoneNode> MeshNodeLoader::MakeBoneNode(NodeIdx gltf_node_idx, Scene::NodeIndex node) {
	using namespace std::literals;
	std::shared_ptr<BoneNode> bone_node = std::make_shared<BoneNode>(m_scene, node);
	//bone_node->setBindMatrice(bone_node->Get().ToParent());
	for (const BoneIdentity& bone_identity : m_skin_inv_map[gltf_node_idx]) {

		BoneNode::BoneData bone_data = {bone_identity.bind_matrix, bone_identity.inv_matrix, bone_identity.joint, m_root_node};
		bone_node->setBoneData(bone_data, bone_identity.skin_name);
	}

	m_scene->addProperty(bone_node);
	return bone_node;
}

std::shared_ptr<AnimationNode> MeshNodeLoader::MakeAnimationNode(NodeIdx gltf_node_idx, Scene::NodeIndex node) {
	using namespace std::literals;
	std::shared_ptr<AnimationNode> animation_node = std::make_shared<AnimationNode>(m_scene, node);

	for (const auto&[anim_idx, matrix_anim] : m_node_to_matrix_map[gltf_node_idx]) {
		const tinygltf::Animation& gltf_current_animation = m_gltf_model.animations[anim_idx];
		animation_node->addAnimation(gltf_current_animation.name, matrix_anim);
	}

	m_scene->addProperty(animation_node);
	return animation_node;
}

std::shared_ptr<LightNode> MeshNodeLoader::MakeLightNode(const tinygltf::Node& gltf_node, Scene::NodeIndex node) {
	using namespace std::literals;

	nlohmann::json node_ext = nlohmann::json::parse(gltf_node.extensions_json_string.begin(), gltf_node.extensions_json_string.end());
	int gltf_light_idx = node_ext["KHR_lights_punctual"]["light"].get<int>();
	const LightPunctual& light_data = m_lights[gltf_light_idx];

    std::shared_ptr<LightNode> light_node = std::make_shared<LightNode>(m_scene, node);

    //const std::string& light_name = gltf_node.name;
	//light_node->SetName(light_name);

	if (light_data.type == "spot") light_node->setLightType(LightNode::LightType::SPOT);
	else if (light_data.type == "point") light_node->setLightType(LightNode::LightType::POINT);
	else light_node->setLightType(LightNode::LightType::DIRECTIONAL);

	glm::vec3 light_color = GetColor3FromFloatVec(light_data.color);
	float sdr_cf = 1.0f;
	if (light_data.type == "directional") {
		sdr_cf = glm::min(light_data.intensity / 10000.0f, 1.0f);
	}
	else {
		sdr_cf = glm::min(light_data.intensity / 20000.0f, 1.0f);
	}
	light_color *= sdr_cf;

	light_node->setStrength(light_color);

	if (light_data.type == "spot") {
		float phy = light_data.outerConeAngle;
		light_node->setOuterAngle(phy);

		float theta = light_data.innerConeAngle;
		light_node->setInnerAngle(theta);
	}

	light_node->setFalloffStart(light_data.range * 0.05f);
	light_node->setFalloffEnd(light_data.range);

	m_scene->addProperty(light_node);
	return light_node;
}

std::shared_ptr<SceneNode> MeshNodeLoader::MakeSingleNode(const tinygltf::Node& gltf_node, Scene::NodeIndex parent, const std::shared_ptr<Scene>& scene) {
    std::shared_ptr<SceneNode> transform_node = std::make_shared<SceneNode>(scene, gltf_node.name, parent);
    scene->addProperty(transform_node);
	glm::mat4x4 mat = MakeMatrix(gltf_node);
	const std::string& gltf_node_name = gltf_node.name;

	transform_node->SetTransform(mat);
	transform_node->SetName(gltf_node_name);

	return transform_node;
}

std::shared_ptr<SceneNode> MeshNodeLoader::MakeSingleNode(Scene::NodeIndex parent, const std::shared_ptr<Scene>& scene, glm::mat4x4 transform) {
	std::shared_ptr<SceneNode> transform_node = std::make_shared<SceneNode>(scene, Scene::NO_NAME, parent);
    scene->addProperty(transform_node);

	transform_node->SetTransform(transform);

	return transform_node;
}

glm::mat4x4 MeshNodeLoader::MakeMatrix(const tinygltf::Node& gltf_node) const {
	if(gltf_node.matrix.empty()) {
		return MakeMatrix(gltf_node.scale, gltf_node.rotation, gltf_node.translation);
	}
	else {
		return MakeMatrix(gltf_node.matrix);
	}
}

glm::mat4x4 MeshNodeLoader::MakeMatrix(const std::vector<double>& mat) const {
	// return glm::mat4x4(
	// 	mat[0],  mat[1],  mat[2],  mat[3],
	// 	mat[4],  mat[5],  mat[6],  mat[7],
	// 	mat[8],  mat[9],  mat[10], mat[11],
	// 	mat[12], mat[13], mat[14], mat[15]
	// );
	return glm::mat4x4(
		mat[0], mat[4], mat[8],  mat[12],
		mat[1], mat[5], mat[9],  mat[13],
		mat[2], mat[6], mat[10], mat[14],
		mat[3], mat[7], mat[11], mat[15]
	);
}

glm::mat4x4 MeshNodeLoader::MakeMatrix(const std::vector<double>& scale, const std::vector<double>& rotation, const std::vector<double>& translation) const {
	glm::mat4x4 S = glm::mat4x4(1.0);
	if (scale.size()) {
		S = glm::scale(S, glm::vec3((float)scale[0], (float)scale[1], (float)scale[2]));
	}

	glm::mat4x4 R = glm::mat4x4(1.0);
	if (rotation.size()) {
		glm::quat q((float)rotation[3], (float)rotation[0], (float)rotation[1], (float)rotation[2]);
		R = glm::toMat4(glm::normalize(q));
	}

	glm::mat4x4 T = glm::mat4x4(1.0);;
	if (translation.size()) {
		T = glm::translate(T, glm::vec3((float)translation[0], (float)translation[1], (float)translation[2]));
	}

	//return  S * R * T;
	return T * R * S;
}

std::vector<glm::mat4x4> MeshNodeLoader::GetMatrices(const tinygltf::Skin& gltf_skin) const {
	const int matrice_accessor_idx = gltf_skin.inverseBindMatrices;
	std::vector<glm::mat4x4> inv_matrices = {};
	if (matrice_accessor_idx == -1) {
		inv_matrices = std::vector<glm::mat4x4>(gltf_skin.joints.size(), glm::mat4x4(1.0f));
	}
	else {
		const tinygltf::Accessor inv_matrix_accessor = m_gltf_model.accessors.at(matrice_accessor_idx);
		inv_matrices = GetMatrices(inv_matrix_accessor);
	}
	return inv_matrices;
}

std::vector<glm::mat4x4> MeshNodeLoader::GetMatrices(const tinygltf::Accessor& matrices_accessor) const {
	int32_t matrice_element_size = tinygltf::GetComponentSizeInBytes(matrices_accessor.componentType);
	int32_t num_elements_in_matrice_type = tinygltf::GetNumComponentsInType(matrices_accessor.type);
	int32_t num_of_elements_to_copy = num_elements_in_matrice_type;

	size_t matrice_view_idx = matrices_accessor.bufferView;
	const tinygltf::BufferView& matrice_view = m_gltf_model.bufferViews[matrice_view_idx];
	size_t matrice_buffer_idx = matrice_view.buffer;
	const tinygltf::Buffer& matrice_buffer = m_gltf_model.buffers[matrice_buffer_idx];

	const unsigned char* begin_ptr = matrice_buffer.data.data();
	size_t buffer_offset_bytes = matrices_accessor.byteOffset + matrice_view.byteOffset;
	size_t buffer_stride_bytes = matrice_view.byteStride ? matrice_view.byteStride : matrice_element_size * num_elements_in_matrice_type;
	size_t elements_count = matrices_accessor.count;

	std::vector<glm::mat4x4> matrices = {};
	matrices.reserve(elements_count);
	std::vector<float> matrice(num_of_elements_to_copy);
	for (size_t current_element = 0u; current_element < elements_count; ++current_element) {
		for (int32_t current_component_num = 0; current_component_num < num_of_elements_to_copy; ++current_component_num) {
			const unsigned char* raw_data_ptr = begin_ptr + buffer_offset_bytes + current_element * buffer_stride_bytes + current_component_num * matrice_element_size;
			float vertex_attrib_element = GetAttribute<float>(raw_data_ptr, matrices_accessor.componentType);
			matrice[current_component_num] = vertex_attrib_element;
		}
		if(num_of_elements_to_copy == 16) {
			glm::mat4x4 uni_matrix(
				matrice[0],  matrice[1],  matrice[2],  matrice[3],
				matrice[4],  matrice[5],  matrice[6],  matrice[7],
				matrice[8],  matrice[9],  matrice[10], matrice[11],
				matrice[12], matrice[13], matrice[14], matrice[15]
			);
			matrices.push_back(uni_matrix);
		}
		else {
			glm::mat4x4 uni_matrix(
				matrice[0], matrice[1], matrice[2], 0.0,
				matrice[3], matrice[4], matrice[5], 0.0,
				matrice[6], matrice[7], matrice[8], 0.0,
				0.0,        0.0,        0.0,        0.0
			);
			matrices.push_back(uni_matrix);
		}
		// if(num_of_elements_to_copy == 16) {
		// 	glm::mat4x4 uni_matrix(
		// 		matrice[0], matrice[4], matrice[8],  matrice[12],
		// 		matrice[1], matrice[5], matrice[9],  matrice[13],
		// 		matrice[2], matrice[6], matrice[10], matrice[14],
		// 		matrice[3], matrice[7], matrice[11], matrice[15]
		// 	);
		// 	matrices.push_back(uni_matrix);
		// }
		// else {
		// 	glm::mat4x4 uni_matrix(
		// 		matrice[0], matrice[3], matrice[6], 0.0,
		// 		matrice[1], matrice[4], matrice[7], 0.0,
		// 		matrice[2], matrice[5], matrice[8], 0.0,
		// 		0.0,        0.0,        0.0,        0.0
		// 	);
		// 	matrices.push_back(uni_matrix);
		// }
	}

	return matrices;
}

std::vector<glm::quat> MeshNodeLoader::GetLinearRotationAnimData(const tinygltf::Accessor& rotation_accessor) const {
	size_t rotation_view_idx = rotation_accessor.bufferView;
	const tinygltf::BufferView& rotation_view = m_gltf_model.bufferViews.at(rotation_view_idx);
	size_t rotation_buffer_idx = rotation_view.buffer;
	const tinygltf::Buffer& rotation_buffer = m_gltf_model.buffers.at(rotation_buffer_idx);

	const glm::quat* begin_ptr = reinterpret_cast<const glm::quat*>(rotation_buffer.data.data() + rotation_view.byteOffset);
	std::vector<glm::quat> rotations(begin_ptr, begin_ptr + rotation_accessor.count);

	return rotations;
}

std::vector<MeshNodeLoader::CubicSplineQuat> MeshNodeLoader::GetCubicRotationAnimData(const tinygltf::Accessor& rotation_accessor) const {
	size_t rotation_view_idx = rotation_accessor.bufferView;
	const tinygltf::BufferView& rotation_view = m_gltf_model.bufferViews.at(rotation_view_idx);
	size_t rotation_buffer_idx = rotation_view.buffer;
	const tinygltf::Buffer& rotation_buffer = m_gltf_model.buffers.at(rotation_buffer_idx);

	const CubicSplineQuat* begin_ptr = reinterpret_cast<const CubicSplineQuat*>(rotation_buffer.data.data() + rotation_view.byteOffset);
	std::vector<CubicSplineQuat> rotations(begin_ptr, begin_ptr + rotation_accessor.count / 3);

	return rotations;
}

std::vector<glm::vec3> MeshNodeLoader::GetLinearTranslationAnimData(const tinygltf::Accessor& translation_accessor) const {
	int32_t translation_element_size = tinygltf::GetComponentSizeInBytes(translation_accessor.componentType);
	int32_t num_of_elements_in_type = tinygltf::GetNumComponentsInType(translation_accessor.type);
	size_t translation_view_idx = translation_accessor.bufferView;
	const tinygltf::BufferView& translation_view = m_gltf_model.bufferViews.at(translation_view_idx);
	size_t buffer_stride_bytes = translation_view.byteStride ? translation_view.byteStride : translation_element_size * num_of_elements_in_type;
	size_t translation_buffer_idx = translation_view.buffer;
	const tinygltf::Buffer& translation_buffer = m_gltf_model.buffers.at(translation_buffer_idx);

	//const glm::vec3* begin_ptr = reinterpret_cast<const glm::vec3*>(translation_buffer.data.data() + translation_view.byteOffset);
	//std::vector<glm::vec3> translations(begin_ptr, begin_ptr + translation_accessor.count);
	size_t ct = translation_accessor.count;
	std::vector<glm::vec3> translations(ct);
	for(size_t i = 0u; i < ct; ++i) {
		const float* current_ptr = reinterpret_cast<const float*>(translation_buffer.data.data() + translation_view.byteOffset + (i * buffer_stride_bytes));
		translations[i].x = current_ptr[0];
		translations[i].y = current_ptr[1];
		translations[i].z = current_ptr[2];
	}

	return translations;
}

std::vector<MeshNodeLoader::CubicSplineVec3> MeshNodeLoader::GetCubicTranslationAnimData(const tinygltf::Accessor& translation_accessor) const {
	size_t translation_view_idx = translation_accessor.bufferView;
	const tinygltf::BufferView& translation_view = m_gltf_model.bufferViews.at(translation_view_idx);
	size_t translation_buffer_idx = translation_view.buffer;
	const tinygltf::Buffer& translation_buffer = m_gltf_model.buffers.at(translation_buffer_idx);

	const CubicSplineVec3* begin_ptr = reinterpret_cast<const CubicSplineVec3*>(translation_buffer.data.data() + translation_view.byteOffset);
	std::vector<CubicSplineVec3> translations(begin_ptr, begin_ptr + translation_accessor.count / 3);

	return translations;
}

void MeshNodeLoader::MakeNodesHierarchy(NodeIdx current_node_idx, std::shared_ptr<SceneNode> parent) {
	const tinygltf::Node& gltf_node = m_gltf_model.nodes[current_node_idx];
	bool is_current_bone = m_skin_inv_map.count(current_node_idx);
	bool is_current_has_anim = m_node_to_anim_map.count(current_node_idx);

	std::shared_ptr<SceneNode> transform_node;

	if(gltf_node.skin == -1) {
		transform_node = MakeSingleNode(gltf_node, parent->VGetNodeIndex(), m_scene);
	}
	else {
		//transform_node = MakeSingleNode(parent->VGetNodeIndex(), m_scene, glm::mat4x4(1.0f));
		transform_node = MakeSingleNode(m_root_node->VGetNodeIndex(), m_scene, glm::mat4x4(1.0f));
		//transform_node = MakeSingleNode(m_root_node->VGetNodeIndex(), m_scene, m_root_node->Get().FromParent());
	}
	
	if (gltf_node.mesh != -1) {
		//const tinygltf::Mesh& gltf_mesh = m_gltf_model.meshes[gltf_node.mesh];
		MakeRenderNode(gltf_node, transform_node->VGetNodeIndex());
		transform_node->GetScene()->getLightManager()->DecorateValueBag(transform_node);
	}

	if(HaveLightExt(gltf_node)) {
		MakeLightNode(gltf_node, transform_node->VGetNodeIndex());
	}

	if(is_current_bone) {
		MakeBoneNode(current_node_idx, transform_node->VGetNodeIndex());
		//MakeBoneNode(current_node_idx, m_scene->getRootNode()->VGetNodeIndex());
	}

	if(is_current_has_anim) {
		MakeAnimationNode(current_node_idx, transform_node->VGetNodeIndex());
	}

	size_t child_ct = gltf_node.children.size();
	for (size_t current_child_ct = 0u; current_child_ct < child_ct; ++current_child_ct) {
		int current_child_idx = gltf_node.children[current_child_ct];
		//const tinygltf::Node& child_gltf_node = m_gltf_model.nodes[current_child_idx];
		MakeNodesHierarchy(current_child_idx, transform_node);
	}
}

// void MeshNodeLoader::MakeBonesHierarchy(NodeIdx current_node_idx, std::shared_ptr<SceneNode> parent) {

// }

// MeshNodeLoader::NodeIdx MeshNodeLoader::getSkinRoot(MeshNodeLoader::SkinIdx skin_idx) const {
// 	const tinygltf::Skin& gltf_skin = m_gltf_model.skins[skin_idx];
// }

std::unordered_map<MeshNodeLoader::NodeIdx, std::unordered_map<MeshNodeLoader::AnimationIdx, std::vector<MeshNodeLoader::AnimationChannelIdx>>> MeshNodeLoader::make_node_to_anim_map() const {
	std::unordered_map<NodeIdx, std::unordered_map<AnimationIdx, std::vector<AnimationChannelIdx>>> node_to_anim_map;
	size_t num_animations = m_gltf_model.animations.size();
	for (int animation_ct = 0; animation_ct < num_animations; ++animation_ct) {
		const tinygltf::Animation& gltf_current_animation = m_gltf_model.animations.at(animation_ct);
		size_t num_channels = gltf_current_animation.channels.size();
		for (int channel_ct = 0; channel_ct < num_channels; ++channel_ct) {
			const tinygltf::AnimationChannel& gltf_anim_channel = gltf_current_animation.channels.at(channel_ct);
			node_to_anim_map[gltf_anim_channel.target_node][animation_ct].push_back(channel_ct);
		}
	}

	return node_to_anim_map;
}

std::unordered_map<MeshNodeLoader::NodeIdx, std::unordered_map<MeshNodeLoader::AnimationIdx, std::shared_ptr<MatrixAnimation>>> MeshNodeLoader::make_node_to_matrix_map() const {
	std::unordered_map<NodeIdx, std::unordered_map<AnimationIdx, std::shared_ptr<MatrixAnimation>>> node_to_matrix_map;
	for (const auto&[node_idx, node_to_anim_map] : m_node_to_anim_map) {
		for(const auto&[anim_idx, channels_vec] : node_to_anim_map) {
			std::shared_ptr<MatrixAnimation> anim_matrix = make_anim_matrix(anim_idx, node_idx);
			node_to_matrix_map[node_idx][anim_idx] = std::move(anim_matrix);
		}
	}

	return node_to_matrix_map;
}

std::shared_ptr<MatrixAnimation> MeshNodeLoader::make_anim_matrix(AnimationIdx animation_idx, NodeIdx node_idx) const {
	using namespace std::literals;
	if(!m_node_to_anim_map.contains(node_idx)) return nullptr;
	
	const tinygltf::Animation& gltf_animation = m_gltf_model.animations.at(animation_idx);
	std::shared_ptr<MatrixAnimation> matrix_anim = std::make_shared<MatrixAnimation>();
	for (AnimationChannelIdx channel_idx : m_node_to_anim_map.at(node_idx).at(animation_idx)) {
		const tinygltf::AnimationChannel& gltf_anim_channel = gltf_animation.channels[channel_idx];
		if(gltf_anim_channel.target_node != node_idx) continue;

		int anim_sampler_idx = gltf_anim_channel.sampler;
		const tinygltf::AnimationSampler& anim_sampler = gltf_animation.samplers[anim_sampler_idx];
		std::vector<float> timeline = GetTimeline(m_gltf_model.accessors[anim_sampler.input]);

		int anim_out_accessor_idx = anim_sampler.output;
		const tinygltf::Accessor& anim_out_accessor = m_gltf_model.accessors[anim_out_accessor_idx];
		if(gltf_anim_channel.target_path == "translation"s) {
			if(anim_sampler.interpolation == "LINEAR"s) {
				std::vector<glm::vec3> translations = GetLinearTranslationAnimData(anim_out_accessor);
				for(int t = 0; t < translations.size(); ++t) {
					KeyframeMatrixTranslation trans_key_frame{};
					trans_key_frame.InterpolationType = KeyFrameInterpolationType::LINEAR;
					trans_key_frame.TimePos = timeline[t];
					trans_key_frame.Translation = translations[t];

					matrix_anim->TranslationKeyframes.push_back(trans_key_frame);
				}
			}
			else if(anim_sampler.interpolation == "STEP"s) {
				std::vector<glm::vec3> translations = GetLinearTranslationAnimData(anim_out_accessor);
				for(int t = 0; t < translations.size(); ++t) {
					KeyframeMatrixTranslation trans_key_frame{};
					trans_key_frame.InterpolationType = KeyFrameInterpolationType::STEP;
					trans_key_frame.TimePos = timeline[t];
					trans_key_frame.Translation = translations[t];

					matrix_anim->TranslationKeyframes.push_back(trans_key_frame);
				}
			}
			else if(anim_sampler.interpolation == "CUBICSPLINE"s) {
				std::vector<CubicSplineVec3> translations = GetCubicTranslationAnimData(anim_out_accessor);
				for(int t = 0; t < translations.size(); ++t) {
					KeyframeMatrixTranslation trans_key_frame{};
					trans_key_frame.InterpolationType = KeyFrameInterpolationType::CUBICSPLINE;
					trans_key_frame.TimePos = timeline[t];
					trans_key_frame.Translation = translations[t].value;
					trans_key_frame.inTangent = translations[t].inTangent;
					trans_key_frame.outTangent = translations[t].outTangent;

					matrix_anim->TranslationKeyframes.push_back(trans_key_frame);
				}
			}
		}
		else if(gltf_anim_channel.target_path == "rotation"s){
			if(anim_sampler.interpolation == "LINEAR"s) {
				std::vector<glm::quat> rotations = GetLinearRotationAnimData(anim_out_accessor);
				for(int t = 0; t < rotations.size(); ++t) {
					KeyframeMatrixRotation rot_key_frame{};
					rot_key_frame.InterpolationType = KeyFrameInterpolationType::LINEAR;
					rot_key_frame.TimePos = timeline[t];
					rot_key_frame.RotationQuat = rotations[t];

					matrix_anim->RotationKeyframes.push_back(rot_key_frame);
				}
			}
			else if(anim_sampler.interpolation == "STEP"s) {
				std::vector<glm::vec3> rotations = GetLinearTranslationAnimData(anim_out_accessor);
				for(int t = 0; t < rotations.size(); ++t) {
					std::vector<glm::quat> rotations = GetLinearRotationAnimData(anim_out_accessor);
					for(int t = 0; t < rotations.size(); ++t) {
						KeyframeMatrixRotation rot_key_frame{};
						rot_key_frame.InterpolationType = KeyFrameInterpolationType::STEP;
						rot_key_frame.TimePos = timeline[t];
						rot_key_frame.RotationQuat = rotations[t];

						matrix_anim->RotationKeyframes.push_back(rot_key_frame);
					}
				}
			}
			else if(anim_sampler.interpolation == "CUBICSPLINE"s) {
				std::vector<CubicSplineQuat> rotations = GetCubicRotationAnimData(anim_out_accessor);
				for(int t = 0; t < rotations.size(); ++t) {
					KeyframeMatrixRotation rot_key_frame{};
					rot_key_frame.InterpolationType = KeyFrameInterpolationType::CUBICSPLINE;
					rot_key_frame.TimePos = timeline[t];
					rot_key_frame.RotationQuat = rotations[t].value;
					rot_key_frame.inTangent = rotations[t].inTangent;
					rot_key_frame.outTangent = rotations[t].outTangent;

					matrix_anim->RotationKeyframes.push_back(rot_key_frame);
				}
			}
		}
		else if(gltf_anim_channel.target_path == "scale"s){

		}
		else if(gltf_anim_channel.target_path == "weights"s){

		}
	}

	return matrix_anim;
}

std::vector<float> MeshNodeLoader::GetTimeline(const tinygltf::Accessor& time_accessor) const {
	int32_t time_element_size = tinygltf::GetComponentSizeInBytes(time_accessor.componentType);
	int32_t num_elements_in_time_type = tinygltf::GetNumComponentsInType(time_accessor.type);
	int32_t num_of_elements_to_copy = num_elements_in_time_type;

	size_t time_view_idx = time_accessor.bufferView;
	const tinygltf::BufferView& time_view = m_gltf_model.bufferViews.at(time_view_idx);
	size_t time_buffer_idx = time_view.buffer;
	const tinygltf::Buffer& time_buffer = m_gltf_model.buffers.at(time_buffer_idx);

	const unsigned char* begin_ptr = time_buffer.data.data();
	size_t buffer_offset_bytes = time_accessor.byteOffset + time_view.byteOffset;
	size_t buffer_stride_bytes = time_view.byteStride ? time_view.byteStride : time_element_size * num_elements_in_time_type;
	size_t elements_count = time_accessor.count;

	std::vector<float> timeline;
	timeline.reserve(elements_count * num_elements_in_time_type);
	for (size_t current_element = 0u; current_element < elements_count; ++current_element) {
		for (int32_t current_component_num = 0; current_component_num < num_of_elements_to_copy; ++current_component_num) {
			const unsigned char* raw_data_ptr = begin_ptr + buffer_offset_bytes + current_element * buffer_stride_bytes + current_component_num * time_element_size;
			float vertex_attrib_element = GetAttribute<float>(raw_data_ptr, time_accessor.componentType);
			timeline.push_back(vertex_attrib_element);
		}
	}

	return timeline;
}

MeshNodeLoader::NodeIdx MeshNodeLoader::getParent(MeshNodeLoader::NodeIdx node_idx) const {
    if(m_node_parent.count(node_idx)) {
        return m_node_parent.at(node_idx);
    }
    else {
        return NO_PARENT;
    }
}

std::shared_ptr<CpuResource> MeshNodeLoader::GetIndices(const tinygltf::Accessor& gltf_accessor, VkIndexType idx_type) const {
	int indices_view_idx = gltf_accessor.bufferView;
	const tinygltf::BufferView& indices_view = m_gltf_model.bufferViews.at(indices_view_idx);

	int indices_buffer_idx = indices_view.buffer;
	const tinygltf::Buffer& gltf_buffer = m_gltf_model.buffers.at(indices_buffer_idx);
	return GetIndices(gltf_buffer, indices_view, gltf_accessor, idx_type);
}

std::shared_ptr<CpuResource> MeshNodeLoader::GetIndices(const tinygltf::Buffer& gltf_buffer, const tinygltf::BufferView& gltf_view, const tinygltf::Accessor& gltf_accessor, VkIndexType idx_type) const {
	if (gltf_accessor.type != TINYGLTF_TYPE_SCALAR) return CpuResource::CPU_NULL_PTR;
	if (gltf_accessor.componentType != TINYGLTF_COMPONENT_TYPE_BYTE &&
		gltf_accessor.componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE &&
		gltf_accessor.componentType != TINYGLTF_COMPONENT_TYPE_SHORT &&
		gltf_accessor.componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT &&
		gltf_accessor.componentType != TINYGLTF_COMPONENT_TYPE_INT &&
		gltf_accessor.componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT
	) return CpuResource::CPU_NULL_PTR;

	size_t elements_count = gltf_accessor.count;
	int32_t component_size = tinygltf::GetComponentSizeInBytes(gltf_accessor.componentType);
	size_t buffer_offset_bytes = gltf_accessor.byteOffset + gltf_view.byteOffset;
	size_t buffer_stride_bytes = gltf_view.byteStride ? gltf_view.byteStride : component_size;

	size_t raw_sz = idx_type == VK_INDEX_TYPE_UINT16 ? elements_count * 2u : elements_count * 4u;
	std::vector<char> raw_idx_buff;
	raw_idx_buff.reserve(raw_sz);
	if(idx_type == VK_INDEX_TYPE_UINT16) {
		//std::vector<uint16_t> indices(elements_count);
		for (size_t current_element_num = 0u; current_element_num < elements_count; ++current_element_num) {
			int16_t indice = GetIndice16(gltf_buffer, buffer_offset_bytes, current_element_num, component_size, buffer_stride_bytes);
			pack_uint16_le(raw_idx_buff, indice);
		}
	}
	else if (idx_type == VK_INDEX_TYPE_UINT32) {
		//std::vector<uint32_t> indices(elements_count);
		for (size_t current_element_num = 0u; current_element_num < elements_count; ++current_element_num) {
			int32_t indice = GetIndice32(gltf_buffer, buffer_offset_bytes, current_element_num, component_size, buffer_stride_bytes);
			pack_uint32_le(raw_idx_buff, indice);
		}
	}

	std::shared_ptr<CpuResource> indices_resource = std::make_shared<CpuResource>("index_resource");
	indices_resource->init(raw_idx_buff);
	return indices_resource;
}

uint32_t MeshNodeLoader::GetIndice32(const tinygltf::Buffer& gltf_buffer, size_t buffer_offset, size_t element_number, size_t element_size_in_bytes, size_t stride) const {
	if (element_size_in_bytes == 0u) return -1;
	if (element_size_in_bytes > sizeof(uint32_t)) return -1;

	uint32_t result = -1;
	const unsigned char* begin_ptr = gltf_buffer.data.data();
	switch (element_size_in_bytes) {
		case 1: result = *((const uint8_t*)(begin_ptr + buffer_offset + element_number * stride)); break;
		case 2: result = *((const uint16_t*)(begin_ptr + buffer_offset + element_number * stride)); break;
		case 4: result = *((const uint32_t*)(begin_ptr + buffer_offset + element_number * stride)); break;
		default: break;
	}

	return result;
}

uint16_t MeshNodeLoader::GetIndice16(const tinygltf::Buffer& gltf_buffer, size_t buffer_offset, size_t element_number, size_t element_size_in_bytes, size_t stride) const {
	if (element_size_in_bytes == 0u) return -1;
	if (element_size_in_bytes > sizeof(uint16_t)) return -1;

	uint16_t result = -1;
	const unsigned char* begin_ptr = gltf_buffer.data.data();
	switch (element_size_in_bytes) {
		case 1: result = *((const uint8_t*)(begin_ptr + buffer_offset + element_number * stride)); break;
		case 2: result = *((const uint16_t*)(begin_ptr + buffer_offset + element_number * stride)); break;
		case 4: result = *((const uint32_t*)(begin_ptr + buffer_offset + element_number * stride)); break;
		default: break;
	}

	return result;
}

std::shared_ptr<Material> MeshNodeLoader::MakePropertySet(const tinygltf::Primitive& primitive) const {
	int gltf_material_idx = primitive.material;
	if(gltf_material_idx == -1) {
		return nullptr;
	}
	const tinygltf::Material& gltf_material = m_gltf_model.materials[gltf_material_idx];
	std::string gltf_material_name = gltf_material.name.c_str();
	std::shared_ptr<Material> material = std::make_shared<Material>(gltf_material_name);

	MakeTextureProperties(gltf_material, material);
	MakeMaterialProperties(gltf_material, material);

	return material;
}

bool IsImageFileMime(const std::string& mime_type) {
	if(mime_type.empty()) return true;
	bool result = 
		   mime_type == "image/png"
		|| mime_type == "image/jpeg";
	return result;
}

std::shared_ptr<VulkanSampler> MeshNodeLoader::createTextureSampler(uint32_t mip_levels, const tinygltf::Sampler& gltf_texture_sampler, const std::string& sampler_subname) const {
	using namespace std::literals;

    VkPhysicalDeviceFeatures supported_features{};
    vkGetPhysicalDeviceFeatures(m_device->getDeviceAbilities().physical_device, &supported_features);

    VkPhysicalDeviceProperties device_props{};
    vkGetPhysicalDeviceProperties(m_device->getDeviceAbilities().physical_device, &device_props);

	VkSamplerMipmapMode mip_mode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
	VkFilter min_filter = VK_FILTER_LINEAR;
	switch (gltf_texture_sampler.minFilter) {
		case TINYGLTF_TEXTURE_FILTER_NEAREST: min_filter = VK_FILTER_NEAREST; break;
		case TINYGLTF_TEXTURE_FILTER_LINEAR: min_filter = VK_FILTER_LINEAR; break;
		case TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_NEAREST:
			min_filter = VK_FILTER_NEAREST;
			mip_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    		break;
		case TINYGLTF_TEXTURE_FILTER_LINEAR_MIPMAP_NEAREST:
			min_filter = VK_FILTER_LINEAR;
			mip_mode = mip_mode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
			break;
		case TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_LINEAR:
			min_filter = VK_FILTER_NEAREST;
			mip_mode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
			break;
		case TINYGLTF_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR:
			min_filter = VK_FILTER_LINEAR;
			mip_mode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
			break;
	};

	VkFilter mag_filter = VK_FILTER_LINEAR;
	switch (gltf_texture_sampler.magFilter) {
		case TINYGLTF_TEXTURE_FILTER_NEAREST: mag_filter = VK_FILTER_NEAREST; break;
		case TINYGLTF_TEXTURE_FILTER_LINEAR: mag_filter = VK_FILTER_LINEAR; break;
	};

	VkSamplerAddressMode wrapS = VK_SAMPLER_ADDRESS_MODE_REPEAT;
	switch (gltf_texture_sampler.wrapS) {
		case TINYGLTF_TEXTURE_WRAP_REPEAT: wrapS = VK_SAMPLER_ADDRESS_MODE_REPEAT; break;
		case TINYGLTF_TEXTURE_WRAP_CLAMP_TO_EDGE: wrapS = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; break;
		case TINYGLTF_TEXTURE_WRAP_MIRRORED_REPEAT: wrapS = VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT; break;
	}

	VkSamplerAddressMode wrapT = VK_SAMPLER_ADDRESS_MODE_REPEAT;
	switch (gltf_texture_sampler.wrapT) {
		case TINYGLTF_TEXTURE_WRAP_REPEAT: wrapT = VK_SAMPLER_ADDRESS_MODE_REPEAT; break;
		case TINYGLTF_TEXTURE_WRAP_CLAMP_TO_EDGE: wrapT = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; break;
		case TINYGLTF_TEXTURE_WRAP_MIRRORED_REPEAT: wrapT = VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT; break;
	}
    
    VkSamplerCreateInfo sampler_info{};
    sampler_info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler_info.magFilter = mag_filter;
    sampler_info.minFilter = min_filter;
    sampler_info.addressModeU = wrapS;
    sampler_info.addressModeV = wrapT;
    sampler_info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    sampler_info.anisotropyEnable = supported_features.samplerAnisotropy;
    sampler_info.maxAnisotropy = device_props.limits.maxSamplerAnisotropy;
    sampler_info.borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK;
    sampler_info.unnormalizedCoordinates = VK_FALSE;
    sampler_info.compareEnable = VK_FALSE;
    sampler_info.compareOp = VK_COMPARE_OP_ALWAYS;
    sampler_info.mipmapMode = mip_mode;
    sampler_info.mipLodBias = 0.0f;
    sampler_info.minLod = 0.0f;
    sampler_info.maxLod = static_cast<float>(mip_levels);;
    
	std::shared_ptr<VulkanSampler> texture_sampler = std::make_shared<VulkanSampler>(m_device, m_model_path.string() + "/sampler/"s + sampler_subname + gltf_texture_sampler.name);
	texture_sampler->init(sampler_info);
    
    return texture_sampler;
}

void MeshNodeLoader::SetTextureProperty(const tinygltf::Texture& gltf_texture, Material::TextureType texture_type_enum, std::shared_ptr<Material>& material) const {
	VulkanRenderer& renderer = Application::GetRenderer();

	int texture_image_idx = gltf_texture.source;
	const tinygltf::Image& texture_image = m_gltf_model.images.at(texture_image_idx);
	bool mime_is_file = IsImageFileMime(texture_image.mimeType.c_str());

	std::shared_ptr<VulkanImageBuffer> texture;
	if (mime_is_file) {
		std::string texture_image_file_name = texture_image.uri;
		bool file_exists = std::filesystem::exists(texture_image_file_name);
		if(!file_exists) {
			texture_image_file_name = "textures/"s + texture_image.uri;
			file_exists = std::filesystem::exists(texture_image_file_name);
		}

		texture = renderer.makeTransferImgCommand(texture_image_file_name);
	}
	else {
		int texture_image_buffer_view_idx = texture_image.bufferView;
		const tinygltf::BufferView& texture_image_view = m_gltf_model.bufferViews.at(texture_image_buffer_view_idx);
		size_t texture_image_buffer_idx = texture_image_view.buffer;
		const tinygltf::Buffer& texture_image_buffer = m_gltf_model.buffers.at(texture_image_buffer_idx);

		texture = renderer.makeTransferImgCommand({(uint32_t)texture_image.width, (uint32_t)texture_image.height}, texture_image_buffer.data.data(), texture_image_buffer.data.size(), texture_image.name);
	}

	int texture_sampler_idx = gltf_texture.sampler;
	const tinygltf::Sampler& texture_sampler = m_gltf_model.samplers.at(texture_sampler_idx);
	std::shared_ptr<VulkanSampler> sampler = createTextureSampler(texture->getImageConfig()->getImageInfo().mipLevels, texture_sampler, material->GetName());

	texture->getImageConfig()->setSampler(std::move(sampler));
	material->SetTexture(texture_type_enum, std::move(texture));
}

void MeshNodeLoader::MakeTextureProperties(const tinygltf::Material& gltf_material, std::shared_ptr<Material>& prop_set) const {

	if (gltf_material.pbrMetallicRoughness.baseColorTexture.index != -1) {
		int color_texture_idx = gltf_material.pbrMetallicRoughness.baseColorTexture.index;
		const tinygltf::Texture& color_texture = m_gltf_model.textures[color_texture_idx];
		SetTextureProperty(color_texture, Material::TextureType::Diffuse, prop_set);
	}

	if (gltf_material.pbrMetallicRoughness.metallicRoughnessTexture.index != -1) {
		int metal_rough_texture_idx = gltf_material.pbrMetallicRoughness.metallicRoughnessTexture.index;
		const tinygltf::Texture& metal_rough_texture = m_gltf_model.textures[metal_rough_texture_idx];
		SetTextureProperty(metal_rough_texture, Material::TextureType::Metalness, prop_set);
	}

	if (gltf_material.normalTexture.index != -1) {
		int normal_texture_idx = gltf_material.normalTexture.index;
		const tinygltf::Texture& normal_texture = m_gltf_model.textures[normal_texture_idx];
		SetTextureProperty(normal_texture, Material::TextureType::Normal, prop_set);
	}

	if (gltf_material.emissiveTexture.index != -1) {
		int emissive_texture_idx = gltf_material.emissiveTexture.index;
		const tinygltf::Texture& emissive_texture = m_gltf_model.textures[emissive_texture_idx];
		SetTextureProperty(emissive_texture, Material::TextureType::Emissive, prop_set);
	}

	if (gltf_material.occlusionTexture.index != -1) {
		int occlusion_texture_idx = gltf_material.occlusionTexture.index;
		const tinygltf::Texture& occlusion_texture = m_gltf_model.textures[occlusion_texture_idx];
		SetTextureProperty(occlusion_texture, Material::TextureType::Ambient, prop_set);
	}

	if(gltf_material.extensions_json_string.empty()) return;
	nlohmann::json mat_spec_ex = nlohmann::json::parse(gltf_material.extensions_json_string.begin(), gltf_material.extensions_json_string.end());

	/*if(mat_spec_ex.contains("KHR_materials_specular") && mat_spec_ex["KHR_materials_specular"].contains("specularColorTexture")) {
		int specular_texture_idx = mat_spec_ex["KHR_materials_specular"]["specularColorTexture"]["index"].get<int>();
		const tinygltf::Texture& specular_texture = m_gltf_model.textures[specular_texture_idx];

		SetTextureProperty(specular_texture, model::tex::TS_SPECULAR, prop_set);
	}*/

	// if (mat_spec_ex.contains("KHR_materials_transmission") && mat_spec_ex["KHR_materials_transmission"].contains("transmissionTexture")) {
	// 	int transmission_texture_idx = mat_spec_ex["KHR_materials_transmission"]["transmissionTexture"]["index"].get<int>();
	// 	const tinygltf::Texture& transmission_texture = m_gltf_model.textures[transmission_texture_idx];

	// 	SetTextureProperty(transmission_texture, model::tex::TS_GLASS_COLOR_MAP, prop_set);
	// }

	// if (HaveSpecularGlossinessMat(mat_spec_ex)) {
	// 	SpecularGlossinessMat spec_mat = GetSpecularGlossinessMat(mat_spec_ex);

	// 	if (spec_mat.diffuseTexture.index != -1) {
	// 		int color_texture_idx = spec_mat.diffuseTexture.index;
	// 		const tinygltf::Texture& color_texture = m_gltf_model.textures[color_texture_idx];

	// 		SetTextureProperty(color_texture, model::tex::TS_DIFFUSE, prop_set);
	// 	}
		
	// 	if (spec_mat.specularGlossinessTexture.index != -1) {
	// 		int specular_channel = spec_mat.specularGlossinessTexture.texCoord;

	// 		int specular_texture_idx = spec_mat.specularGlossinessTexture.index;
	// 		const tinygltf::Texture& specular_texture = m_gltf_model.textures[specular_texture_idx];

	// 		SetTextureProperty(specular_texture, model::tex::TS_SPECULAR, prop_set);
	// 	}
	// }
}

glm::vec3 GetColor3FromDoubleVec(const std::vector<double>& gltf_vec) {
	glm::vec3 res{};
	if (gltf_vec.size() == 1) {
		res.x = gltf_vec[0];
	}
	else if (gltf_vec.size() == 2) {
		res.x = gltf_vec[0];
		res.y = gltf_vec[1];
	}
	else if (gltf_vec.size() >= 3) {
		res.x = gltf_vec[0];
		res.y = gltf_vec[1];
		res.z = gltf_vec[2];
	}
	return res;
}

glm::vec4 GetColor4FromDoubleVec(const std::vector<double>& gltf_vec) {
	glm::vec4 res{};
	if (gltf_vec.size() == 1) {
		res.x = gltf_vec[0];
	}
	else if (gltf_vec.size() == 2) {
		res.x = gltf_vec[0];
		res.y = gltf_vec[1];
	}
	else if (gltf_vec.size() == 3) {
		res.x = gltf_vec[0];
		res.y = gltf_vec[1];
		res.z = gltf_vec[2];
	}
	else if (gltf_vec.size() >= 4) {
		res.x = gltf_vec[0];
		res.y = gltf_vec[1];
		res.z = gltf_vec[2];
		res.w = gltf_vec[3];
	}
	return res;
}

bool HaveSpecularGlossinessMat(const nlohmann::json& json_mat) {
	return json_mat.contains("KHR_materials_pbrSpecularGlossiness");
}

bool HaveEmessiveMat(const nlohmann::json& json_mat) {
	return json_mat.contains("KHR_materials_emissive_strength") && json_mat["KHR_materials_emissive_strength"].contains("emissiveStrength");
}

SpecularGlossinessMat GetSpecularGlossinessMat(const nlohmann::json& json_mat) {
	if (!HaveSpecularGlossinessMat(json_mat)) return SpecularGlossinessMat();
	
	SpecularGlossinessMat result;

	if (json_mat["KHR_materials_pbrSpecularGlossiness"].contains("diffuseFactor")) {
		result.diffusefactor[0] = json_mat["KHR_materials_pbrSpecularGlossiness"]["diffuseFactor"][0].get<double>();
		result.diffusefactor[1] = json_mat["KHR_materials_pbrSpecularGlossiness"]["diffuseFactor"][1].get<double>();
		result.diffusefactor[2] = json_mat["KHR_materials_pbrSpecularGlossiness"]["diffuseFactor"][2].get<double>();
		result.diffusefactor[3] = json_mat["KHR_materials_pbrSpecularGlossiness"]["diffuseFactor"][3].get<double>();
	}

	
	if (json_mat["KHR_materials_pbrSpecularGlossiness"].contains("diffuseTexture")) {
		result.diffuseTexture.index = json_mat["KHR_materials_pbrSpecularGlossiness"]["diffuseTexture"]["index"].get<int>();
		if (json_mat["KHR_materials_pbrSpecularGlossiness"]["diffuseTexture"].contains("texCoord")) {
			result.diffuseTexture.texCoord = json_mat["KHR_materials_pbrSpecularGlossiness"]["diffuseTexture"]["texCoord"].get<int>();
		}
	}

	if (json_mat["KHR_materials_pbrSpecularGlossiness"].contains("specularFactor")) {
		result.specularFactor[0] = json_mat["KHR_materials_pbrSpecularGlossiness"]["specularFactor"][0].get<double>();
		result.specularFactor[1] = json_mat["KHR_materials_pbrSpecularGlossiness"]["specularFactor"][1].get<double>();
		result.specularFactor[2] = json_mat["KHR_materials_pbrSpecularGlossiness"]["specularFactor"][2].get<double>();
	}

	if (json_mat["KHR_materials_pbrSpecularGlossiness"].contains("glossinessFactor")) {
		result.glossinessFactor = json_mat["KHR_materials_pbrSpecularGlossiness"]["glossinessFactor"].get<double>();
	}

	if (json_mat["KHR_materials_pbrSpecularGlossiness"].contains("specularGlossinessTexture")) {
		result.specularGlossinessTexture.index = json_mat["KHR_materials_pbrSpecularGlossiness"]["specularGlossinessTexture"]["index"].get<int>();
		if (json_mat["KHR_materials_pbrSpecularGlossiness"]["specularGlossinessTexture"].contains("texCoord")) {
			result.specularGlossinessTexture.texCoord = json_mat["KHR_materials_pbrSpecularGlossiness"]["specularGlossinessTexture"]["texCoord"].get<int>();
		}
	}
	
	return result;
}

void MeshNodeLoader::MakeMaterialProperties(const tinygltf::Material& gltf_material, std::shared_ptr<Material>& prop_set) const {
	glm::vec4 base_color = GetColor4FromDoubleVec(gltf_material.pbrMetallicRoughness.baseColorFactor);
	prop_set->SetDiffuseColor(base_color);

	glm::vec4 emissive_color = GetColor4FromDoubleVec(gltf_material.emissiveFactor);
	prop_set->SetEmissiveColor(base_color);

	float metallic_color = gltf_material.pbrMetallicRoughness.metallicFactor;
	prop_set->SetMetallicFactor(metallic_color);

	float roughness_color = gltf_material.pbrMetallicRoughness.roughnessFactor;
	prop_set->SetRoughnessFactor(roughness_color);

	//gltf_material.alphaMode - "OPAQUE"
	//gltf_material.doubleSided - false

	if (gltf_material.extensions_json_string.empty()) return;
	nlohmann::json mat_spec_ex = nlohmann::json::parse(gltf_material.extensions_json_string.begin(), gltf_material.extensions_json_string.end());

	if (HaveEmessiveMat(mat_spec_ex)) {
		float emissive_strength = mat_spec_ex["KHR_materials_emissive_strength"]["emissiveStrength"].get<float>();
		prop_set->SetEmissiveColor(emissive_color * emissive_strength);
	}

	if (HaveSpecularGlossinessMat(mat_spec_ex)) {
		SpecularGlossinessMat spec_mat = GetSpecularGlossinessMat(mat_spec_ex);

		glm::vec4 dif_color = GetColor4FromDoubleVec(spec_mat.diffusefactor);
		prop_set->SetDiffuseColor(dif_color);

		glm::vec4 spec_color = GetColor4FromDoubleVec(spec_mat.specularFactor);
		prop_set->SetSpecularColor(dif_color);

		prop_set->SetSpecularPower(spec_mat.glossinessFactor);
	}
}

bool ValidateVertexAttribute(const std::string& semantic_name) {
	//POSITION, NORMAL, TANGENT, TEXCOORD_n, COLOR_n, JOINTS_n, and WEIGHTS_n

	if (semantic_name == "POSITION") {
		return true;
	}
	else if (semantic_name == "NORMAL") {
		return true;
	}
	else if (semantic_name == "TANGENT") {
		return true;
	}
	else if (semantic_name == "BINORMAL") {
		return true;
	}
	else if (semantic_name == "TEXCOORD") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_0") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_1") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_2") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_3") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_4") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_5") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_6") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_7") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_8") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_9") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_10") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_11") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_12") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_13") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_14") {
		return true;
	}
	else if (semantic_name == "TEXCOORD_15") {
		return true;
	}
	else if (semantic_name == "COLOR") {
		return true;
	}
	else if (semantic_name == "COLOR_0") {
		return true;
	}
	else if (semantic_name == "COLOR_1") {
		return true;
	}
	else if (semantic_name == "COLOR_2") {
		return true;
	}
	else if (semantic_name == "COLOR_3") {
		return true;
	}
	else if (semantic_name == "COLOR_4") {
		return true;
	}
	else if (semantic_name == "COLOR_5") {
		return true;
	}
	else if (semantic_name == "COLOR_6") {
		return true;
	}
	else if (semantic_name == "COLOR_7") {
		return true;
	}
	else if (semantic_name == "COLOR_8") {
		return true;
	}
	else if (semantic_name == "COLOR_9") {
		return true;
	}
	else if (semantic_name == "COLOR_10") {
		return true;
	}
	else if (semantic_name == "COLOR_11") {
		return true;
	}
	else if (semantic_name == "COLOR_12") {
		return true;
	}
	else if (semantic_name == "COLOR_13") {
		return true;
	}
	else if (semantic_name == "COLOR_14") {
		return true;
	}
	else if (semantic_name == "COLOR_15") {
		return true;
	}
	else if (semantic_name == "WEIGHTS") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_0") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_1") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_2") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_3") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_4") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_5") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_6") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_7") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_8") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_9") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_10") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_11") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_12") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_13") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_14") {
		return true;
	}
	else if (semantic_name == "WEIGHTS_15") {
		return true;
	}
	else if (semantic_name == "JOINTS") {
		return true;
	}
	else if (semantic_name == "JOINTS_0") {
		return true;
	}
	else if (semantic_name == "JOINTS_1") {
		return true;
	}
	else if (semantic_name == "JOINTS_2") {
		return true;
	}
	else if (semantic_name == "JOINTS_3") {
		return true;
	}
	else if (semantic_name == "JOINTS_4") {
		return true;
	}
	else if (semantic_name == "JOINTS_5") {
		return true;
	}
	else if (semantic_name == "JOINTS_6") {
		return true;
	}
	else if (semantic_name == "JOINTS_7") {
		return true;
	}
	else if (semantic_name == "JOINTS_8") {
		return true;
	}
	else if (semantic_name == "JOINTS_9") {
		return true;
	}
	else if (semantic_name == "JOINTS_10") {
		return true;
	}
	else if (semantic_name == "JOINTS_11") {
		return true;
	}
	else if (semantic_name == "JOINTS_12") {
		return true;
	}
	else if (semantic_name == "JOINTS_13") {
		return true;
	}
	else if (semantic_name == "JOINTS_14") {
		return true;
	}
	else if (semantic_name == "JOINTS_15") {
		return true;
	}
	return false;
}

// float GetAttribute(const unsigned char* raw_data_ptr, uint32_t component_type) {
// 	float result;
// 	switch (component_type) {
// 		case TINYGLTF_COMPONENT_TYPE_BYTE: {
// 			result = *((int8_t*)raw_data_ptr);
// 		}
// 		break;
// 		case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE: break;
// 		case TINYGLTF_COMPONENT_TYPE_SHORT: break;
// 		case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: break;
// 		case TINYGLTF_COMPONENT_TYPE_INT: break;
// 		case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT: break;
// 		case TINYGLTF_COMPONENT_TYPE_FLOAT: {
// 			result = *((float*)raw_data_ptr);
// 		}
// 		break;
// 		case TINYGLTF_COMPONENT_TYPE_DOUBLE: {
// 			double value = *((double*)raw_data_ptr);
// 			result = value;
// 		}
// 		break;
// 		default: break;
// 	}
// 	return result;
// }

std::shared_ptr<CpuResource> MeshNodeLoader::GetVertices(const tinygltf::Primitive& primitive, const VertexFormat& pbr_shader_vertex_format) const {
	bool is_triangle = primitive.mode == TINYGLTF_MODE_TRIANGLES || primitive.mode == -1;
	if(!is_triangle) return nullptr;

	const VertexFormat& uni_vertex_format = pbr_shader_vertex_format;
	int32_t num_vertices = GetNumVertices(primitive);
	int32_t uni_stride = uni_vertex_format.getVertexSize();
	size_t uni_total_vertex_size_bytes = uni_stride * num_vertices;

	std::shared_ptr<CpuResource> result = std::make_shared<CpuResource>("temp_vertex_data");
	result->init(uni_total_vertex_size_bytes);
	std::vector<char>& data = result->getData();

	for (const auto& [semantic_name_str, semantic_accessor_idx] : primitive.attributes) {
		SemanticName semantic_name;
		semantic_name.init(semantic_name_str);
		if(!ValidateVertexAttribute(semantic_name_str)) continue;
		if(!uni_vertex_format.checkVertexAttribExist(semantic_name)) continue;

		size_t uni_current_offset = uni_vertex_format.getOffset<char>(semantic_name);

		const tinygltf::Accessor& vertex_attrib_accessor = m_gltf_model.accessors[semantic_accessor_idx];
		int32_t gltf_element_size = tinygltf::GetComponentSizeInBytes(vertex_attrib_accessor.componentType);
		int32_t num_of_elements_in_type = tinygltf::GetNumComponentsInType(vertex_attrib_accessor.type);
		//int32_t num_of_elements_to_copy = num_of_elements_in_type;
		int32_t num_of_elements_to_copy = uni_vertex_format.GetNumComponentsInVkType(semantic_name);
		int32_t my_element_size = uni_vertex_format.GetComponentSizeInVkType(semantic_name);
		//int32_t num_of_elements_to_copy = VulkanDevice::getNumComponents(semantic_name);

		size_t vertex_attrib_view_idx = vertex_attrib_accessor.bufferView;
		const tinygltf::BufferView& vertex_attrib_view = m_gltf_model.bufferViews[vertex_attrib_view_idx];
		size_t vertex_attrib_buffer_idx = vertex_attrib_view.buffer;
		const tinygltf::Buffer& vertex_attrib_buffer = m_gltf_model.buffers[vertex_attrib_buffer_idx];

		const unsigned char* begin_ptr = vertex_attrib_buffer.data.data();
		size_t buffer_offset_bytes = vertex_attrib_accessor.byteOffset + vertex_attrib_view.byteOffset;
		size_t buffer_stride_bytes = vertex_attrib_view.byteStride ? vertex_attrib_view.byteStride : gltf_element_size * num_of_elements_in_type;
		size_t elements_count = vertex_attrib_accessor.count;

		for (size_t current_element = 0u; current_element < elements_count; ++current_element) {
			for (int32_t current_component_num = 0; current_component_num < num_of_elements_to_copy; ++current_component_num) {
				const unsigned char* raw_data_ptr = begin_ptr + buffer_offset_bytes + current_element * buffer_stride_bytes + current_component_num * gltf_element_size;
				for(int32_t c = 0; c < gltf_element_size; ++c) {
					char one_data = *((int8_t*)(raw_data_ptr + c));
					data[current_element * uni_stride + uni_current_offset + current_component_num * my_element_size + c] = one_data;
				}
				//float vertex_attrib_element = GetAttribute(raw_data_ptr, vertex_attrib_accessor.componentType);
				//result[current_element * uni_stride_el + uni_current_offset + current_component_num] = vertex_attrib_element;
			}
		}
	}
	return result;
}

bool MeshNodeLoader::HaveLightExt(const tinygltf::Node& gltf_node) {
	if (gltf_node.extensions_json_string.empty()) return false;

	nlohmann::json node_ext = nlohmann::json::parse(gltf_node.extensions_json_string.begin(), gltf_node.extensions_json_string.end());
	if(HaveLightExt(node_ext)) return true;

	return false;
}

bool MeshNodeLoader::HaveLightExt(const nlohmann::json& json_node_ext) {
	if (json_node_ext.contains("KHR_lights_punctual")) return true;
	return false;
}

LightPunctual MeshNodeLoader::GetLightPunctual(const nlohmann::json& json_light) {
	//if (!json_light.contains("type")) return LightPunctual();
	LightPunctual light;

	if (json_light.contains("name")) {
		light.name = json_light["name"].get<std::string>();
	}

	if (json_light.contains("color")) {
		light.color[0] = json_light["color"][0].get<float>();
		light.color[1] = json_light["color"][1].get<float>();
		light.color[2] = json_light["color"][2].get<float>();
	}

	if (json_light.contains("intensity")) {
		light.intensity = json_light["intensity"].get<float>();
	}

	if (json_light.contains("type")) {
		light.type = json_light["type"].get<std::string>();
	}

	if (json_light.contains("range")) {
		light.range = json_light["range"].get<float>();
	}

	if(light.type == "spot") {
		light.innerConeAngle = json_light["spot"]["innerConeAngle"].get<float>();
		light.outerConeAngle = json_light["spot"]["outerConeAngle"].get<float>();
	}

	return light;
}

// float MeshNodeLoader::GetAttribute(const unsigned char* raw_data_ptr, uint32_t component_type) {
// 	float result;
// 	switch (component_type) {
// 		case TINYGLTF_COMPONENT_TYPE_BYTE: {
// 			result = *((int8_t*)raw_data_ptr);
// 		}
// 		break;
// 		case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE: break;
// 		case TINYGLTF_COMPONENT_TYPE_SHORT: break;
// 		case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: break;
// 		case TINYGLTF_COMPONENT_TYPE_INT: break;
// 		case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT: break;
// 		case TINYGLTF_COMPONENT_TYPE_FLOAT: {
// 			result = *((float*)raw_data_ptr);
// 		}
// 		break;
// 		case TINYGLTF_COMPONENT_TYPE_DOUBLE: {
// 			double value = *((double*)raw_data_ptr);
// 			result = value;
// 		}
// 		break;
// 		default: break;
// 	}
// 	return result;
// }