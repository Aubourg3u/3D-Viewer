#include "viewer/ui/main_menu.hpp"

#include <imgui.h>
#include <nfd.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <system_error>

#include "viewer/geology/model.hpp"
#include "viewer/geology/obj_importer.hpp"
#include "viewer/geology/vtk_importer.hpp"

namespace viewer {

MainMenu::MainMenu(Renderer& renderer, OrbitCamera& camera)
    : renderer_(renderer), camera_(camera) {}

bool MainMenu::draw(float time) {
    bool shouldExit = false;
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("File")) {
            ImGui::MenuItem("Open VGEO...", "Ctrl+O", false, false);
            if (ImGui::MenuItem("Convert Mesh...")) {
                convertMesh();
            }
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
    if (!status_.empty()) {
        const ImVec4 color = statusIsError_
            ? ImVec4(1.0f, 0.35f, 0.35f, 1.0f)
            : ImVec4(0.45f, 0.85f, 0.5f, 1.0f);
        ImGui::TextColored(color, "%s", status_.c_str());
    }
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
            throw std::runtime_error("Output already exists; it was not overwritten: " + outputPath.u8string());
        }
        if (filesystemError) {
            throw std::filesystem::filesystem_error(
                "Unable to check the output path", outputPath, filesystemError);
        }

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
        status_ = "Conversion complete: " + outputPath.u8string();
        statusIsError_ = false;
    } catch (const std::exception& error) {
        status_ = error.what();
        statusIsError_ = true;
    }
}

}
