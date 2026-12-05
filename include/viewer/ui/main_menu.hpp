#pragma once

#include "viewer/camera.hpp"
#include "viewer/renderer.hpp"

namespace viewer {

class MainMenu {
public:
    MainMenu(Renderer& renderer, OrbitCamera& camera);

    bool draw(float time);

private:
    void drawViewer(float time);

    Renderer& renderer_;
    OrbitCamera& camera_;
};

}
