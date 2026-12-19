#include "application.h"

//#define STBI_MSC_SECURE_CRT 
//#define STB_IMAGE_WRITE_IMPLEMENTATION
//#include "stb_image_write.h"
#include <pugixml.hpp>
//#include <stb_image.h>

//#define STB_IMAGE_IMPLEMENTATION
//#define STB_IMAGE_WRITE_IMPLEMENTATION

#include "events/cicadas/evt_data_update_tick.h"
#include "events/cicadas/evt_data_window_close.h"
#include "events/event_manager.h"

#include "graphics/pod/basic_vertex.h"
#include "graphics/pod/basic_uniform.h"
#include "graphics/drawables/basic_drawable.h"
#include "graphics/api/vulkan_swapchain.h"

#include "tools/nsight_include.h"

std::unique_ptr<Application> gs_pSingeton;
std::once_flag gs_only_once;

static WindowSurface::WindowNameMap gs_window_by_name;

Application& Application::Get() {
    std::call_once(gs_only_once, [](){gs_pSingeton.reset(new Application()); });
    return *gs_pSingeton.get();
}

std::shared_ptr<WindowSurface> Application::GetRenderWindow() {
    return Application::Get().m_window;
}

VulkanRenderer& Application::GetRenderer() {
    return Application::Get().m_renderer;
}

VulkanInstance& Application::GetInstance() {
    return Application::Get().m_vulkan_instance;
}

void Application::run() {
    if (!glfwInit()) return;
    m_is_running = true;
    mainLoop();
}

bool Application::update(uint32_t image_index, size_t thread_id) {
    m_timer.Tick();
    std::shared_ptr<EvtData_Update_Tick> pEvent = std::make_shared<EvtData_Update_Tick>(m_timer.GetDeltaDuration(), m_timer.GetTotalDuration());
    m_event_manager->VQueueEvent(pEvent);
    bool window_close_evt = m_window->ProcessMessages();
    m_event_manager->VUpdate();

    if (m_game) {
		m_game->VOnUpdate(m_timer, image_index, thread_id);
	}

    return window_close_evt || m_request_quit;
}

void Application::Quit(int exitCode) {
    m_request_quit = true;
    m_window->OnClose(false);
}

Application::Application() : m_is_running(false), m_request_quit(false) {
    //m_thread_pool = std::make_shared<ThreadPool>();
}

bool Application::Initialize(ApplicationOptions opt) {
    m_timer.Start();
    m_options = std::move(opt);
    m_event_manager = std::make_unique<EventManager>("MasicApp Event Mgr", true);

    if (!glfwInit()) return false;

    m_window = CreateRenderWindow();
    if (!m_window) {
        glfwTerminate();
        return false;
    }
    
    if(!m_vulkan_instance.init("Masic"s)) {
        return false;
    }
    m_surface = VulkanSwapChain::createSurface(m_vulkan_instance.getInstance(), m_window->GetWindow());

    m_vulkan_device = std::make_shared<VulkanDevice>();
    if(!m_vulkan_device->init(m_vulkan_instance, m_surface)) {
        return false;
    }

    if(!m_renderer.init(m_vulkan_device, m_window, m_thread_pool)) {
        return false;
    }

    VRegisterEvents();
    RegisterAllDelegates();

    m_game = std::make_shared<BaseEngineLogic>();
    m_game->Init();

    return true;
}

Application::~Application() {
    m_renderer.destroy();
    m_game.reset();
    m_vulkan_device->destroy();
    vkDestroySurfaceKHR(m_vulkan_instance.getInstance(), m_surface, nullptr);
    m_vulkan_instance.destroy();
    glfwTerminate();
}

void Application::VRegisterEvents() {
    REGISTER_EVENT(EvtData_Update_Tick);
}

void Application::RegisterAllDelegates() {
    IEventManager* pGlobalEventManager = IEventManager::Get();
    pGlobalEventManager->VAddListener({ connect_arg<&Application::CloseWindow>, this }, EvtData_Window_Close::sk_EventType);
}

std::shared_ptr<WindowSurface> Application::CreateRenderWindow() {
    std::shared_ptr<WindowSurface> pWindow = std::make_shared<WindowSurface>();
    if(!pWindow->Initialize(m_options)) return nullptr;
    gs_window_by_name[pWindow->GetWindowTitle()] = pWindow->GetWindow();
    return pWindow;
}

void Application::ShowWindow() {
	return m_window->Show();
}

const ApplicationOptions& Application::GetApplicationOptions() const {
    return m_options;
}

GameTimer& Application::GetTimer() {
    return m_timer;
}

const std::shared_ptr<BaseEngineLogic>& Application::GetGameLogic() const {
    return m_game;
};

void Application::mainLoop() {
    bool exit = false;

#ifdef USE_NSIGHT_GRAPHICS_SDK
    // Start capturing before Frame 0 command buffers are recorded
    NsightVulkanCapture::StartCapture();
#endif

    while(!exit) {
        auto [image_available, image_index] = m_renderer.acquire_next_image();
        if(!image_available) continue;
        m_renderer.beginFrame(image_index);
        exit = update(image_index, 0u);
        if(m_window->SkipDraw()) continue;
        for (GameViewList::const_iterator i = m_game->GetViews().begin(), end = m_game->GetViews().end(); i != end; ++i) {
		    (*i)->VOnRender(m_timer, image_index, 0u);
	    }
        m_renderer.drawFrame(image_index);

#ifdef USE_NSIGHT_GRAPHICS_SDK
        if (m_renderer.getTotalFrames() == 4u) {
            NsightVulkanCapture::StopCapture();
        }
#endif        
    }
}

void Application::CloseWindow(IEventDataPtr pEventData) {
    std::shared_ptr<EvtData_Window_Close> pCastEventData = std::static_pointer_cast<EvtData_Window_Close>(pEventData);
}