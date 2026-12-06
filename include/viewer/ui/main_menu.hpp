#pragma once

#include "viewer/camera.hpp"
#include "viewer/renderer.hpp"

#include "viewer/geology/model.hpp"

#include <cstddef>
#include <filesystem>
#include <map>
#include <string>

namespace viewer {

class MainMenu {
public:
    MainMenu(Renderer& renderer, OrbitCamera& camera);

    bool draw(float time);

private:
    void drawViewer(float time);
    void drawRegionExplorer();
    void openModelFile();
    void convertMesh();
    void loadVgeo(const std::filesystem::path& path, const char* successMessage);
    void convertMeshFile(
        const std::filesystem::path& sourcePath,
        const std::filesystem::path& outputPath);

    Renderer& renderer_;
    OrbitCamera& camera_;
    geology::GeologicalModel currentModel_;
    Renderer::RegionColorOverrides regionColorOverrides_;
    std::size_t selectedMeshIndex_ = 0;
    std::size_t selectedRegionIndex_ = 0;
    bool showRegionExplorer_ = true;
    bool hasLoadedModel_ = false;
    bool hasSelectedRegion_ = false;
    std::string status_;
    bool statusIsError_ = false;
    std::filesystem::path pendingSourcePath_;
    std::filesystem::path pendingOutputPath_;
    bool openOverwritePrompt_ = false;
    bool overwritePromptOpen_ = false;
};

}
