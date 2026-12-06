#pragma once

#include "viewer/camera.hpp"
#include "viewer/renderer.hpp"

#include <filesystem>
#include <string>

namespace viewer {

class MainMenu {
public:
    MainMenu(Renderer& renderer, OrbitCamera& camera);

    bool draw(float time);

private:
    void drawViewer(float time);
    void convertMesh();
    void convertMeshFile(
        const std::filesystem::path& sourcePath,
        const std::filesystem::path& outputPath);

    Renderer& renderer_;
    OrbitCamera& camera_;
    std::string status_;
    bool statusIsError_ = false;
    std::filesystem::path pendingSourcePath_;
    std::filesystem::path pendingOutputPath_;
    bool openOverwritePrompt_ = false;
    bool overwritePromptOpen_ = false;
};

}
