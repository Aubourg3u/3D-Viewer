#pragma once

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <cstddef>
#include <array>
#include <map>
#include <utility>
#include <vector>

namespace viewer::geology {
struct GeologicalModel;
}

namespace viewer {

class Renderer {
public:
    using RegionColorKey = std::pair<std::size_t, std::size_t>;
    using RegionColorOverrides = std::map<RegionColorKey, glm::vec3>;
    using RegionVisibilityOverrides = std::map<RegionColorKey, bool>;
    using RegionOpacityOverrides = std::map<RegionColorKey, float>;

    void initialize();
    void loadModel(
        const geology::GeologicalModel& model,
        const RegionColorOverrides& regionColorOverrides = {},
        const RegionVisibilityOverrides& regionVisibilityOverrides = {},
        const RegionOpacityOverrides& regionOpacityOverrides = {});
    void render(
        const glm::mat4& view,
        int width,
        int height,
        float time,
        bool showCreaseEdges,
        bool showObjectOutline,
        bool showAllCellEdges);
    void shutdown() noexcept;

    GLuint colorTexture() const noexcept;
    std::size_t triangleCount() const noexcept;

private:
    struct TransparentTriangle {
        glm::vec3 center;
        std::array<GLuint, 3> indices;
    };

    void resizeFramebuffer(int width, int height);

    GLuint shaderProgram_ = 0;
    GLuint vertexArray_ = 0;
    GLuint vertexBuffer_ = 0;
    GLuint indexBuffer_ = 0;
    GLuint backgroundVertexArray_ = 0;
    GLuint backgroundVertexBuffer_ = 0;
    GLuint gridVertexArray_ = 0;
    GLuint gridVertexBuffer_ = 0;
    GLuint gizmoVertexArray_ = 0;
    GLuint gizmoVertexBuffer_ = 0;
    GLuint edgeVertexArray_ = 0;
    GLuint edgeVertexBuffer_ = 0;
    GLuint cellEdgeVertexArray_ = 0;
    GLuint cellEdgeVertexBuffer_ = 0;
    GLuint transparentIndexBuffer_ = 0;
    GLuint framebuffer_ = 0;
    GLuint colorTexture_ = 0;
    GLuint multisampleFramebuffer_ = 0;
    GLuint multisampleColorBuffer_ = 0;
    GLuint depthBuffer_ = 0;
    GLint mvpLocation_ = -1;
    GLint brightnessLocation_ = -1;
    GLint normalMatrixLocation_ = -1;
    GLint lightDirectionLocation_ = -1;
    GLint worldUpLocation_ = -1;
    GLint modelViewLocation_ = -1;
    GLint viewportSizeLocation_ = -1;
    GLint lightingEnabledLocation_ = -1;
    GLint fogEnabledLocation_ = -1;
    GLint outlinePassLocation_ = -1;
    GLint outlineExpansionLocation_ = -1;
    GLint outlineColorLocation_ = -1;
    GLint opaqueDepthPassLocation_ = -1;
    GLsizei sampleCount_ = 1;
    GLsizei indexCount_ = 36;
    GLsizei gridVertexCount_ = 0;
    GLsizei edgeVertexCount_ = 0;
    GLsizei cellEdgeVertexCount_ = 0;
    GLsizei opaqueIndexCount_ = 0;
    std::vector<TransparentTriangle> transparentTriangles_;
    bool hasTransparentFaces_ = false;
    int framebufferWidth_ = 0;
    int framebufferHeight_ = 0;
};

}
