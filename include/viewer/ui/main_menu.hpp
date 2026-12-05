#pragma once

#include "viewer/camera.hpp"
#include "viewer/renderer.hpp"

#include <string>

namespace viewer {

class MainMenu {
public:
    MainMenu(Renderer& renderer, OrbitCamera& camera);

    bool draw(float time);

private:
    void drawViewer(float time);
    void convertMesh();

    Renderer& renderer_;
    OrbitCamera& camera_;
    std::string status_;
    bool statusIsError_ = false;
};

}
