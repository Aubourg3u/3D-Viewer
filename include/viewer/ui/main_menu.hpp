#pragma once

#include "viewer/camera.hpp"
#include "viewer/renderer.hpp"

#include <functional>
#include <string>
#include <vector>

namespace viewer {

class MainMenu {
public:
    MainMenu(Renderer& renderer, OrbitCamera& camera);

    void addTab(std::string label, std::function<void(float)> content);
    void draw(float time);

private:
    struct Tab {
        std::string label;
        std::function<void(float)> content;
    };

    void drawViewer(float time);

    Renderer& renderer_;
    OrbitCamera& camera_;
    std::vector<Tab> tabs_;
};

}
