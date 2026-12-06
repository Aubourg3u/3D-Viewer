#include "viewer/ui/main_menu.hpp"

#include <imgui.h>
#include <nfd.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <map>
#include <stdexcept>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>

#include "viewer/geology/model.hpp"
#include "viewer/geology/obj_importer.hpp"
#include "viewer/geology/vtk_importer.hpp"

namespace viewer {
namespace {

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

}

MainMenu::MainMenu(Renderer& renderer, OrbitCamera& camera)
    : renderer_(renderer), camera_(camera) {}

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
            ImGui::Separator();
            shouldExit = ImGui::MenuItem("Exit");
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("View")) {
            ImGui::MenuItem("Region Explorer", nullptr, &showRegionExplorer_);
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
    if (!status_.empty()) {
        const ImVec4 color = statusIsError_
            ? ImVec4(1.0f, 0.35f, 0.35f, 1.0f)
            : ImVec4(0.45f, 0.85f, 0.5f, 1.0f);
        ImGui::TextColored(color, "%s", status_.c_str());
    }
    if (showRegionExplorer_) {
        drawRegionExplorer();
        ImGui::SameLine();
    }
    drawViewer(time);
    ImGui::End();
    return shouldExit;
}

void MainMenu::drawRegionExplorer() {
    const float availableWidth = ImGui::GetContentRegionAvail().x;
    const float panelWidth = std::min(320.0f, availableWidth * 0.35f);
    ImGui::BeginChild("RegionExplorer", ImVec2(panelWidth, 0.0f), true);
    ImGui::TextUnformatted("Region explorer");
    ImGui::Separator();

    if (!hasLoadedModel_) {
        ImGui::TextWrapped("Convert a VTK or OBJ mesh to explore its regions.");
        ImGui::EndChild();
        return;
    }

    for (std::size_t meshIndex = 0; meshIndex < currentModel_.meshes.size(); ++meshIndex) {
        const geology::Mesh& mesh = currentModel_.meshes[meshIndex];
        ImGui::PushID(static_cast<int>(meshIndex));
        if (ImGui::TreeNode(mesh.name.c_str())) {
            for (std::size_t regionIndex = 0; regionIndex < mesh.regions.size(); ++regionIndex) {
                const geology::Region& region = mesh.regions[regionIndex];
                ImGui::PushID(static_cast<int>(regionIndex));
                const bool selected =
                    hasSelectedRegion_ &&
                    selectedMeshIndex_ == meshIndex &&
                    selectedRegionIndex_ == regionIndex;
                if (ImGui::Selectable(region.name.c_str(), selected)) {
                    selectedMeshIndex_ = meshIndex;
                    selectedRegionIndex_ = regionIndex;
                    hasSelectedRegion_ = true;
                }
                ImGui::PopID();
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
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
            : Renderer::defaultRegionColor(selectedRegionIndex_);
        if (ImGui::ColorEdit3("Color", &color.x)) {
            regionColorOverrides_[colorKey] = color;
            renderer_.loadModel(currentModel_, regionColorOverrides_);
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

    ImGui::EndChild();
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

    if (ImGui::IsItemHovered()) {
        const ImGuiIO& io = ImGui::GetIO();
        if (io.MouseWheel != 0.0f) {
            camera_.zoom(io.MouseWheel);
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            camera_.orbit(io.MouseDelta.x, io.MouseDelta.y);
        }
    }
}

void MainMenu::openModelFile() {
    const nfdu8filteritem_t filter{"VGEO geological model", "vgeo"};
    nfdu8char_t* selectedPath = nullptr;
    const nfdresult_t result = NFD_OpenDialogU8(&selectedPath, &filter, 1, nullptr);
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

void MainMenu::convertMesh() {
    const nfdu8filteritem_t filter{"Mesh files (VTK, OBJ)", "vtk,obj"};
    nfdu8char_t* selectedPath = nullptr;
    const nfdresult_t result = NFD_OpenDialogU8(&selectedPath, &filter, 1, nullptr);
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
    hasLoadedModel_ = true;
    hasSelectedRegion_ = false;
    status_ = successMessage + currentModel_.name;
    statusIsError_ = false;
}

}
