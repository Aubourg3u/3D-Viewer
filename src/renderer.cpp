#include "viewer/renderer.hpp"

#include "viewer/geology/model.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace viewer {
namespace {

const char* vertexShaderSource = R"(
#version 330 core
layout (location = 0) in vec3 aPos;
layout (location = 1) in vec3 aColor;
uniform mat4 uMVP;
out vec3 faceColor;
void main() {
    gl_Position = uMVP * vec4(aPos, 1.0);
    faceColor = aColor;
}
)";

const char* fragmentShaderSource = R"(
#version 330 core
in vec3 faceColor;
out vec4 FragColor;
uniform float uBrightness;
void main() {
    FragColor = vec4(faceColor * uBrightness, 1.0);
}
)";

struct Vertex {
    float position[3];
    float color[3];
};

struct RenderFace {
    std::vector<std::uint64_t> vertexIndices;
    glm::vec3 color;
};

struct VolumeFace {
    std::vector<std::uint64_t> vertexIndices;
    glm::vec3 color;
    std::size_t occurrenceCount = 0;
};

std::vector<std::vector<std::size_t>> volumeCellFaces(geology::CellType type) {
    using Face = std::vector<std::size_t>;
    switch (type) {
    case geology::CellType::Tetrahedron:
        return {Face{0, 2, 1}, Face{0, 1, 3}, Face{1, 2, 3}, Face{2, 0, 3}};
    case geology::CellType::Hexahedron:
        return {
            Face{0, 3, 2, 1}, Face{4, 5, 6, 7},
            Face{0, 1, 5, 4}, Face{1, 2, 6, 5},
            Face{2, 3, 7, 6}, Face{3, 0, 4, 7}
        };
    case geology::CellType::Wedge:
        return {
            Face{0, 2, 1}, Face{3, 4, 5}, Face{0, 1, 4, 3},
            Face{1, 2, 5, 4}, Face{2, 0, 3, 5}
        };
    case geology::CellType::Pyramid:
        return {
            Face{0, 3, 2, 1}, Face{0, 1, 4}, Face{1, 2, 4},
            Face{2, 3, 4}, Face{3, 0, 4}
        };
    default:
        return {};
    }
}

void appendRenderFace(
    std::vector<Vertex>& vertices,
    std::vector<GLuint>& indices,
    const RenderFace& face,
    const std::vector<geology::Vertex>& sourceVertices,
    const glm::dvec3& center,
    double boundingRadius) {
    if (face.vertexIndices.size() < 3) {
        return;
    }

    for (std::size_t triangle = 1; triangle + 1 < face.vertexIndices.size(); ++triangle) {
        const std::uint64_t triangleIndices[] = {
            face.vertexIndices[0],
            face.vertexIndices[triangle],
            face.vertexIndices[triangle + 1]
        };
        for (const std::uint64_t sourceIndex : triangleIndices) {
            const geology::Vertex& source = sourceVertices[static_cast<std::size_t>(sourceIndex)];
            const glm::dvec3 normalized = boundingRadius > 0.0
                ? (glm::dvec3(source.x, source.y, source.z) * 0.5 - center * 0.5) /
                    boundingRadius * 0.9
                : glm::dvec3(0.0);
            vertices.push_back({
                {static_cast<float>(normalized.x),
                 static_cast<float>(normalized.y),
                 static_cast<float>(normalized.z)},
                {face.color.r, face.color.g, face.color.b}
            });
            indices.push_back(static_cast<GLuint>(indices.size()));
        }
    }
}

GLuint compileShader(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);

    GLint compiled = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &compiled);
    if (compiled == GL_FALSE) {
        GLint logLength = 0;
        glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &logLength);
        std::vector<GLchar> log(logLength > 0 ? logLength : 1);
        glGetShaderInfoLog(shader, static_cast<GLsizei>(log.size()), nullptr, log.data());
        glDeleteShader(shader);
        throw std::runtime_error(std::string("Shader compilation failed:\n") + log.data());
    }

    return shader;
}

}

glm::vec3 Renderer::defaultRegionColor(std::size_t regionIndex) noexcept {
    static const glm::vec3 palette[] = {
        {0.95f, 0.39f, 0.31f},
        {0.30f, 0.70f, 0.47f},
        {0.31f, 0.55f, 0.91f},
        {0.93f, 0.72f, 0.31f},
        {0.69f, 0.43f, 0.83f},
        {0.25f, 0.75f, 0.78f},
        {0.90f, 0.48f, 0.68f},
        {0.66f, 0.72f, 0.33f}
    };
    return palette[regionIndex % (sizeof(palette) / sizeof(palette[0]))];
}

void Renderer::initialize() {
    const GLuint vertexShader = compileShader(GL_VERTEX_SHADER, vertexShaderSource);
    GLuint fragmentShader = 0;
    try {
        fragmentShader = compileShader(GL_FRAGMENT_SHADER, fragmentShaderSource);
    } catch (...) {
        glDeleteShader(vertexShader);
        throw;
    }

    shaderProgram_ = glCreateProgram();
    glAttachShader(shaderProgram_, vertexShader);
    glAttachShader(shaderProgram_, fragmentShader);
    glLinkProgram(shaderProgram_);
    glDeleteShader(vertexShader);
    glDeleteShader(fragmentShader);

    GLint linked = GL_FALSE;
    glGetProgramiv(shaderProgram_, GL_LINK_STATUS, &linked);
    if (linked == GL_FALSE) {
        GLint logLength = 0;
        glGetProgramiv(shaderProgram_, GL_INFO_LOG_LENGTH, &logLength);
        std::vector<GLchar> log(logLength > 0 ? logLength : 1);
        glGetProgramInfoLog(shaderProgram_, static_cast<GLsizei>(log.size()), nullptr, log.data());
        glDeleteProgram(shaderProgram_);
        shaderProgram_ = 0;
        throw std::runtime_error(std::string("Shader program link failed:\n") + log.data());
    }

    mvpLocation_ = glGetUniformLocation(shaderProgram_, "uMVP");
    brightnessLocation_ = glGetUniformLocation(shaderProgram_, "uBrightness");

    const Vertex vertices[] = {
        {{-0.5f, -0.5f,  0.5f}, {1.0f, 0.0f, 0.0f}},
        {{ 0.5f, -0.5f,  0.5f}, {1.0f, 0.0f, 0.0f}},
        {{ 0.5f,  0.5f,  0.5f}, {1.0f, 0.0f, 0.0f}},
        {{-0.5f,  0.5f,  0.5f}, {1.0f, 0.0f, 0.0f}},
        {{-0.5f, -0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
        {{ 0.5f, -0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
        {{ 0.5f,  0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
        {{-0.5f,  0.5f, -0.5f}, {0.0f, 1.0f, 0.0f}},
        {{-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, 1.0f}},
        {{-0.5f, -0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}},
        {{-0.5f,  0.5f,  0.5f}, {0.0f, 0.0f, 1.0f}},
        {{-0.5f,  0.5f, -0.5f}, {0.0f, 0.0f, 1.0f}},
        {{ 0.5f, -0.5f,  0.5f}, {1.0f, 1.0f, 0.0f}},
        {{ 0.5f, -0.5f, -0.5f}, {1.0f, 1.0f, 0.0f}},
        {{ 0.5f,  0.5f, -0.5f}, {1.0f, 1.0f, 0.0f}},
        {{ 0.5f,  0.5f,  0.5f}, {1.0f, 1.0f, 0.0f}},
        {{-0.5f,  0.5f,  0.5f}, {1.0f, 0.0f, 1.0f}},
        {{ 0.5f,  0.5f,  0.5f}, {1.0f, 0.0f, 1.0f}},
        {{ 0.5f,  0.5f, -0.5f}, {1.0f, 0.0f, 1.0f}},
        {{-0.5f,  0.5f, -0.5f}, {1.0f, 0.0f, 1.0f}},
        {{-0.5f, -0.5f, -0.5f}, {0.0f, 1.0f, 1.0f}},
        {{ 0.5f, -0.5f, -0.5f}, {0.0f, 1.0f, 1.0f}},
        {{ 0.5f, -0.5f,  0.5f}, {0.0f, 1.0f, 1.0f}},
        {{-0.5f, -0.5f,  0.5f}, {0.0f, 1.0f, 1.0f}}
    };

    const unsigned int indices[] = {
         0,  1,  2,  2,  3,  0,
         4,  6,  5,  6,  4,  7,
         8,  9, 10, 10, 11,  8,
        12, 13, 14, 14, 15, 12,
        16, 17, 18, 18, 19, 16,
        20, 21, 22, 22, 23, 20
    };

    glGenVertexArrays(1, &vertexArray_);
    glBindVertexArray(vertexArray_);

    glGenBuffers(1, &vertexBuffer_);
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glGenBuffers(1, &indexBuffer_);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);

    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(3 * sizeof(float)));
    glEnableVertexAttribArray(1);
    glBindVertexArray(0);

    indexCount_ = static_cast<GLsizei>(sizeof(indices) / sizeof(indices[0]));

    GLint maxSamples = 0;
    glGetIntegerv(GL_MAX_SAMPLES, &maxSamples);
    sampleCount_ = maxSamples >= 4 ? 4 : (maxSamples >= 2 ? 2 : 1);

    glGenFramebuffers(1, &framebuffer_);
    glGenTextures(1, &colorTexture_);
    if (sampleCount_ > 1) {
        glGenFramebuffers(1, &multisampleFramebuffer_);
        glGenRenderbuffers(1, &multisampleColorBuffer_);
    }
    glGenRenderbuffers(1, &depthBuffer_);
}

void Renderer::loadModel(
    const geology::GeologicalModel& model,
    const RegionColorOverrides& regionColorOverrides) {
    geology::validateModel(model);

    glm::dvec3 minimum(std::numeric_limits<double>::max());
    glm::dvec3 maximum(std::numeric_limits<double>::lowest());
    bool hasVertices = false;
    for (const geology::Mesh& mesh : model.meshes) {
        for (const geology::Vertex& vertex : mesh.vertices) {
            minimum = glm::min(minimum, glm::dvec3(vertex.x, vertex.y, vertex.z));
            maximum = glm::max(maximum, glm::dvec3(vertex.x, vertex.y, vertex.z));
            hasVertices = true;
        }
    }

    const glm::dvec3 center = hasVertices
        ? minimum * 0.5 + maximum * 0.5
        : glm::dvec3(0.0);
    const glm::dvec3 halfExtent = hasVertices
        ? maximum * 0.5 - minimum * 0.5
        : glm::dvec3(0.0);
    const double boundingRadius = std::hypot(halfExtent.x, halfExtent.y, halfExtent.z);
    std::vector<Vertex> vertices;
    std::vector<GLuint> indices;
    for (std::size_t meshIndex = 0; meshIndex < model.meshes.size(); ++meshIndex) {
        const geology::Mesh& mesh = model.meshes[meshIndex];
        std::vector<glm::vec3> cellColors(mesh.cells.size(), glm::vec3(0.68f, 0.76f, 0.84f));
        std::vector<bool> hasCellColor(mesh.cells.size(), false);
        std::vector<bool> hasCustomCellColor(mesh.cells.size(), false);
        for (std::size_t regionIndex = 0; regionIndex < mesh.regions.size(); ++regionIndex) {
            const auto customColor = regionColorOverrides.find({meshIndex, regionIndex});
            const bool isCustomColor = customColor != regionColorOverrides.end();
            const glm::vec3 color = isCustomColor
                ? customColor->second
                : defaultRegionColor(regionIndex);
            for (const std::uint64_t cellIndex : mesh.regions[regionIndex].cellIndices) {
                const std::size_t index = static_cast<std::size_t>(cellIndex);
                if (!hasCellColor[index] || (isCustomColor && !hasCustomCellColor[index])) {
                    cellColors[index] = color;
                    hasCellColor[index] = true;
                    hasCustomCellColor[index] = isCustomColor;
                }
            }
        }

        std::vector<RenderFace> surfaceFaces;
        std::map<std::vector<std::uint64_t>, VolumeFace> volumeFaces;
        for (std::size_t cellIndex = 0; cellIndex < mesh.cells.size(); ++cellIndex) {
            const geology::Cell& cell = mesh.cells[cellIndex];
            const glm::vec3 color = cellColors[cellIndex];
            if (cell.type == geology::CellType::Triangle ||
                cell.type == geology::CellType::Quadrilateral) {
                surfaceFaces.push_back({cell.vertexIndices, color});
                continue;
            }

            for (const std::vector<std::size_t>& localFace : volumeCellFaces(cell.type)) {
                std::vector<std::uint64_t> faceIndices;
                faceIndices.reserve(localFace.size());
                for (const std::size_t localIndex : localFace) {
                    faceIndices.push_back(cell.vertexIndices[localIndex]);
                }
                std::vector<std::uint64_t> key = faceIndices;
                std::sort(key.begin(), key.end());
                auto& boundaryFace = volumeFaces[key];
                if (boundaryFace.occurrenceCount == 0) {
                    boundaryFace.vertexIndices = std::move(faceIndices);
                    boundaryFace.color = color;
                }
                ++boundaryFace.occurrenceCount;
            }
        }

        for (const RenderFace& face : surfaceFaces) {
            appendRenderFace(vertices, indices, face, mesh.vertices, center, boundingRadius);
        }
        for (const auto& entry : volumeFaces) {
            if (entry.second.occurrenceCount == 1) {
                appendRenderFace(
                    vertices,
                    indices,
                    {entry.second.vertexIndices, entry.second.color},
                    mesh.vertices,
                    center,
                    boundingRadius
                );
            }
        }
    }

    const std::size_t maxBufferSize =
        static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max());
    if (indices.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) ||
        vertices.size() > static_cast<std::size_t>(std::numeric_limits<GLuint>::max()) ||
        vertices.size() > maxBufferSize / sizeof(Vertex) ||
        indices.size() > maxBufferSize / sizeof(GLuint)) {
        throw std::length_error("The model is too large to upload to the renderer.");
    }

    glBindVertexArray(vertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer_);
    glBufferData(
        GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(vertices.size() * sizeof(Vertex)),
        vertices.empty() ? nullptr : vertices.data(),
        GL_DYNAMIC_DRAW
    );
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer_);
    glBufferData(
        GL_ELEMENT_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(indices.size() * sizeof(GLuint)),
        indices.empty() ? nullptr : indices.data(),
        GL_DYNAMIC_DRAW
    );
    glBindVertexArray(0);
    indexCount_ = static_cast<GLsizei>(indices.size());
}

void Renderer::render(const glm::mat4& view, int width, int height, float time) {
    resizeFramebuffer(width, height);

    const GLuint renderTarget = sampleCount_ > 1 ? multisampleFramebuffer_ : framebuffer_;
    glBindFramebuffer(GL_FRAMEBUFFER, renderTarget);
    glViewport(0, 0, width, height);
    glEnable(GL_MULTISAMPLE);
    glEnable(GL_DEPTH_TEST);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glClearColor(0.12f, 0.13f, 0.16f, 1.0f);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const glm::mat4 model(1.0f);
    const glm::mat4 projection = glm::perspective(
        glm::radians(45.0f),
        static_cast<float>(width) / static_cast<float>(height),
        0.1f,
        100.0f
    );
    const glm::mat4 mvp = projection * view * model;

    glUseProgram(shaderProgram_);
    glUniformMatrix4fv(mvpLocation_, 1, GL_FALSE, &mvp[0][0]);
    glUniform1f(brightnessLocation_, 0.85f + 0.15f * std::sin(time));
    glBindVertexArray(vertexArray_);
    if (indexCount_ > 0) {
        glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);
    }
    glBindVertexArray(0);

    if (sampleCount_ > 1) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER, multisampleFramebuffer_);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER, framebuffer_);
        glBlitFramebuffer(
            0, 0, width, height,
            0, 0, width, height,
            GL_COLOR_BUFFER_BIT,
            GL_NEAREST
        );
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::resizeFramebuffer(int width, int height) {
    if (width == framebufferWidth_ && height == framebufferHeight_) {
        return;
    }

    glBindTexture(GL_TEXTURE_2D, colorTexture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colorTexture_, 0);

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        throw std::runtime_error("Unable to create the 3D viewport resolve framebuffer.");
    }

    if (sampleCount_ > 1) {
        glBindFramebuffer(GL_FRAMEBUFFER, multisampleFramebuffer_);

        glBindRenderbuffer(GL_RENDERBUFFER, multisampleColorBuffer_);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, sampleCount_, GL_RGBA8, width, height);
        glFramebufferRenderbuffer(
            GL_FRAMEBUFFER,
            GL_COLOR_ATTACHMENT0,
            GL_RENDERBUFFER,
            multisampleColorBuffer_
        );

        glBindRenderbuffer(GL_RENDERBUFFER, depthBuffer_);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, sampleCount_, GL_DEPTH_COMPONENT24, width, height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthBuffer_);

        if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            throw std::runtime_error("Unable to create the multisample 3D viewport framebuffer.");
        }
    } else {
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
        glBindRenderbuffer(GL_RENDERBUFFER, depthBuffer_);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, width, height);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depthBuffer_);
    }

    framebufferWidth_ = width;
    framebufferHeight_ = height;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

void Renderer::shutdown() noexcept {
    if (depthBuffer_ != 0) {
        glDeleteRenderbuffers(1, &depthBuffer_);
        depthBuffer_ = 0;
    }
    if (multisampleColorBuffer_ != 0) {
        glDeleteRenderbuffers(1, &multisampleColorBuffer_);
        multisampleColorBuffer_ = 0;
    }
    if (multisampleFramebuffer_ != 0) {
        glDeleteFramebuffers(1, &multisampleFramebuffer_);
        multisampleFramebuffer_ = 0;
    }
    if (colorTexture_ != 0) {
        glDeleteTextures(1, &colorTexture_);
        colorTexture_ = 0;
    }
    if (framebuffer_ != 0) {
        glDeleteFramebuffers(1, &framebuffer_);
        framebuffer_ = 0;
    }
    if (indexBuffer_ != 0) {
        glDeleteBuffers(1, &indexBuffer_);
        indexBuffer_ = 0;
    }
    if (vertexBuffer_ != 0) {
        glDeleteBuffers(1, &vertexBuffer_);
        vertexBuffer_ = 0;
    }
    if (vertexArray_ != 0) {
        glDeleteVertexArrays(1, &vertexArray_);
        vertexArray_ = 0;
    }
    if (shaderProgram_ != 0) {
        glDeleteProgram(shaderProgram_);
        shaderProgram_ = 0;
    }
}

GLuint Renderer::colorTexture() const noexcept {
    return colorTexture_;
}

}
