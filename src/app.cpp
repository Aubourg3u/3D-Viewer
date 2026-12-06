#include "viewer/app.hpp"

#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <nfd.h>

#include <iostream>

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

    ImGui::CreateContext();
    imguiContextCreated_ = true;
    ImGui::StyleColorsDark();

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
