#define GLFW_INCLUDE_VULKAN
#include <GLFW/glfw3.h>

#include "tools/glm_define.h"

#include <glm/glm.hpp>
#include <glm/vec4.hpp>
#include <glm/mat4x4.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <iterator>
#include <limits>
#include <memory>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_set>

#include "application_options.h"
#include "application.h"
#include "graphics/api/vulkan_instance_layers_and_extensions.h"
#include "graphics/api/vulkan_instance.h"
#include "graphics/api/vulkan_device_extensions.h"
#include "graphics/api/vulkan_device.h"
#include "graphics/api/vulkan_command_manager.h"
#include "graphics/vulkan_renderer.h"
#include "graphics/drawables/vulkan_drawable.h"
#include "graphics/pod/basic_vertex.h"
#include "graphics/drawables/basic_drawable.h"
#include "tools/string_tools.h"
#include "tools/game_timer.h"

#include "tools/nsight_include.h"

int main(int, char**){
    using namespace std::literals;

#ifdef USE_NSIGHT_GRAPHICS_SDK
    NsightVulkanCapture::InjectAndInit();
#endif

    ApplicationOptions cfg;
    cfg.Init("application_options.xml"s);
    if(!Application::Get().Initialize(cfg)) return 0;
    try {
        Application::Get().run();
    }
    catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        return EXIT_FAILURE;
    }
    
    return 0;
}