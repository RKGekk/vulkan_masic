#pragma once

#ifdef USE_NSIGHT_GRAPHICS_SDK
#include <NGFX_GraphicsCapture_Vulkan.h>
#include <string>

#ifdef _WIN32
std::wstring GetNsightInstallPath();
#else
std::string GetNsightInstallPath();
#endif

class NsightVulkanCapture {
public:
    // Call BEFORE vkCreateInstance()
    static bool InjectAndInit();

    // Call right before recording Frame 0 commands
    static void StartCapture();

    // Call right after your 3rd vkQueuePresentKHR()
    static void StopCapture();
};
#endif