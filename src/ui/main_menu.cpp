#include "viewer/ui/main_menu.hpp"

#include <imgui.h>

#include <cmath>
#include <cstdint>
#include <utility>

namespace viewer {

MainMenu::MainMenu(Renderer& renderer, OrbitCamera& camera)
    : renderer_(renderer), camera_(camera) {
    addTab("Visualisation", [this](float time) {
        drawViewer(time);
    });
    addTab("Géologie", [](float) {
        ImGui::TextUnformatted("L’import et l’exploration des données géologiques seront ajoutés ici.");
    });
    addTab("Simulation", [](float) {
        ImGui::TextUnformatted("Les outils de simulation seront ajoutés ici.");
    });
}

void MainMenu::addTab(std::string label, std::function<void(float)> content) {
    tabs_.push_back({std::move(label), std::move(content)});
}

void MainMenu::draw(float time) {
    const ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(io.DisplaySize);

    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings;

    ImGui::Begin("Workspace", nullptr, flags);
    if (ImGui::BeginTabBar("WorkspaceTabs")) {
        for (const Tab& tab : tabs_) {
            if (ImGui::BeginTabItem(tab.label.c_str())) {
                tab.content(time);
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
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
