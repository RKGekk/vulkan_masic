#pragma once

#include <filesystem>
#include <string>
#include <memory>
#include <vector>

#include "../../tools/glm_define.h"

#include <glm/glm.hpp>
#include <glm/vec4.hpp>
#include <glm/mat4x4.hpp>
#include <glm/gtc/matrix_transform.hpp>

//#include "tiny_gltf.h"
#include <pugixml.hpp>

#include "actor_component.h"
#include "base_scene_node_component.h"
#include "../../scene/nodes/mesh_node.h"

class CubemapComponent : public BaseSceneNodeComponent {
public:
	static const std::string g_name;

	CubemapComponent();
	CubemapComponent(const pugi::xml_node& data);
	virtual ~CubemapComponent();

	bool VInit(const pugi::xml_node& data) override;
	const std::string& VGetName() const override;
	pugi::xml_node VGenerateXml() override;

    std::shared_ptr<SceneNode> VGetSceneNode() override;
	const ComponentDependecyList& VGetComponentDependecy() const override;

    const std::string& GetMXResourceName();
    const std::string& GetPXResourceName();
    const std::string& GetMYResourceName();
    const std::string& GetPYResourceName();
    const std::string& GetMZResourceName();
    const std::string& GetPZResourceName();
	const std::string& GetResourceDirecory();

    float getExtentSize() const;
    void setExtentSize(float extent_size);

protected:
	virtual void VDelegatePostInit() override;

private:
    bool Init(const pugi::xml_node& data);

    std::string m_px_resource_name;
    std::string m_mx_resource_name;
    std::string m_py_resource_name;
    std::string m_my_resource_name;
    std::string m_pz_resource_name;
    std::string m_mz_resource_name;
	std::string m_resource_directory;
    float m_extent;

	std::shared_ptr<SceneNode> m_loaded_scene_node;
};