#include "viewer/ui/main_menu.hpp"

#include <imgui.h>
#include <imgui_internal.h>
#include <nfd.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <map>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "viewer/geology/model.hpp"
#include "viewer/geology/obj_importer.hpp"
#include "viewer/geology/vtk_importer.hpp"
#include "viewer/rendering/region_palette.hpp"
#include "viewer/rendering/scene_metadata.hpp"
#include "viewer/rendering/volume_cell_faces.hpp"

namespace viewer {
namespace {

std::filesystem::path preferencesFilePath() {
#ifdef _WIN32
    const wchar_t* roamingDirectory = _wgetenv(L"APPDATA");
    if (roamingDirectory == nullptr || roamingDirectory[0] == L'\0') {
        throw std::runtime_error("The APPDATA environment variable is not available.");
    }
    return std::filesystem::path(roamingDirectory) / L"GeologyViewer" / L"settings.ini";
#else
    const char* configDirectory = std::getenv("XDG_CONFIG_HOME");
    if (configDirectory != nullptr && configDirectory[0] != '\0') {
        return std::filesystem::u8path(configDirectory) / "geology-viewer" / "settings.ini";
    }
    const char* homeDirectory = std::getenv("HOME");
    if (homeDirectory == nullptr || homeDirectory[0] == '\0') {
        throw std::runtime_error("No user configuration directory is available.");
    }
    return std::filesystem::u8path(homeDirectory) / ".config" / "geology-viewer" / "settings.ini";
#endif
}

const char* cellTypeName(geology::CellType type) {
    switch (type) {
    case geology::CellType::Triangle:
        return "Triangle";
    case geology::CellType::Quadrilateral:
        return "Quadrilateral";
    case geology::CellType::Tetrahedron:
        return "Tetrahedron";
    case geology::CellType::Hexahedron:
        return "Hexahedron";
    case geology::CellType::Wedge:
        return "Wedge";
    case geology::CellType::Pyramid:
        return "Pyramid";
    }
    return "Unknown";
}

const char* pointDataKindName(geology::PointDataKind kind) {
    switch (kind) {
    case geology::PointDataKind::Scalar:
        return "Scalar";
    case geology::PointDataKind::Vector:
        return "Vector";
    case geology::PointDataKind::Normal:
        return "Normal";
    case geology::PointDataKind::Tensor:
        return "Tensor";
    case geology::PointDataKind::TextureCoordinate:
        return "Texture coordinate";
    case geology::PointDataKind::Color:
        return "Color";
    case geology::PointDataKind::Field:
        return "Field";
    case geology::PointDataKind::GlobalIds:
        return "Global IDs";
    }
    return "Unknown";
}

std::string propertyValueText(const geology::PropertyValue& value) {
    return std::visit([](const auto& typedValue) {
        using ValueType = std::decay_t<decltype(typedValue)>;
        if constexpr (std::is_same_v<ValueType, bool>) {
            return std::string(typedValue ? "true" : "false");
        } else if constexpr (std::is_same_v<ValueType, std::string>) {
            return typedValue;
        } else {
            return std::to_string(typedValue);
        }
    }, value);
}

bool intersectRayTriangle(
    const glm::dvec3& origin,
    const glm::dvec3& direction,
    const glm::dvec3& first,
    const glm::dvec3& second,
    const glm::dvec3& third,
    double& distance) {
    const glm::dvec3 firstEdge = second - first;
    const glm::dvec3 secondEdge = third - first;
    const glm::dvec3 perpendicular = glm::cross(direction, secondEdge);
    const double determinant = glm::dot(firstEdge, perpendicular);
    if (std::abs(determinant) < 1e-12) {
        return false;
    }

    const double inverseDeterminant = 1.0 / determinant;
    const glm::dvec3 fromFirst = origin - first;
    const double u = glm::dot(fromFirst, perpendicular) * inverseDeterminant;
    if (u < 0.0 || u > 1.0) {
        return false;
    }
    const glm::dvec3 crossProduct = glm::cross(fromFirst, firstEdge);
    const double v = glm::dot(direction, crossProduct) * inverseDeterminant;
    if (v < 0.0 || u + v > 1.0) {
        return false;
    }

    distance = glm::dot(secondEdge, crossProduct) * inverseDeterminant;
    return distance >= 0.0;
}

}

MainMenu::MainMenu(Renderer& renderer, OrbitCamera& camera)
    : renderer_(renderer), camera_(camera) {
    try {
        loadPreferences();
    } catch (const std::exception& error) {
        status_ = std::string("Unable to load model folder preference: ") + error.what();
        statusIsError_ = true;
    }
}

bool MainMenu::draw(float time) {
    bool shouldExit = false;
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            if (ImGui::MenuItem("Open VGEO...", "Ctrl+O")) {
                openModelFile();
            }
            if (ImGui::MenuItem("Convert Mesh...")) {
                convertMesh();
            }
            if (ImGui::MenuItem("Set Default Model Folder...")) {
                chooseModelFolder();
            }
            ImGui::Separator();
            shouldExit = ImGui::MenuItem("Exit");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View")) {
            ImGui::MenuItem("Region Explorer", nullptr, &showRegionExplorer_);
            ImGui::MenuItem("3D View", nullptr, &showViewer_);
            ImGui::MenuItem("All cell edges (X-ray)", nullptr, &showAllCellEdges_);
            ImGui::BeginDisabled(showAllCellEdges_);
            ImGui::MenuItem("Crease edges", nullptr, &showCreaseEdges_);
            ImGui::EndDisabled();
            ImGui::MenuItem("Object outline", nullptr, &showObjectOutline_);
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }

    if (openOverwritePrompt_) {
        ImGui::OpenPopup("Replace existing VGEO file?");
        openOverwritePrompt_ = false;
    }

    bool overwritePopupOpen = overwritePromptOpen_;
    if (ImGui::BeginPopupModal(
            "Replace existing VGEO file?",
            &overwritePopupOpen,
            ImGuiWindowFlags_AlwaysAutoResize)) {
        const std::string outputPath = pendingOutputPath_.u8string();
        ImGui::TextWrapped("A converted file already exists:\n%s\nReplace it?", outputPath.c_str());
        if (ImGui::Button("Replace")) {
            const std::filesystem::path sourcePath = pendingSourcePath_;
            const std::filesystem::path destinationPath = pendingOutputPath_;
            pendingSourcePath_.clear();
            pendingOutputPath_.clear();
            overwritePromptOpen_ = false;
            ImGui::CloseCurrentPopup();
            convertMeshFile(sourcePath, destinationPath);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            pendingSourcePath_.clear();
            pendingOutputPath_.clear();
            overwritePromptOpen_ = false;
            overwritePopupOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (!overwritePopupOpen && overwritePromptOpen_) {
        pendingSourcePath_.clear();
        pendingOutputPath_.clear();
        overwritePromptOpen_ = false;
    }

    const ImGuiID dockspaceId = ImHashStr("GeologyViewerDockSpace");
    if (ImGui::DockBuilderGetNode(dockspaceId) == nullptr) {
        ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspaceId, ImGui::GetMainViewport()->WorkSize);
        ImGuiID explorerDockId = 0;
        ImGuiID viewerDockId = 0;
        ImGui::DockBuilderSplitNode(
            dockspaceId,
            ImGuiDir_Left,
            0.15f,
            &explorerDockId,
            &viewerDockId
        );
        ImGui::DockBuilderDockWindow("Region Explorer", explorerDockId);
        ImGui::DockBuilderDockWindow("3D View", viewerDockId);
        ImGui::DockBuilderFinish(dockspaceId);
    }
    ImGui::DockSpaceOverViewport(dockspaceId, ImGui::GetMainViewport());
    if (showRegionExplorer_) {
        drawRegionExplorer();
    }
    drawViewer(time);
    drawStatusBar();
    return shouldExit;
}

void MainMenu::drawRegionExplorer() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(
        ImVec2(viewport->WorkPos.x + 8.0f, viewport->WorkPos.y + 8.0f),
        ImGuiCond_FirstUseEver
    );
    ImGui::SetNextWindowSize(ImVec2(340.0f, viewport->WorkSize.y - 44.0f), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin("Region Explorer", &showRegionExplorer_)) {
        ImGui::End();
        return;
    }
    ImGui::TextUnformatted("Region explorer");
    ImGui::Separator();

    if (!hasLoadedModel_) {
        ImGui::TextWrapped("Convert a VTK or OBJ mesh to explore its regions.");
        ImGui::End();
        return;
    }

    if (currentModel_.meshes.empty()) {
        ImGui::TextDisabled("This model contains no meshes.");
        ImGui::End();
        return;
    }

    for (std::size_t meshIndex = 0; meshIndex < currentModel_.meshes.size(); ++meshIndex) {
        const geology::Mesh& mesh = currentModel_.meshes[meshIndex];
        ImGui::PushID(static_cast<int>(meshIndex));
        if (ImGui::TreeNode(mesh.name.c_str())) {
            ImGui::TextDisabled("%zu cells | %zu vertices", mesh.cells.size(), mesh.vertices.size());
            if (mesh.regions.empty()) {
                ImGui::TextDisabled("No regions in this mesh");
            }
            for (std::size_t regionIndex = 0; regionIndex < mesh.regions.size(); ++regionIndex) {
                const geology::Region& region = mesh.regions[regionIndex];
                ImGui::PushID(static_cast<int>(regionIndex));
                const Renderer::RegionColorKey colorKey(meshIndex, regionIndex);
                const bool selected =
                    hasSelectedRegion_ &&
                    selectedMeshIndex_ == meshIndex &&
                    selectedRegionIndex_ == regionIndex;
                bool visible = regionVisibilityOverrides_.count(colorKey) == 0 ||
                    regionVisibilityOverrides_.at(colorKey);
                if (ImGui::Checkbox("##visible", &visible)) {
                    regionVisibilityOverrides_[colorKey] = visible;
                    applyRegionOverrides();
                }
                ImGui::SameLine(0.0f, 6.0f);
                const auto colorOverride = regionColorOverrides_.find(colorKey);
                const glm::vec3 color = colorOverride != regionColorOverrides_.end()
                    ? colorOverride->second
                    : rendering::defaultRegionColor(mesh, regionIndex);
                const float opacity = regionOpacityOverrides_.count(colorKey) == 0
                    ? 1.0f
                    : regionOpacityOverrides_.at(colorKey);
                ImGui::ColorButton(
                    "##swatch",
                    ImVec4(color.r, color.g, color.b, opacity),
                    ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_AlphaPreview,
                    ImVec2(14.0f, 14.0f)
                );
                ImGui::SameLine(0.0f, 6.0f);
                if (ImGui::Selectable(region.name.c_str(), selected)) {
                    selectedMeshIndex_ = meshIndex;
                    selectedRegionIndex_ = regionIndex;
                    hasSelectedRegion_ = true;
                }
                ImGui::PopID();
            }
            if (!mesh.pointDataArrays.empty() && ImGui::TreeNode("Point data")) {
                for (std::size_t arrayIndex = 0; arrayIndex < mesh.pointDataArrays.size(); ++arrayIndex) {
                    const geology::PointDataArray& array = mesh.pointDataArrays[arrayIndex];
                    ImGui::PushID(static_cast<int>(arrayIndex));
                    if (ImGui::TreeNode(array.name.c_str())) {
                        ImGui::TextDisabled(
                            "%s | %zu points | %zu component(s)",
                            pointDataKindName(array.kind),
                            mesh.vertices.size(),
                            array.componentCount
                        );
                        for (std::size_t component = 0; component < array.componentCount; ++component) {
                            const std::size_t firstValueIndex = component;
                            if (std::holds_alternative<std::int64_t>(array.values[firstValueIndex])) {
                                std::int64_t minimum = std::get<std::int64_t>(array.values[firstValueIndex]);
                                std::int64_t maximum = minimum;
                                for (std::size_t vertexIndex = 1;
                                     vertexIndex < mesh.vertices.size();
                                     ++vertexIndex) {
                                    const std::int64_t value = std::get<std::int64_t>(
                                        array.values[vertexIndex * array.componentCount + component]
                                    );
                                    minimum = std::min(minimum, value);
                                    maximum = std::max(maximum, value);
                                }
                                ImGui::BulletText(
                                    "Component %zu: %lld to %lld",
                                    component + 1,
                                    static_cast<long long>(minimum),
                                    static_cast<long long>(maximum)
                                );
                            } else {
                                double minimum = std::get<double>(array.values[firstValueIndex]);
                                double maximum = minimum;
                                for (std::size_t vertexIndex = 1;
                                     vertexIndex < mesh.vertices.size();
                                     ++vertexIndex) {
                                    const double value = std::get<double>(
                                        array.values[vertexIndex * array.componentCount + component]
                                    );
                                    minimum = std::min(minimum, value);
                                    maximum = std::max(maximum, value);
                                }
                                ImGui::BulletText(
                                    "Component %zu: %.6g to %.6g",
                                    component + 1,
                                    minimum,
                                    maximum
                                );
                            }
                        }
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }

    const bool hasRegions = std::any_of(
        currentModel_.meshes.begin(),
        currentModel_.meshes.end(),
        [](const geology::Mesh& mesh) { return !mesh.regions.empty(); }
    );
    if (!hasRegions) {
        ImGui::TextDisabled("No regions are available in this model.");
    } else if (!hasSelectedRegion_) {
        ImGui::TextDisabled("Select a region to edit its color and opacity.");
    }

    if (hasSelectedRegion_ &&
        selectedMeshIndex_ < currentModel_.meshes.size() &&
        selectedRegionIndex_ < currentModel_.meshes[selectedMeshIndex_].regions.size()) {
        const geology::Mesh& mesh = currentModel_.meshes[selectedMeshIndex_];
        const geology::Region& region = mesh.regions[selectedRegionIndex_];
        ImGui::Separator();
        ImGui::TextUnformatted("Region details");
        ImGui::TextWrapped("Name: %s", region.name.c_str());
        ImGui::TextWrapped("Mesh: %s", mesh.name.c_str());
        ImGui::Text("Cells: %zu", region.cellIndices.size());

        std::map<geology::CellType, std::size_t> cellTypeCounts;
        for (const std::uint64_t cellIndex : region.cellIndices) {
            ++cellTypeCounts[mesh.cells[static_cast<std::size_t>(cellIndex)].type];
        }
        if (!cellTypeCounts.empty()) {
            ImGui::TextUnformatted("Cell types:");
            for (const auto& entry : cellTypeCounts) {
                ImGui::BulletText("%s: %zu", cellTypeName(entry.first), entry.second);
            }
        }

        const Renderer::RegionColorKey colorKey(selectedMeshIndex_, selectedRegionIndex_);
        const auto colorOverride = regionColorOverrides_.find(colorKey);
        glm::vec3 color = colorOverride != regionColorOverrides_.end()
            ? colorOverride->second
            : rendering::defaultRegionColor(mesh, selectedRegionIndex_);
        if (ImGui::ColorEdit3("Color", &color.x)) {
            regionColorOverrides_[colorKey] = color;
            applyRegionOverrides();
        }

        float opacityPercent = 100.0f * (regionOpacityOverrides_.count(colorKey) == 0
            ? 1.0f
            : regionOpacityOverrides_.at(colorKey));
        if (ImGui::SliderFloat(
                "Opacity",
                &opacityPercent,
                0.0f,
                100.0f,
                "%.0f%%",
                ImGuiSliderFlags_AlwaysClamp)) {
            regionOpacityOverrides_[colorKey] = opacityPercent / 100.0f;
            applyRegionOverrides();
        }

        ImGui::Separator();
        ImGui::TextUnformatted("Properties");
        if (region.properties.empty()) {
            ImGui::TextDisabled("No properties");
        } else {
            for (const auto& property : region.properties) {
                const std::string value = propertyValueText(property.second);
                ImGui::TextWrapped("%s: %s", property.first.c_str(), value.c_str());
            }
        }
    }

    ImGui::End();
}

void MainMenu::applyRegionOverrides() {
    renderer_.loadModel(
        currentModel_,
        regionColorOverrides_,
        regionVisibilityOverrides_,
        regionOpacityOverrides_
    );
}

void MainMenu::drawViewer(float time) {
    if (!showViewer_) {
        mouseWorldPosition_.reset();
        lastPickTime_ = -1.0f;
        return;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(
        ImVec2(viewport->WorkPos.x + 356.0f, viewport->WorkPos.y + 8.0f),
        ImGuiCond_FirstUseEver
    );
    ImGui::SetNextWindowSize(
        ImVec2(std::max(480.0f, viewport->WorkSize.x - 364.0f), viewport->WorkSize.y - 44.0f),
        ImGuiCond_FirstUseEver
    );
    if (!ImGui::Begin("3D View", &showViewer_)) {
        ImGui::End();
        mouseWorldPosition_.reset();
        lastPickTime_ = -1.0f;
        return;
    }

    const ImVec2 available = ImGui::GetContentRegionAvail();
    const ImVec2 framebufferScale = ImGui::GetIO().DisplayFramebufferScale;
    const float scaleX = framebufferScale.x > 0.0f ? framebufferScale.x : 1.0f;
    const float scaleY = framebufferScale.y > 0.0f ? framebufferScale.y : 1.0f;
    const int width = static_cast<int>(std::ceil(available.x * scaleX));
    const int height = static_cast<int>(std::ceil(available.y * scaleY));
    if (width <= 0 || height <= 0) {
        ImGui::End();
        return;
    }

    const glm::mat4 view = camera_.viewMatrix();
    renderer_.render(
        view,
        width,
        height,
        time,
        showCreaseEdges_,
        showObjectOutline_,
        showAllCellEdges_
    );
    const ImTextureID texture = (ImTextureID)(intptr_t)renderer_.colorTexture();
    ImGui::Image(texture, available,
        ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    const ImVec2 imageMinimum = ImGui::GetItemRectMin();
    const ImVec2 imageSize = ImGui::GetItemRectSize();
    const bool viewerHovered = ImGui::IsItemHovered();
    if (viewerHovered) {
        const ImVec2 mousePosition = ImGui::GetIO().MousePos;
        if (lastPickTime_ < 0.0f || time - lastPickTime_ >= 0.1f) {
            updateMouseWorldPosition(
                view,
                glm::vec2(mousePosition.x, mousePosition.y),
                glm::vec2(imageMinimum.x, imageMinimum.y),
                glm::vec2(imageSize.x, imageSize.y),
                width,
                height
            );
            lastPickTime_ = time;
        }
    } else {
        mouseWorldPosition_.reset();
        lastPickTime_ = -1.0f;
    }
    drawSceneOverlays(view, width, height, scaleX, scaleY);

    if (viewerHovered) {
        const ImGuiIO& io = ImGui::GetIO();
        if (io.MouseWheel != 0.0f) {
            camera_.zoom(io.MouseWheel);
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            camera_.orbit(io.MouseDelta.x, io.MouseDelta.y);
        }
    }
    ImGui::End();
}

void MainMenu::drawStatusBar() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    constexpr float height = 28.0f;
    ImGui::SetNextWindowPos(
        ImVec2(viewport->WorkPos.x, viewport->WorkPos.y + viewport->WorkSize.y - height)
    );
    ImGui::SetNextWindowSize(ImVec2(viewport->WorkSize.x, height));
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoDocking |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoNav |
        ImGuiWindowFlags_NoFocusOnAppearing;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 5.0f));
    if (ImGui::Begin("Status bar", nullptr, flags)) {
        ImGui::Text("FPS %.0f  |  Triangles %zu", ImGui::GetIO().Framerate, renderer_.triangleCount());
        if (mouseWorldPosition_) {
            ImGui::SameLine();
            ImGui::Text(
                "|  X %.3f  Y %.3f  Z %.3f %s",
                mouseWorldPosition_->x,
                mouseWorldPosition_->y,
                mouseWorldPosition_->z,
                modelLengthUnit_.c_str()
            );
        }
        if (!status_.empty()) {
            ImGui::SameLine();
            const ImVec4 color = statusIsError_
                ? ImVec4(1.0f, 0.35f, 0.35f, 1.0f)
                : ImVec4(0.55f, 0.82f, 0.60f, 1.0f);
            ImGui::TextColored(color, "| %s", status_.c_str());
        }
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void MainMenu::updateMouseWorldPosition(
    const glm::mat4& view,
    const glm::vec2& mousePosition,
    const glm::vec2& imageMinimum,
    const glm::vec2& imageSize,
    int framebufferWidth,
    int framebufferHeight) {
    mouseWorldPosition_.reset();
    if (!hasLoadedModel_ || imageSize.x <= 0.0f || imageSize.y <= 0.0f ||
        framebufferWidth <= 0 || framebufferHeight <= 0 || modelBoundingRadius_ <= 0.0) {
        return;
    }

    const glm::vec2 imagePosition = (mousePosition - imageMinimum) / imageSize;
    if (imagePosition.x < 0.0f || imagePosition.x > 1.0f ||
        imagePosition.y < 0.0f || imagePosition.y > 1.0f) {
        return;
    }

    const glm::vec2 normalizedDevicePosition(
        imagePosition.x * 2.0f - 1.0f,
        1.0f - imagePosition.y * 2.0f
    );
    const glm::mat4 projection = glm::perspective(
        glm::radians(45.0f),
        static_cast<float>(framebufferWidth) / static_cast<float>(framebufferHeight),
        0.01f,
        100.0f
    );
    const glm::mat4 inverseViewProjection = glm::inverse(projection * view);
    glm::vec4 nearPoint = inverseViewProjection *
        glm::vec4(normalizedDevicePosition.x, normalizedDevicePosition.y, -1.0f, 1.0f);
    glm::vec4 farPoint = inverseViewProjection *
        glm::vec4(normalizedDevicePosition.x, normalizedDevicePosition.y, 1.0f, 1.0f);
    if (std::abs(nearPoint.w) < 1e-8f || std::abs(farPoint.w) < 1e-8f) {
        return;
    }
    nearPoint /= nearPoint.w;
    farPoint /= farPoint.w;

    const double sourceScale = modelBoundingRadius_ / 0.45;
    const glm::dvec3 rayOrigin = modelCenter_ + glm::dvec3(nearPoint) * sourceScale;
    const glm::dvec3 rayDirection = glm::normalize(glm::dvec3(farPoint - nearPoint));
    double nearestDistance = std::numeric_limits<double>::max();
    glm::dvec3 nearestPoint(0.0);

    std::vector<std::vector<bool>> pickableCells;
    pickableCells.reserve(currentModel_.meshes.size());
    for (std::size_t meshIndex = 0; meshIndex < currentModel_.meshes.size(); ++meshIndex) {
        const geology::Mesh& mesh = currentModel_.meshes[meshIndex];
        std::vector<bool> hasRegion(mesh.cells.size(), false);
        std::vector<bool> visibleCell(mesh.cells.size(), false);
        for (std::size_t regionIndex = 0; regionIndex < mesh.regions.size(); ++regionIndex) {
            const Renderer::RegionColorKey key(meshIndex, regionIndex);
            const auto visibility = regionVisibilityOverrides_.find(key);
            const auto opacity = regionOpacityOverrides_.find(key);
            const bool regionVisible =
                (visibility == regionVisibilityOverrides_.end() || visibility->second) &&
                (opacity == regionOpacityOverrides_.end() || opacity->second > 0.0f);
            for (const std::uint64_t cellIndex : mesh.regions[regionIndex].cellIndices) {
                const std::size_t index = static_cast<std::size_t>(cellIndex);
                hasRegion[index] = true;
                if (regionVisible) {
                    visibleCell[index] = true;
                }
            }
        }
        for (std::size_t cellIndex = 0; cellIndex < mesh.cells.size(); ++cellIndex) {
            if (!hasRegion[cellIndex]) {
                visibleCell[cellIndex] = true;
            }
        }
        pickableCells.push_back(std::move(visibleCell));
    }

    for (std::size_t meshIndex = 0; meshIndex < currentModel_.meshes.size(); ++meshIndex) {
        const geology::Mesh& mesh = currentModel_.meshes[meshIndex];
        for (std::size_t cellIndex = 0; cellIndex < mesh.cells.size(); ++cellIndex) {
            if (!pickableCells[meshIndex][cellIndex]) {
                continue;
            }
            const geology::Cell& cell = mesh.cells[cellIndex];
            const auto testFace = [&](const std::vector<std::uint64_t>& face) {
                for (std::size_t triangle = 1; triangle + 1 < face.size(); ++triangle) {
                    const auto position = [&mesh](std::uint64_t index) {
                        const geology::Vertex& vertex = mesh.vertices[static_cast<std::size_t>(index)];
                        return glm::dvec3(vertex.x, vertex.y, vertex.z);
                    };
                    double distance = 0.0;
                    if (intersectRayTriangle(
                            rayOrigin,
                            rayDirection,
                            position(face[0]),
                            position(face[triangle]),
                            position(face[triangle + 1]),
                            distance) &&
                        distance < nearestDistance) {
                        nearestDistance = distance;
                        nearestPoint = rayOrigin + rayDirection * distance;
                    }
                }
            };
            if (cell.type == geology::CellType::Triangle ||
                cell.type == geology::CellType::Quadrilateral) {
                testFace(cell.vertexIndices);
            } else {
                for (const std::vector<std::size_t>& localFace :
                    rendering::volumeCellFaces(cell.type)) {
                    std::vector<std::uint64_t> face;
                    face.reserve(localFace.size());
                    for (const std::size_t localIndex : localFace) {
                        face.push_back(cell.vertexIndices[localIndex]);
                    }
                    testFace(face);
                }
            }
        }
    }

    if (nearestDistance < std::numeric_limits<double>::max()) {
        mouseWorldPosition_ = nearestPoint;
    }
}

void MainMenu::loadPreferences() {
    defaultModelDirectory_ = std::filesystem::current_path();
    const std::filesystem::path settingsPath = preferencesFilePath();
    std::error_code filesystemError;
    const bool settingsExist = std::filesystem::exists(settingsPath, filesystemError);
    if (filesystemError) {
        throw std::filesystem::filesystem_error(
            "Unable to check model folder preferences", settingsPath, filesystemError);
    }
    if (!settingsExist) {
        return;
    }

    std::ifstream settingsFile(settingsPath, std::ios::binary);
    if (!settingsFile) {
        throw std::runtime_error("Unable to read model folder preferences.");
    }
    std::string savedDirectory;
    if (!std::getline(settingsFile, savedDirectory)) {
        throw std::runtime_error("Model folder preferences are empty.");
    }
    if (!savedDirectory.empty() && savedDirectory.back() == '\r') {
        savedDirectory.pop_back();
    }

    const std::filesystem::path configuredDirectory = std::filesystem::u8path(savedDirectory);
    filesystemError.clear();
    if (!std::filesystem::is_directory(configuredDirectory, filesystemError)) {
        if (filesystemError) {
            throw std::filesystem::filesystem_error(
                "Unable to validate the configured model folder",
                configuredDirectory,
                filesystemError
            );
        }
        throw std::runtime_error("The configured model folder no longer exists.");
    }
    defaultModelDirectory_ = configuredDirectory;
}

void MainMenu::savePreferences(const std::filesystem::path& modelDirectory) const {
    const std::filesystem::path settingsPath = preferencesFilePath();
    std::filesystem::create_directories(settingsPath.parent_path());
    std::ofstream settingsFile(settingsPath, std::ios::binary | std::ios::trunc);
    if (!settingsFile) {
        throw std::runtime_error("Unable to create model folder preferences.");
    }
    const std::string utf8Directory = modelDirectory.u8string();
    settingsFile.write(utf8Directory.data(), static_cast<std::streamsize>(utf8Directory.size()));
    settingsFile.put('\n');
    settingsFile.close();
    if (!settingsFile) {
        throw std::runtime_error("Unable to save model folder preferences.");
    }
}

void MainMenu::chooseModelFolder() {
    const std::string defaultPath = defaultModelDirectory_.u8string();
    nfdu8char_t* selectedPath = nullptr;
    const nfdresult_t result = NFD_PickFolderU8(
        &selectedPath,
        defaultPath.empty() ? nullptr : defaultPath.c_str()
    );
    if (result == NFD_CANCEL) {
        return;
    }
    if (result == NFD_ERROR) {
        const char* error = NFD_GetError();
        status_ = std::string("Folder dialog failed: ") + (error != nullptr ? error : "unknown error");
        statusIsError_ = true;
        return;
    }
    if (selectedPath == nullptr) {
        status_ = "Folder dialog returned an empty path.";
        statusIsError_ = true;
        return;
    }

    const auto releasePath = [](nfdu8char_t* path) {
        if (path != nullptr) {
            NFD_FreePathU8(path);
        }
    };
    const std::unique_ptr<nfdu8char_t, decltype(releasePath)> selectedPathOwner(selectedPath, releasePath);

    try {
        const std::filesystem::path selectedDirectory =
            std::filesystem::u8path(selectedPathOwner.get());
        std::error_code filesystemError;
        if (!std::filesystem::is_directory(selectedDirectory, filesystemError)) {
            if (filesystemError) {
                throw std::filesystem::filesystem_error(
                    "Unable to validate the selected model folder",
                    selectedDirectory,
                    filesystemError
                );
            }
            throw std::runtime_error("The selected model folder does not exist.");
        }

        const std::filesystem::path absoluteDirectory =
            std::filesystem::absolute(selectedDirectory);
        savePreferences(absoluteDirectory);
        defaultModelDirectory_ = absoluteDirectory;
        status_ = "Default model folder: " + absoluteDirectory.u8string();
        statusIsError_ = false;
    } catch (const std::exception& error) {
        status_ = error.what();
        statusIsError_ = true;
    }
}

void MainMenu::openModelFile() {
    const nfdu8filteritem_t filter{"VGEO geological model", "vgeo"};
    nfdu8char_t* selectedPath = nullptr;
    const std::string defaultPath = defaultModelDirectory_.u8string();
    const nfdresult_t result = NFD_OpenDialogU8(
        &selectedPath,
        &filter,
        1,
        defaultPath.empty() ? nullptr : defaultPath.c_str()
    );
    if (result == NFD_CANCEL) {
        return;
    }
    if (result == NFD_ERROR) {
        const char* error = NFD_GetError();
        status_ = std::string("File dialog failed: ") + (error != nullptr ? error : "unknown error");
        statusIsError_ = true;
        return;
    }
    if (selectedPath == nullptr) {
        status_ = "File dialog returned an empty path.";
        statusIsError_ = true;
        return;
    }

    const auto releasePath = [](nfdu8char_t* path) {
        if (path != nullptr) {
            NFD_FreePathU8(path);
        }
    };
    const std::unique_ptr<nfdu8char_t, decltype(releasePath)> selectedPathOwner(selectedPath, releasePath);

    try {
        loadVgeo(std::filesystem::u8path(selectedPathOwner.get()), "Loaded: ");
    } catch (const std::exception& error) {
        status_ = error.what();
        statusIsError_ = true;
    }
}

void MainMenu::drawSceneOverlays(
    const glm::mat4& view,
    int framebufferWidth,
    int framebufferHeight,
    float scaleX,
    float scaleY) {
    const ImVec2 imageMinimum = ImGui::GetItemRectMin();
    const ImVec2 imageSize = ImGui::GetItemRectSize();
    ImDrawList* drawList = ImGui::GetWindowDrawList();

    const int gizmoSize = std::min({96, framebufferWidth - 24, framebufferHeight - 24});
    if (gizmoSize > 24) {
        constexpr float gizmoMargin = 16.0f;
        const ImVec2 center(
            imageMinimum.x + (gizmoMargin + static_cast<float>(gizmoSize) * 0.5f) / scaleX,
            imageMinimum.y + imageSize.y -
                (gizmoMargin + static_cast<float>(gizmoSize) * 0.5f) / scaleY
        );
        const glm::mat3 viewRotation(view);
        const glm::vec3 axes[] = {
            {1.0f, 0.0f, 0.0f},
            {0.0f, 1.0f, 0.0f},
            {0.0f, 0.0f, 1.0f}
        };
        const ImU32 axisColors[] = {
            IM_COL32(209, 122, 92, 255),
            IM_COL32(143, 179, 120, 255),
            IM_COL32(110, 156, 189, 255)
        };
        const char* axisLabels[] = {"X", "Y", "Z"};
        const float axisLength = static_cast<float>(gizmoSize) * 0.32f;
        for (std::size_t index = 0; index < 3; ++index) {
            const glm::vec3 direction = viewRotation * axes[index];
            const ImVec2 labelPosition(
                center.x + direction.x * axisLength / scaleX - 4.0f,
                center.y - direction.y * axisLength / scaleY - 7.0f
            );
            drawList->AddText(labelPosition, axisColors[index], axisLabels[index]);
        }
    }

    if (hasNorthAxis_) {
        const ImVec2 compassCenter(
            imageMinimum.x + 52.0f / scaleX,
            imageMinimum.y + 52.0f / scaleY
        );
        drawList->AddCircle(compassCenter, 22.0f, IM_COL32(205, 210, 218, 180), 24, 1.0f);
        const glm::vec3 viewNorth = glm::mat3(view) * northAxis_;
        glm::vec2 screenDirection(viewNorth.x, -viewNorth.y);
        const float directionLength = glm::length(screenDirection);
        if (directionLength > 0.001f) {
            screenDirection /= directionLength;
            const ImVec2 tip(
                compassCenter.x + screenDirection.x * 17.0f,
                compassCenter.y + screenDirection.y * 17.0f
            );
            const ImVec2 perpendicular(-screenDirection.y, screenDirection.x);
            const ImU32 northColor = IM_COL32(222, 174, 105, 255);
            drawList->AddLine(compassCenter, tip, northColor, 2.0f);
            drawList->AddLine(
                tip,
                ImVec2(tip.x - screenDirection.x * 7.0f + perpendicular.x * 4.0f,
                    tip.y - screenDirection.y * 7.0f + perpendicular.y * 4.0f),
                northColor,
                2.0f
            );
            drawList->AddLine(
                tip,
                ImVec2(tip.x - screenDirection.x * 7.0f - perpendicular.x * 4.0f,
                    tip.y - screenDirection.y * 7.0f - perpendicular.y * 4.0f),
                northColor,
                2.0f
            );
        }
        drawList->AddText(
            ImVec2(compassCenter.x - 4.0f, compassCenter.y - 31.0f),
            IM_COL32(232, 224, 207, 255),
            "N"
        );
    }

    if (framebufferHeight <= 0 || imageSize.x <= 0.0f) {
        return;
    }
    const double unitsPerRenderUnit = hasLoadedModel_ && modelBoundingRadius_ > 0.0
        ? modelBoundingRadius_ / 0.45
        : 1.0;
    const double unitsPerPixel =
        2.0 * camera_.distance() * std::tan(glm::radians(22.5f)) /
        static_cast<double>(framebufferHeight) * unitsPerRenderUnit;
    const double targetLength = std::min(110.0, static_cast<double>(imageSize.x) * scaleX * 0.28) *
        unitsPerPixel;
    if (!std::isfinite(targetLength) || targetLength <= 0.0) {
        return;
    }

    const double magnitude = std::pow(10.0, std::floor(std::log10(targetLength)));
    const double normalizedLength = targetLength / magnitude;
    const double scaleValue = (normalizedLength >= 5.0 ? 5.0 : (normalizedLength >= 2.0 ? 2.0 : 1.0)) *
        magnitude;
    const float barPixels = static_cast<float>(scaleValue / unitsPerPixel / scaleX);
    const float padding = 14.0f;
    const float barRight = imageMinimum.x + imageSize.x - padding;
    const float barY = imageMinimum.y + imageSize.y - padding;
    const float barLeft = barRight - barPixels;
    drawList->AddRectFilled(
        ImVec2(barLeft - 8.0f, barY - 30.0f),
        ImVec2(barRight + 8.0f, barY + 7.0f),
        IM_COL32(10, 13, 18, 175),
        3.0f
    );
    const ImU32 scaleColor = IM_COL32(226, 225, 214, 255);
    drawList->AddLine(ImVec2(barLeft, barY), ImVec2(barRight, barY), scaleColor, 2.0f);
    drawList->AddLine(ImVec2(barLeft, barY - 4.0f), ImVec2(barLeft, barY + 2.0f), scaleColor, 2.0f);
    drawList->AddLine(ImVec2(barRight, barY - 4.0f), ImVec2(barRight, barY + 2.0f), scaleColor, 2.0f);
    std::ostringstream scaleLabel;
    scaleLabel << std::setprecision(3) << scaleValue << ' ' << modelLengthUnit_;
    const std::string label = scaleLabel.str();
    drawList->AddText(ImVec2(barLeft, barY - 23.0f), scaleColor, label.c_str());
}

void MainMenu::convertMesh() {
    const nfdu8filteritem_t filter{"Mesh files (VTK, OBJ)", "vtk,obj"};
    nfdu8char_t* selectedPath = nullptr;
    const std::string defaultPath = defaultModelDirectory_.u8string();
    const nfdresult_t result = NFD_OpenDialogU8(
        &selectedPath,
        &filter,
        1,
        defaultPath.empty() ? nullptr : defaultPath.c_str()
    );
    if (result == NFD_CANCEL) {
        return;
    }
    if (result == NFD_ERROR) {
        const char* error = NFD_GetError();
        status_ = std::string("File dialog failed: ") + (error != nullptr ? error : "unknown error");
        statusIsError_ = true;
        return;
    }
    if (selectedPath == nullptr) {
        status_ = "File dialog returned an empty path.";
        statusIsError_ = true;
        return;
    }

    const auto releasePath = [](nfdu8char_t* path) {
        if (path != nullptr) {
            NFD_FreePathU8(path);
        }
    };
    const std::unique_ptr<nfdu8char_t, decltype(releasePath)> selectedPathOwner(selectedPath, releasePath);

    try {
        const std::filesystem::path sourcePath = std::filesystem::u8path(selectedPathOwner.get());
        std::filesystem::path outputPath = sourcePath;
        outputPath.replace_extension(".vgeo");

        std::error_code filesystemError;
        if (std::filesystem::exists(outputPath, filesystemError)) {
            pendingSourcePath_ = sourcePath;
            pendingOutputPath_ = outputPath;
            overwritePromptOpen_ = true;
            openOverwritePrompt_ = true;
            return;
        }
        if (filesystemError) {
            throw std::filesystem::filesystem_error(
                "Unable to check the output path", outputPath, filesystemError);
        }

        convertMeshFile(sourcePath, outputPath);
    } catch (const std::exception& error) {
        status_ = error.what();
        statusIsError_ = true;
    }
}

void MainMenu::convertMeshFile(
    const std::filesystem::path& sourcePath,
    const std::filesystem::path& outputPath) {
    try {
        std::string extension = sourcePath.extension().u8string();
        std::transform(extension.begin(), extension.end(), extension.begin(), [](char character) {
            return character >= 'A' && character <= 'Z'
                ? static_cast<char>(character - 'A' + 'a')
                : character;
        });

        geology::GeologicalModel model;
        if (extension == ".vtk") {
            model = geology::importLegacyVtkAscii(sourcePath);
        } else if (extension == ".obj") {
            model = geology::importWavefrontObj(sourcePath);
        } else {
            throw std::runtime_error("Unsupported mesh file extension: " + extension);
        }
        geology::ModelFile::save(outputPath, model);
        loadVgeo(outputPath, "Converted and loaded: ");
    } catch (const std::exception& error) {
        status_ = error.what();
        statusIsError_ = true;
    }
}

void MainMenu::loadVgeo(const std::filesystem::path& path, const char* successMessage) {
    geology::GeologicalModel loadedModel = geology::ModelFile::load(path);
    renderer_.loadModel(loadedModel);
    currentModel_ = std::move(loadedModel);
    regionColorOverrides_.clear();
    regionVisibilityOverrides_.clear();
    regionOpacityOverrides_.clear();
    mouseWorldPosition_.reset();
    lastPickTime_ = -1.0f;
    glm::dvec3 minimum(std::numeric_limits<double>::max());
    glm::dvec3 maximum(std::numeric_limits<double>::lowest());
    bool hasVertices = false;
    for (const geology::Mesh& mesh : currentModel_.meshes) {
        for (const geology::Vertex& vertex : mesh.vertices) {
            minimum = glm::min(minimum, glm::dvec3(vertex.x, vertex.y, vertex.z));
            maximum = glm::max(maximum, glm::dvec3(vertex.x, vertex.y, vertex.z));
            hasVertices = true;
        }
    }
    if (hasVertices) {
        modelCenter_ = minimum * 0.5 + maximum * 0.5;
        const glm::dvec3 halfExtent = maximum * 0.5 - minimum * 0.5;
        modelBoundingRadius_ = std::hypot(halfExtent.x, halfExtent.y, halfExtent.z);
    } else {
        modelCenter_ = glm::dvec3(0.0);
        modelBoundingRadius_ = 0.0;
    }

    modelLengthUnit_ = "model units";
    const auto lengthUnit = currentModel_.properties.find("length_unit");
    if (lengthUnit != currentModel_.properties.end()) {
        if (const auto* unit = std::get_if<std::string>(&lengthUnit->second)) {
            modelLengthUnit_ = *unit;
        }
    }
    northAxis_ = glm::vec3(0.0f);
    hasNorthAxis_ = rendering::readNorthAxis(currentModel_.properties, northAxis_);
    hasLoadedModel_ = true;
    hasSelectedRegion_ = false;
    status_ = successMessage + currentModel_.name;
    statusIsError_ = false;
}

}
