#include "viewer/ui/main_menu.hpp"

#include <imgui.h>

#include <cmath>
#include <cstdint>

namespace viewer {

MainMenu::MainMenu(Renderer& renderer, OrbitCamera& camera)
    : renderer_(renderer), camera_(camera) {}

bool MainMenu::draw(float time) {
    bool shouldExit = false;
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            ImGui::MenuItem("Open...", "Ctrl+O", false, false);
            ImGui::Separator();
            shouldExit = ImGui::MenuItem("Exit");
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }

    const ImGuiIO& io = ImGui::GetIO();
    const float menuBarHeight = ImGui::GetFrameHeight();
    ImGui::SetNextWindowPos(ImVec2(0.0f, menuBarHeight));
    ImGui::SetNextWindowSize(ImVec2(io.DisplaySize.x, io.DisplaySize.y - menuBarHeight));

    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings;

    ImGui::Begin("Workspace", nullptr, flags);
    drawViewer(time);
    ImGui::End();
    return shouldExit;
}

void MainMenu::drawViewer(float time) {
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const ImVec2 framebufferScale = ImGui::GetIO().DisplayFramebufferScale;
    const float scaleX = framebufferScale.x > 0.0f ? framebufferScale.x : 1.0f;
    const float scaleY = framebufferScale.y > 0.0f ? framebufferScale.y : 1.0f;
    const int width = static_cast<int>(std::ceil(available.x * scaleX));
    const int height = static_cast<int>(std::ceil(available.y * scaleY));
    if (width <= 0 || height <= 0) {
        return;
    }

    renderer_.render(camera_.viewMatrix(), width, height, time);
    const ImTextureID texture = (ImTextureID)(intptr_t)renderer_.colorTexture();
    ImGui::Image(texture, available,
        ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));

    if (ImGui::IsItemHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        const ImVec2 delta = ImGui::GetIO().MouseDelta;
        camera_.orbit(delta.x, delta.y);
    }
}

}
