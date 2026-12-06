#pragma once

#include "viewer/camera.hpp"
#include "viewer/renderer.hpp"

#include "viewer/geology/model.hpp"

#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace viewer {

class MainMenu {
public:
    MainMenu(Renderer& renderer, OrbitCamera& camera);

    bool draw(float time);

private:
    void drawViewer(float time);
    void drawSceneOverlays(
        const glm::mat4& view,
        int framebufferWidth,
        int framebufferHeight,
        float scaleX,
        float scaleY);
    void drawRegionExplorer();
    void drawStatusBar();
    void openModelFile();
    void convertMesh();
    void chooseModelFolder();
    void loadPreferences();
    void savePreferences(const std::filesystem::path& modelDirectory) const;
    void applyRegionOverrides();
    void updateMouseWorldPosition(
        const glm::mat4& view,
        const glm::vec2& mousePosition,
        const glm::vec2& imageMinimum,
        const glm::vec2& imageSize,
        int framebufferWidth,
        int framebufferHeight);
    void loadVgeo(const std::filesystem::path& path, const char* successMessage);
    void convertMeshFile(
        const std::filesystem::path& sourcePath,
        const std::filesystem::path& outputPath);

    Renderer& renderer_;
    OrbitCamera& camera_;
    geology::GeologicalModel currentModel_;
    Renderer::RegionColorOverrides regionColorOverrides_;
    Renderer::RegionVisibilityOverrides regionVisibilityOverrides_;
    Renderer::RegionOpacityOverrides regionOpacityOverrides_;
    std::optional<glm::dvec3> mouseWorldPosition_;
    std::size_t selectedMeshIndex_ = 0;
    std::size_t selectedRegionIndex_ = 0;
    glm::vec3 northAxis_ = glm::vec3(0.0f);
    double modelBoundingRadius_ = 0.0;
    glm::dvec3 modelCenter_ = glm::dvec3(0.0);
    std::string modelLengthUnit_ = "model units";
    float lastPickTime_ = -1.0f;
    bool showRegionExplorer_ = true;
    bool showViewer_ = true;
    bool showCreaseEdges_ = true;
    bool showObjectOutline_ = false;
    bool showAllCellEdges_ = true;
    bool hasLoadedModel_ = false;
    bool hasSelectedRegion_ = false;
    bool hasNorthAxis_ = false;
    std::string status_;
    bool statusIsError_ = false;
    std::filesystem::path pendingSourcePath_;
    std::filesystem::path pendingOutputPath_;
    std::filesystem::path defaultModelDirectory_;
    bool openOverwritePrompt_ = false;
    bool overwritePromptOpen_ = false;
};

}
