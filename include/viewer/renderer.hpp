#pragma once

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <cstddef>
#include <map>
#include <utility>

namespace viewer::geology {
struct GeologicalModel;
}

namespace viewer {

class Renderer {
public:
    using RegionColorKey = std::pair<std::size_t, std::size_t>;
    using RegionColorOverrides = std::map<RegionColorKey, glm::vec3>;

    void initialize();
    void loadModel(
        const geology::GeologicalModel& model,
        const RegionColorOverrides& regionColorOverrides = {});
    void render(const glm::mat4& view, int width, int height, float time);
    void shutdown() noexcept;

    GLuint colorTexture() const noexcept;
    static glm::vec3 defaultRegionColor(std::size_t regionIndex) noexcept;

private:
    void resizeFramebuffer(int width, int height);

    GLuint shaderProgram_ = 0;
    GLuint vertexArray_ = 0;
    GLuint vertexBuffer_ = 0;
    GLuint indexBuffer_ = 0;
    GLuint framebuffer_ = 0;
    GLuint colorTexture_ = 0;
    GLuint multisampleFramebuffer_ = 0;
    GLuint multisampleColorBuffer_ = 0;
    GLuint depthBuffer_ = 0;
    GLint mvpLocation_ = -1;
    GLint brightnessLocation_ = -1;
    GLsizei sampleCount_ = 1;
    GLsizei indexCount_ = 36;
    int framebufferWidth_ = 0;
    int framebufferHeight_ = 0;
};

}
