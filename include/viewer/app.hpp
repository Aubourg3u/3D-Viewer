#pragma once

#include "viewer/camera.hpp"
#include "viewer/renderer.hpp"
#include "viewer/ui/main_menu.hpp"

struct GLFWwindow;

namespace viewer {

class Application {
public:
    Application();
    ~Application();

    Application(const Application&) = delete;
    Application& operator=(const Application&) = delete;

    int run();

private:
    bool initialize();
    void shutdown() noexcept;

    GLFWwindow* window_ = nullptr;
    bool glfwInitialized_ = false;
    bool imguiContextCreated_ = false;
    bool imguiGlfwInitialized_ = false;
    bool imguiOpenGLInitialized_ = false;
    bool nfdInitialized_ = false;
    bool rendererInitialized_ = false;

    OrbitCamera camera_;
    Renderer renderer_;
    MainMenu mainMenu_;
};

}
