#include "viewer/app.hpp"

#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <nfd.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>

namespace viewer {

Application::Application()
    : mainMenu_(renderer_, camera_) {
}

Application::~Application() {
    shutdown();
}

int Application::run() {
    if (!initialize()) {
        return 1;
    }

    while (!glfwWindowShouldClose(window_)) {
        glfwPollEvents();
        if (glfwGetKey(window_, GLFW_KEY_ESCAPE) == GLFW_PRESS) {
            glfwSetWindowShouldClose(window_, GLFW_TRUE);
        }

        int width = 0;
        int height = 0;
        glfwGetFramebufferSize(window_, &width, &height);
        if (width > 0 && height > 0) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glViewport(0, 0, width, height);
            glClearColor(0.12f, 0.13f, 0.16f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        if (mainMenu_.draw(static_cast<float>(glfwGetTime()))) {
            glfwSetWindowShouldClose(window_, GLFW_TRUE);
        }
        ImGui::Render();
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        glfwSwapBuffers(window_);
    }

    return 0;
}

bool Application::initialize() {
    if (!glfwInit()) {
        std::cerr << "Failed to initialize GLFW.\n";
        return false;
    }
    glfwInitialized_ = true;

    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_DEPTH_BITS, 24);
    glfwWindowHint(GLFW_SAMPLES, 4);

    window_ = glfwCreateWindow(1280, 720, "Geology Viewer", nullptr, nullptr);
    if (window_ == nullptr) {
        std::cerr << "Failed to create GLFW window.\n";
        return false;
    }

    glfwMakeContextCurrent(window_);
    glfwSwapInterval(1);

    if (NFD_Init() != NFD_OKAY) {
        const char* error = NFD_GetError();
        std::cerr << "Failed to initialize the native file dialog: "
                  << (error != nullptr ? error : "unknown error") << '\n';
        return false;
    }
    nfdInitialized_ = true;

    if (!gladLoadGL(glfwGetProcAddress)) {
        std::cerr << "Failed to initialize GLAD.\n";
        return false;
    }
    glEnable(GL_MULTISAMPLE);

    ImGui::CreateContext();
    imguiContextCreated_ = true;
    ImGui::StyleColorsDark();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigWindowsMoveFromTitleBarOnly = true;

    float contentScaleX = 1.0f;
    float contentScaleY = 1.0f;
    glfwGetWindowContentScale(window_, &contentScaleX, &contentScaleY);
    const float dpiScale = std::max(1.0f, std::max(contentScaleX, contentScaleY));
    const auto loadFallbackFont = [&io, dpiScale]() {
        ImFontConfig config;
        config.SizePixels = 17.0f * dpiScale;
        io.FontDefault = io.Fonts->AddFontDefault(&config);
        io.FontGlobalScale = 1.0f / dpiScale;
    };
    const char* windowsDirectory = std::getenv("WINDIR");
    const std::filesystem::path fontPath = windowsDirectory != nullptr
        ? std::filesystem::path(windowsDirectory) / "Fonts" / "segoeui.ttf"
        : std::filesystem::path();
    if (!fontPath.empty() && std::filesystem::exists(fontPath)) {
        const std::string fontFilename = fontPath.u8string();
        if (io.Fonts->AddFontFromFileTTF(fontFilename.c_str(), 17.0f * dpiScale) != nullptr) {
            io.FontGlobalScale = 1.0f / dpiScale;
        } else {
            std::cerr << "Unable to load the system UI font: " << fontFilename << '\n';
            loadFallbackFont();
        }
    } else {
        std::cerr << "Segoe UI was not found; using Dear ImGui's default font.\n";
        loadFallbackFont();
    }

    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 6.0f;
    style.ChildRounding = 5.0f;
    style.FrameRounding = 5.0f;
    style.GrabRounding = 5.0f;
    style.ScrollbarRounding = 6.0f;
    style.WindowPadding = ImVec2(14.0f, 12.0f);
    style.FramePadding = ImVec2(10.0f, 6.0f);
    style.ItemSpacing = ImVec2(10.0f, 8.0f);
    const ImVec4 accent(0.20f, 0.52f, 0.76f, 1.0f);
    style.Colors[ImGuiCol_Button] = ImVec4(accent.x, accent.y, accent.z, 0.70f);
    style.Colors[ImGuiCol_ButtonHovered] = ImVec4(accent.x, accent.y, accent.z, 0.88f);
    style.Colors[ImGuiCol_ButtonActive] = accent;
    style.Colors[ImGuiCol_CheckMark] = accent;
    style.Colors[ImGuiCol_SliderGrab] = ImVec4(accent.x, accent.y, accent.z, 0.82f);
    style.Colors[ImGuiCol_SliderGrabActive] = accent;
    style.Colors[ImGuiCol_Header] = ImVec4(accent.x, accent.y, accent.z, 0.38f);
    style.Colors[ImGuiCol_HeaderHovered] = ImVec4(accent.x, accent.y, accent.z, 0.58f);
    style.Colors[ImGuiCol_HeaderActive] = ImVec4(accent.x, accent.y, accent.z, 0.78f);

    imguiGlfwInitialized_ = ImGui_ImplGlfw_InitForOpenGL(window_, true);
    if (!imguiGlfwInitialized_) {
        std::cerr << "Failed to initialize the Dear ImGui GLFW backend.\n";
        return false;
    }

    imguiOpenGLInitialized_ = ImGui_ImplOpenGL3_Init("#version 330 core");
    if (!imguiOpenGLInitialized_) {
        std::cerr << "Failed to initialize the Dear ImGui OpenGL backend.\n";
        return false;
    }

    renderer_.initialize();
    rendererInitialized_ = true;
    return true;
}

void Application::shutdown() noexcept {
    if (rendererInitialized_) {
        renderer_.shutdown();
        rendererInitialized_ = false;
    }
    if (imguiOpenGLInitialized_) {
        ImGui_ImplOpenGL3_Shutdown();
        imguiOpenGLInitialized_ = false;
    }
    if (imguiGlfwInitialized_) {
        ImGui_ImplGlfw_Shutdown();
        imguiGlfwInitialized_ = false;
    }
    if (imguiContextCreated_) {
        ImGui::DestroyContext();
        imguiContextCreated_ = false;
    }
    if (nfdInitialized_) {
        NFD_Quit();
        nfdInitialized_ = false;
    }
    if (window_ != nullptr) {
        glfwDestroyWindow(window_);
        window_ = nullptr;
    }
    if (glfwInitialized_) {
        glfwTerminate();
        glfwInitialized_ = false;
    }
}

}
