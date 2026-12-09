#include "nsight_include.h"

#ifdef USE_NSIGHT_GRAPHICS_SDK

#ifdef _WIN32
std::wstring GetNsightInstallPath() {
    std::string narrowPath = NGFX_DEFAULT_INSTALL_PATH;
    return std::wstring(narrowPath.begin(), narrowPath.end());
}
#else
std::string GetNsightInstallPath() {
    return std::string(NGFX_DEFAULT_INSTALL_PATH);
}
#endif

bool NsightVulkanCapture::InjectAndInit() {
    NGFX_SetLibraryLoadFn(NGFX_LoadLib_NoVerification);

    auto installPath = GetNsightInstallPath();

#ifdef NSIGHT_GRAPHICS_SDK_INJECT
    NGFX_GraphicsCapture_Inject_Vulkan_Params injectParams = {};
    injectParams.version = NGFX_GraphicsCapture_Inject_Vulkan_Params_VER;
    injectParams.installationPath = installPath.c_str();
    NGFX_GraphicsCapture_InjectionSettings_SetDefaults(injectParams.settings);

    if (NGFX_GraphicsCapture_Inject_Vulkan(&injectParams) != NGFX_Result_Success) {
        return false;
    }
#endif

    NGFX_GraphicsCapture_InitializeActivity_Vulkan_Params initParams = {};
    initParams.version = NGFX_GraphicsCapture_InitializeActivity_Vulkan_Params_VER;
    return NGFX_GraphicsCapture_InitializeActivity_Vulkan(&initParams) == NGFX_Result_Success;
}

// Call right before recording Frame 0 commands
void NsightVulkanCapture::StartCapture() {
    NGFX_GraphicsCapture_StartCapture_Vulkan_Params startParams = {};
    startParams.version = NGFX_GraphicsCapture_StartCapture_Vulkan_Params_VER;
    NGFX_GraphicsCapture_StartCapture_Vulkan(&startParams);
}

    // Call right after your *rd vkQueuePresentKHR()
void NsightVulkanCapture::StopCapture() {
    NGFX_GraphicsCapture_StopCapture_Vulkan_Params stopParams = {};
    stopParams.version = NGFX_GraphicsCapture_StopCapture_Vulkan_Params_VER;
    NGFX_GraphicsCapture_StopCapture_Vulkan(&stopParams);
}

#endif