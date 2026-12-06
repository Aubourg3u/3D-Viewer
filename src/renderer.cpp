#include "viewer/renderer.hpp"

#include "viewer/geology/model.hpp"
#include "viewer/rendering/cell_edges.hpp"
#include "viewer/rendering/crease_edges.hpp"
#include "viewer/rendering/mesh_normals.hpp"
#include "viewer/rendering/region_palette.hpp"
#include "viewer/rendering/volume_cell_faces.hpp"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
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
layout (location = 2) in vec3 aNormal;
layout (location = 3) in float aOpacity;
uniform mat4 uMVP;
uniform mat3 uNormalMatrix;
uniform mat4 uModelView;
uniform bool uOutlinePass;
uniform float uOutlineExpansion;
out vec3 faceColor;
out vec3 viewNormal;
out float viewDepth;
out float faceOpacity;
void main() {
    vec4 position = vec4(aPos, 1.0);
    if (uOutlinePass && dot(aNormal, aNormal) > 0.000001) {
        position.xyz += normalize(aNormal) * uOutlineExpansion;
    }
    gl_Position = uMVP * position;
    viewDepth = max(0.0, -(uModelView * position).z);
    faceColor = aColor;
    viewNormal = normalize(uNormalMatrix * aNormal);
    faceOpacity = aOpacity;
}
)";

const char* fragmentShaderSource = R"(
#version 330 core
in vec3 faceColor;
in vec3 viewNormal;
in float viewDepth;
in float faceOpacity;
out vec4 FragColor;
uniform float uBrightness;
uniform vec3 uLightDirectionView;
uniform vec3 uWorldUpView;
uniform vec2 uViewportSize;
uniform bool uLightingEnabled;
uniform bool uFogEnabled;
uniform bool uOutlinePass;
uniform vec3 uOutlineColor;
uniform bool uOpaqueDepthPass;
void main() {
    if (uOpaqueDepthPass && faceOpacity < 0.999) {
        discard;
    }
    if (uOutlinePass) {
        FragColor = vec4(uOutlineColor, 1.0);
        return;
    }

    vec3 color = faceColor;
    if (uLightingEnabled) {
        vec3 normal = normalize(viewNormal);
        vec3 lightDirection = normalize(uLightDirectionView);
        vec3 viewDirection = vec3(0.0, 0.0, 1.0);
        vec3 halfwayDirection = normalize(lightDirection + viewDirection);

        float hemisphere = clamp(dot(normal, normalize(uWorldUpView)) * 0.5 + 0.5, 0.0, 1.0);
        vec3 ambient = mix(vec3(0.14, 0.12, 0.10), vec3(0.38, 0.43, 0.52), hemisphere);
        float diffuse = max(dot(normal, lightDirection), 0.0);
        float specular = pow(max(dot(normal, halfwayDirection), 0.0), 48.0) * 0.18;

        vec3 albedo = faceColor * uBrightness;
        color = albedo * (ambient + vec3(0.72) * diffuse) + vec3(0.9) * specular;
    }

    if (uFogEnabled) {
        float fog = smoothstep(8.0, 55.0, viewDepth);
        float verticalPosition = clamp(gl_FragCoord.y / uViewportSize.y, 0.0, 1.0);
        vec3 fogColor = mix(vec3(0.045, 0.055, 0.075), vec3(0.145, 0.17, 0.21), verticalPosition);
        color = mix(color, fogColor, fog);
    }
    FragColor = vec4(color, faceOpacity);
}
)";

struct Vertex {
    float position[3];
    float color[3];
    float normal[3];
    float opacity = 1.0f;
};

constexpr double creaseAngleDegrees = 55.0;

void configureVertexAttributes() {
    glVertexAttribPointer(
        0,
        3,
        GL_FLOAT,
        GL_FALSE,
        sizeof(Vertex),
        reinterpret_cast<void*>(offsetof(Vertex, position))
    );
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(
        1,
        3,
        GL_FLOAT,
        GL_FALSE,
        sizeof(Vertex),
        reinterpret_cast<void*>(offsetof(Vertex, color))
    );
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(
        2,
        3,
        GL_FLOAT,
        GL_FALSE,
        sizeof(Vertex),
        reinterpret_cast<void*>(offsetof(Vertex, normal))
    );
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(
        3,
        1,
        GL_FLOAT,
        GL_FALSE,
        sizeof(Vertex),
        reinterpret_cast<void*>(offsetof(Vertex, opacity))
    );
    glEnableVertexAttribArray(3);
}

struct RenderFace {
    std::vector<std::uint64_t> vertexIndices;
    glm::vec3 color;
    float opacity = 1.0f;
};

struct VolumeFace {
    std::vector<std::uint64_t> vertexIndices;
    glm::vec3 color;
    float opacity = 1.0f;
    std::size_t occurrenceCount = 0;
};

void appendCreaseEdgeVertices(
    std::vector<Vertex>& edgeVertices,
    const std::vector<std::pair<std::uint64_t, std::uint64_t>>& creaseEdges,
    const std::vector<geology::Vertex>& sourceVertices,
    const std::vector<glm::vec3>& sourceNormals,
    const glm::dvec3& center,
    double boundingRadius) {
    constexpr float edgeOffset = 0.001f;
    const glm::vec3 edgeColor(0.12f, 0.13f, 0.15f);
    for (const auto& edge : creaseEdges) {
        glm::vec3 offsetNormal =
            sourceNormals[static_cast<std::size_t>(edge.first)] +
            sourceNormals[static_cast<std::size_t>(edge.second)];
        if (glm::length(offsetNormal) <= 1e-5f) {
            offsetNormal = sourceNormals[static_cast<std::size_t>(edge.first)];
        }
        if (glm::length(offsetNormal) > 1e-5f) {
            offsetNormal = glm::normalize(offsetNormal);
        }

        for (const std::uint64_t sourceIndex : {edge.first, edge.second}) {
            const geology::Vertex& source = sourceVertices[static_cast<std::size_t>(sourceIndex)];
            const glm::dvec3 normalized = boundingRadius > 0.0
                ? (glm::dvec3(source.x, source.y, source.z) * 0.5 - center * 0.5) /
                    boundingRadius * 0.9
                : glm::dvec3(0.0);
            const glm::vec3 position = glm::vec3(normalized) + offsetNormal * edgeOffset;
            edgeVertices.push_back({
                {position.x, position.y, position.z},
                {edgeColor.r, edgeColor.g, edgeColor.b},
                {offsetNormal.x, offsetNormal.y, offsetNormal.z}
            });
        }
    }
}

void appendCellEdgeVertices(
    std::vector<Vertex>& cellEdgeVertices,
    const std::vector<std::pair<std::uint64_t, std::uint64_t>>& cellEdges,
    const std::vector<geology::Vertex>& sourceVertices,
    const glm::dvec3& center,
    double boundingRadius) {
    const glm::vec3 edgeColor(0.20f, 0.23f, 0.27f);
    constexpr float edgeOpacity = 0.22f;
    for (const auto& edge : cellEdges) {
        for (const std::uint64_t sourceIndex : {edge.first, edge.second}) {
            const geology::Vertex& source = sourceVertices[static_cast<std::size_t>(sourceIndex)];
            const glm::dvec3 normalized = boundingRadius > 0.0
                ? (glm::dvec3(source.x, source.y, source.z) * 0.5 - center * 0.5) /
                    boundingRadius * 0.9
                : glm::dvec3(0.0);
            cellEdgeVertices.push_back({
                {static_cast<float>(normalized.x),
                 static_cast<float>(normalized.y),
                 static_cast<float>(normalized.z)},
                {edgeColor.r, edgeColor.g, edgeColor.b},
                {0.0f, 0.0f, 1.0f},
                edgeOpacity
            });
        }
    }
}

void appendFaceTriangles(
    std::vector<std::array<std::uint64_t, 3>>& triangles,
    const RenderFace& face) {
    for (std::size_t triangle = 1; triangle + 1 < face.vertexIndices.size(); ++triangle) {
        triangles.push_back({
            face.vertexIndices[0],
            face.vertexIndices[triangle],
            face.vertexIndices[triangle + 1]
        });
    }
}

void appendRenderFace(
    std::vector<Vertex>& vertices,
    std::vector<GLuint>& indices,
    const RenderFace& face,
    const std::vector<geology::Vertex>& sourceVertices,
    const std::vector<glm::vec3>& sourceNormals,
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
            const glm::vec3& normal = sourceNormals[static_cast<std::size_t>(sourceIndex)];
            vertices.push_back({
                {static_cast<float>(normalized.x),
                 static_cast<float>(normalized.y),
                 static_cast<float>(normalized.z)},
                {face.color.r, face.color.g, face.color.b},
                {normal.x, normal.y, normal.z},
                face.opacity
            });
            indices.push_back(static_cast<GLuint>(vertices.size() - 1));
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
    normalMatrixLocation_ = glGetUniformLocation(shaderProgram_, "uNormalMatrix");
    lightDirectionLocation_ = glGetUniformLocation(shaderProgram_, "uLightDirectionView");
    worldUpLocation_ = glGetUniformLocation(shaderProgram_, "uWorldUpView");
    modelViewLocation_ = glGetUniformLocation(shaderProgram_, "uModelView");
    viewportSizeLocation_ = glGetUniformLocation(shaderProgram_, "uViewportSize");
    lightingEnabledLocation_ = glGetUniformLocation(shaderProgram_, "uLightingEnabled");
    fogEnabledLocation_ = glGetUniformLocation(shaderProgram_, "uFogEnabled");
    outlinePassLocation_ = glGetUniformLocation(shaderProgram_, "uOutlinePass");
    outlineExpansionLocation_ = glGetUniformLocation(shaderProgram_, "uOutlineExpansion");
    outlineColorLocation_ = glGetUniformLocation(shaderProgram_, "uOutlineColor");
    opaqueDepthPassLocation_ = glGetUniformLocation(shaderProgram_, "uOpaqueDepthPass");

    Vertex vertices[] = {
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

    std::vector<glm::dvec3> cubePositions;
    cubePositions.reserve(sizeof(vertices) / sizeof(vertices[0]));
    for (const Vertex& vertex : vertices) {
        cubePositions.emplace_back(vertex.position[0], vertex.position[1], vertex.position[2]);
    }
    std::vector<std::array<std::uint64_t, 3>> cubeTriangles;
    cubeTriangles.reserve(sizeof(indices) / (3 * sizeof(indices[0])));
    for (std::size_t index = 0; index < sizeof(indices) / sizeof(indices[0]); index += 3) {
        cubeTriangles.push_back({indices[index], indices[index + 1], indices[index + 2]});
    }
    const std::vector<glm::vec3> cubeNormals =
        rendering::calculateSmoothVertexNormals(cubePositions, cubeTriangles);
    for (std::size_t index = 0; index < cubeNormals.size(); ++index) {
        vertices[index].normal[0] = cubeNormals[index].x;
        vertices[index].normal[1] = cubeNormals[index].y;
        vertices[index].normal[2] = cubeNormals[index].z;
    }

    glGenVertexArrays(1, &vertexArray_);
    glBindVertexArray(vertexArray_);

    glGenBuffers(1, &vertexBuffer_);
    glBindBuffer(GL_ARRAY_BUFFER, vertexBuffer_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(vertices), vertices, GL_STATIC_DRAW);

    glGenBuffers(1, &indexBuffer_);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(indices), indices, GL_STATIC_DRAW);

    configureVertexAttributes();
    glBindVertexArray(0);

    indexCount_ = static_cast<GLsizei>(sizeof(indices) / sizeof(indices[0]));
    opaqueIndexCount_ = indexCount_;

    const glm::vec3 backgroundBottom(0.045f, 0.055f, 0.075f);
    const glm::vec3 backgroundTop(0.145f, 0.17f, 0.21f);
    const glm::vec3 backgroundBeyondTop = backgroundBottom + 2.0f * (backgroundTop - backgroundBottom);
    const Vertex backgroundVertices[] = {
        {{-1.0f, -1.0f, 0.0f},
            {backgroundBottom.r, backgroundBottom.g, backgroundBottom.b},
            {0.0f, 0.0f, 1.0f}},
        {{ 3.0f, -1.0f, 0.0f},
            {backgroundBottom.r, backgroundBottom.g, backgroundBottom.b},
            {0.0f, 0.0f, 1.0f}},
        {{-1.0f,  3.0f, 0.0f},
            {backgroundBeyondTop.r, backgroundBeyondTop.g, backgroundBeyondTop.b},
            {0.0f, 0.0f, 1.0f}}
    };
    glGenVertexArrays(1, &backgroundVertexArray_);
    glBindVertexArray(backgroundVertexArray_);
    glGenBuffers(1, &backgroundVertexBuffer_);
    glBindBuffer(GL_ARRAY_BUFFER, backgroundVertexBuffer_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(backgroundVertices), backgroundVertices, GL_STATIC_DRAW);
    configureVertexAttributes();
    glBindVertexArray(0);

    std::vector<Vertex> gridVertices;
    constexpr int gridSteps = 100;
    constexpr float gridSpacing = 0.5f;
    constexpr float gridExtent = gridSteps * gridSpacing;
    constexpr float gridHeight = -1.02f;
    gridVertices.reserve(static_cast<std::size_t>((gridSteps * 2 + 1) * 4));
    for (int step = -gridSteps; step <= gridSteps; ++step) {
        const float offset = static_cast<float>(step) * gridSpacing;
        const glm::vec3 color = step % 4 == 0
            ? glm::vec3(0.24f, 0.27f, 0.31f)
            : glm::vec3(0.13f, 0.15f, 0.18f);
        const Vertex lineVertices[] = {
            {{-gridExtent, gridHeight, offset}, {color.r, color.g, color.b}, {0.0f, 0.0f, 1.0f}},
            {{ gridExtent, gridHeight, offset}, {color.r, color.g, color.b}, {0.0f, 0.0f, 1.0f}},
            {{offset, gridHeight, -gridExtent}, {color.r, color.g, color.b}, {0.0f, 0.0f, 1.0f}},
            {{offset, gridHeight,  gridExtent}, {color.r, color.g, color.b}, {0.0f, 0.0f, 1.0f}}
        };
        gridVertices.insert(gridVertices.end(), std::begin(lineVertices), std::end(lineVertices));
    }
    gridVertexCount_ = static_cast<GLsizei>(gridVertices.size());
    glGenVertexArrays(1, &gridVertexArray_);
    glBindVertexArray(gridVertexArray_);
    glGenBuffers(1, &gridVertexBuffer_);
    glBindBuffer(GL_ARRAY_BUFFER, gridVertexBuffer_);
    glBufferData(
        GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(gridVertices.size() * sizeof(Vertex)),
        gridVertices.data(),
        GL_STATIC_DRAW
    );
    configureVertexAttributes();
    glBindVertexArray(0);

    const Vertex gizmoVertices[] = {
        {{0.0f, 0.0f, 0.0f}, {0.82f, 0.48f, 0.36f}, {0.0f, 0.0f, 1.0f}},
        {{0.9f, 0.0f, 0.0f}, {0.82f, 0.48f, 0.36f}, {0.0f, 0.0f, 1.0f}},
        {{0.0f, 0.0f, 0.0f}, {0.56f, 0.70f, 0.47f}, {0.0f, 0.0f, 1.0f}},
        {{0.0f, 0.9f, 0.0f}, {0.56f, 0.70f, 0.47f}, {0.0f, 0.0f, 1.0f}},
        {{0.0f, 0.0f, 0.0f}, {0.43f, 0.61f, 0.74f}, {0.0f, 0.0f, 1.0f}},
        {{0.0f, 0.0f, 0.9f}, {0.43f, 0.61f, 0.74f}, {0.0f, 0.0f, 1.0f}}
    };
    glGenVertexArrays(1, &gizmoVertexArray_);
    glBindVertexArray(gizmoVertexArray_);
    glGenBuffers(1, &gizmoVertexBuffer_);
    glBindBuffer(GL_ARRAY_BUFFER, gizmoVertexBuffer_);
    glBufferData(GL_ARRAY_BUFFER, sizeof(gizmoVertices), gizmoVertices, GL_STATIC_DRAW);
    configureVertexAttributes();
    glBindVertexArray(0);

    glGenVertexArrays(1, &edgeVertexArray_);
    glBindVertexArray(edgeVertexArray_);
    glGenBuffers(1, &edgeVertexBuffer_);
    glBindBuffer(GL_ARRAY_BUFFER, edgeVertexBuffer_);
    const glm::vec3 cubeCorners[] = {
        {-0.5f, -0.5f, -0.5f}, {0.5f, -0.5f, -0.5f},
        {0.5f, 0.5f, -0.5f}, {-0.5f, 0.5f, -0.5f},
        {-0.5f, -0.5f, 0.5f}, {0.5f, -0.5f, 0.5f},
        {0.5f, 0.5f, 0.5f}, {-0.5f, 0.5f, 0.5f}
    };
    const unsigned int cubeEdges[][2] = {
        {0, 1}, {1, 2}, {2, 3}, {3, 0},
        {4, 5}, {5, 6}, {6, 7}, {7, 4},
        {0, 4}, {1, 5}, {2, 6}, {3, 7}
    };
    Vertex initialEdgeVertices[24];
    for (std::size_t edge = 0; edge < 12; ++edge) {
        for (std::size_t endpoint = 0; endpoint < 2; ++endpoint) {
            const glm::vec3 position = cubeCorners[cubeEdges[edge][endpoint]];
            const glm::vec3 normal = glm::normalize(position);
            initialEdgeVertices[edge * 2 + endpoint] = {
                {position.x, position.y, position.z},
                {0.075f, 0.085f, 0.10f},
                {normal.x, normal.y, normal.z}
            };
        }
    }
    glBufferData(GL_ARRAY_BUFFER, sizeof(initialEdgeVertices), initialEdgeVertices, GL_STATIC_DRAW);
    configureVertexAttributes();
    glBindVertexArray(0);
    edgeVertexCount_ = 24;

    glGenVertexArrays(1, &cellEdgeVertexArray_);
    glBindVertexArray(cellEdgeVertexArray_);
    glGenBuffers(1, &cellEdgeVertexBuffer_);
    glBindBuffer(GL_ARRAY_BUFFER, cellEdgeVertexBuffer_);
    configureVertexAttributes();
    glBindVertexArray(0);

    glGenBuffers(1, &transparentIndexBuffer_);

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
    const RegionColorOverrides& regionColorOverrides,
    const RegionVisibilityOverrides& regionVisibilityOverrides,
    const RegionOpacityOverrides& regionOpacityOverrides) {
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
    std::vector<GLuint> opaqueIndices;
    std::vector<GLuint> transparentIndices;
    std::vector<Vertex> edgeVertices;
    std::vector<Vertex> cellEdgeVertices;
    hasTransparentFaces_ = false;
    transparentTriangles_.clear();
    for (std::size_t meshIndex = 0; meshIndex < model.meshes.size(); ++meshIndex) {
        const geology::Mesh& mesh = model.meshes[meshIndex];
        std::vector<glm::vec3> cellColors(mesh.cells.size(), glm::vec3(0.68f, 0.76f, 0.84f));
        std::vector<bool> hasCellColor(mesh.cells.size(), false);
        std::vector<bool> hasCustomCellColor(mesh.cells.size(), false);
        std::vector<bool> cellHasRegion(mesh.cells.size(), false);
        std::vector<bool> cellVisible(mesh.cells.size(), false);
        std::vector<float> cellOpacity(mesh.cells.size(), 1.0f);
        for (std::size_t regionIndex = 0; regionIndex < mesh.regions.size(); ++regionIndex) {
            const RegionColorKey regionKey(meshIndex, regionIndex);
            const auto customColor = regionColorOverrides.find(regionKey);
            const auto visibility = regionVisibilityOverrides.find(regionKey);
            const auto opacityOverride = regionOpacityOverrides.find(regionKey);
            const bool isCustomColor = customColor != regionColorOverrides.end();
            const bool regionIsVisible =
                visibility == regionVisibilityOverrides.end() || visibility->second;
            const float opacity = opacityOverride == regionOpacityOverrides.end()
                ? 1.0f
                : opacityOverride->second;
            if (!std::isfinite(opacity) || opacity < 0.0f || opacity > 1.0f) {
                throw std::invalid_argument("Region opacity must be between 0 and 1.");
            }
            const glm::vec3 color = isCustomColor
                ? customColor->second
                : rendering::defaultRegionColor(mesh, regionIndex);
            for (const std::uint64_t cellIndex : mesh.regions[regionIndex].cellIndices) {
                const std::size_t index = static_cast<std::size_t>(cellIndex);
                cellHasRegion[index] = true;
                if (!regionIsVisible) {
                    continue;
                }
                cellVisible[index] = true;
                if (!hasCellColor[index] || (isCustomColor && !hasCustomCellColor[index])) {
                    cellColors[index] = color;
                    hasCellColor[index] = true;
                    hasCustomCellColor[index] = isCustomColor;
                    cellOpacity[index] = opacity;
                }
            }
        }
        for (std::size_t cellIndex = 0; cellIndex < mesh.cells.size(); ++cellIndex) {
            if (!cellHasRegion[cellIndex]) {
                cellVisible[cellIndex] = true;
            }
        }
        std::vector<bool> visibleCellMask(mesh.cells.size(), false);
        for (std::size_t cellIndex = 0; cellIndex < mesh.cells.size(); ++cellIndex) {
            visibleCellMask[cellIndex] =
                cellVisible[cellIndex] && cellOpacity[cellIndex] > 0.0f;
        }
        appendCellEdgeVertices(
            cellEdgeVertices,
            rendering::allCellEdges(mesh.cells, visibleCellMask),
            mesh.vertices,
            center,
            boundingRadius
        );

        std::vector<RenderFace> surfaceFaces;
        std::map<std::vector<std::uint64_t>, VolumeFace> volumeFaces;
        for (std::size_t cellIndex = 0; cellIndex < mesh.cells.size(); ++cellIndex) {
            if (!cellVisible[cellIndex] || cellOpacity[cellIndex] <= 0.0f) {
                continue;
            }
            const geology::Cell& cell = mesh.cells[cellIndex];
            const glm::vec3 color = cellColors[cellIndex];
            if (cell.type == geology::CellType::Triangle ||
                cell.type == geology::CellType::Quadrilateral) {
                surfaceFaces.push_back({cell.vertexIndices, color, cellOpacity[cellIndex]});
                continue;
            }

            for (const std::vector<std::size_t>& localFace : rendering::volumeCellFaces(cell.type)) {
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
                    boundaryFace.opacity = cellOpacity[cellIndex];
                }
                ++boundaryFace.occurrenceCount;
            }
        }

        std::vector<RenderFace> boundaryFaces;
        for (const auto& entry : volumeFaces) {
            if (entry.second.occurrenceCount == 1) {
                boundaryFaces.push_back({
                    entry.second.vertexIndices,
                    entry.second.color,
                    entry.second.opacity
                });
            }
        }

        std::vector<std::array<std::uint64_t, 3>> meshTriangles;
        for (const RenderFace& face : surfaceFaces) {
            appendFaceTriangles(meshTriangles, face);
        }
        for (const RenderFace& face : boundaryFaces) {
            appendFaceTriangles(meshTriangles, face);
        }
        std::vector<glm::dvec3> meshPositions;
        meshPositions.reserve(mesh.vertices.size());
        for (const geology::Vertex& vertex : mesh.vertices) {
            meshPositions.emplace_back(vertex.x, vertex.y, vertex.z);
        }
        const std::vector<glm::vec3> meshNormals =
            rendering::calculateSmoothVertexNormals(meshPositions, meshTriangles);
        std::vector<std::vector<std::uint64_t>> renderedFaces;
        renderedFaces.reserve(surfaceFaces.size() + boundaryFaces.size());
        for (const RenderFace& face : surfaceFaces) {
            renderedFaces.push_back(face.vertexIndices);
        }
        for (const RenderFace& face : boundaryFaces) {
            renderedFaces.push_back(face.vertexIndices);
        }
        const auto creaseEdges =
            rendering::findCreaseEdges(meshPositions, renderedFaces, creaseAngleDegrees);
        appendCreaseEdgeVertices(
            edgeVertices,
            creaseEdges,
            mesh.vertices,
            meshNormals,
            center,
            boundingRadius
        );

        for (const RenderFace& face : surfaceFaces) {
            std::vector<GLuint>& targetIndices =
                face.opacity < 0.999f ? transparentIndices : opaqueIndices;
            appendRenderFace(
                vertices,
                targetIndices,
                face,
                mesh.vertices,
                meshNormals,
                center,
                boundingRadius
            );
        }
        for (const RenderFace& face : boundaryFaces) {
            std::vector<GLuint>& targetIndices =
                face.opacity < 0.999f ? transparentIndices : opaqueIndices;
            appendRenderFace(
                vertices,
                targetIndices,
                face,
                mesh.vertices,
                meshNormals,
                center,
                boundingRadius
            );
        }
    }

    const std::size_t totalIndexCount = opaqueIndices.size() + transparentIndices.size();
    const std::size_t maxBufferSize =
        static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max());
    if (totalIndexCount > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) ||
        vertices.size() > static_cast<std::size_t>(std::numeric_limits<GLuint>::max()) ||
        vertices.size() > maxBufferSize / sizeof(Vertex) ||
        totalIndexCount > maxBufferSize / sizeof(GLuint) ||
        edgeVertices.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) ||
        edgeVertices.size() > maxBufferSize / sizeof(Vertex) ||
        cellEdgeVertices.size() > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) ||
        cellEdgeVertices.size() > maxBufferSize / sizeof(Vertex)) {
        throw std::length_error("The model is too large to upload to the renderer.");
    }

    opaqueIndexCount_ = static_cast<GLsizei>(opaqueIndices.size());
    hasTransparentFaces_ = !transparentIndices.empty();
    transparentTriangles_.reserve(transparentIndices.size() / 3);
    for (std::size_t index = 0; index + 2 < transparentIndices.size(); index += 3) {
        const std::array<GLuint, 3> triangle = {
            transparentIndices[index],
            transparentIndices[index + 1],
            transparentIndices[index + 2]
        };
        const Vertex& first = vertices[triangle[0]];
        const Vertex& second = vertices[triangle[1]];
        const Vertex& third = vertices[triangle[2]];
        const glm::vec3 center(
            (first.position[0] + second.position[0] + third.position[0]) / 3.0f,
            (first.position[1] + second.position[1] + third.position[1]) / 3.0f,
            (first.position[2] + second.position[2] + third.position[2]) / 3.0f
        );
        transparentTriangles_.push_back({center, triangle});
    }

    std::vector<GLuint> indices;
    indices.reserve(totalIndexCount);
    indices.insert(indices.end(), opaqueIndices.begin(), opaqueIndices.end());
    indices.insert(indices.end(), transparentIndices.begin(), transparentIndices.end());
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

    glBindVertexArray(edgeVertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, edgeVertexBuffer_);
    glBufferData(
        GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(edgeVertices.size() * sizeof(Vertex)),
        edgeVertices.empty() ? nullptr : edgeVertices.data(),
        GL_STATIC_DRAW
    );
    glBindVertexArray(0);
    edgeVertexCount_ = static_cast<GLsizei>(edgeVertices.size());

    glBindVertexArray(cellEdgeVertexArray_);
    glBindBuffer(GL_ARRAY_BUFFER, cellEdgeVertexBuffer_);
    glBufferData(
        GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(cellEdgeVertices.size() * sizeof(Vertex)),
        cellEdgeVertices.empty() ? nullptr : cellEdgeVertices.data(),
        GL_STATIC_DRAW
    );
    glBindVertexArray(0);
    cellEdgeVertexCount_ = static_cast<GLsizei>(cellEdgeVertices.size());
}

void Renderer::render(
    const glm::mat4& view,
    int width,
    int height,
    float time,
    bool showCreaseEdges,
    bool showObjectOutline,
    bool showAllCellEdges) {
    resizeFramebuffer(width, height);

    const GLuint renderTarget = sampleCount_ > 1 ? multisampleFramebuffer_ : framebuffer_;
    glBindFramebuffer(GL_FRAMEBUFFER, renderTarget);
    glViewport(0, 0, width, height);
    glEnable(GL_MULTISAMPLE);
    glDisable(GL_BLEND);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glDepthMask(GL_TRUE);
    glClearColor(0.045f, 0.055f, 0.075f, 1.0f);
    glClearDepth(1.0);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glDepthMask(GL_FALSE);

    const glm::mat4 model(1.0f);
    const glm::mat4 projection = glm::perspective(
        glm::radians(45.0f),
        static_cast<float>(width) / static_cast<float>(height),
        0.01f,
        100.0f
    );
    const glm::mat4 mvp = projection * view * model;
    const glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(view * model)));
    const glm::mat4 modelView = view * model;
    const glm::vec3 lightDirectionView(0.0f, 0.0f, 1.0f);
    const glm::vec3 worldUpView =
        glm::normalize(glm::mat3(view) * glm::vec3(0.0f, 1.0f, 0.0f));

    glUseProgram(shaderProgram_);
    const glm::mat4 identity(1.0f);
    const glm::mat3 identityNormal(1.0f);
    glUniform1i(outlinePassLocation_, GL_FALSE);
    glUniform1f(outlineExpansionLocation_, 0.0f);
    glUniformMatrix4fv(mvpLocation_, 1, GL_FALSE, &identity[0][0]);
    glUniformMatrix4fv(modelViewLocation_, 1, GL_FALSE, &identity[0][0]);
    glUniformMatrix3fv(normalMatrixLocation_, 1, GL_FALSE, &identityNormal[0][0]);
    glUniform2f(viewportSizeLocation_, static_cast<float>(width), static_cast<float>(height));
    glUniform1f(brightnessLocation_, 1.0f);
    glUniform1i(lightingEnabledLocation_, GL_FALSE);
    glUniform1i(fogEnabledLocation_, GL_FALSE);
    glUniform3f(outlineColorLocation_, 0.035f, 0.045f, 0.055f);
    glBindVertexArray(backgroundVertexArray_);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glViewport(0, 0, width, height);
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LESS);
    glDepthMask(GL_TRUE);
    glUniformMatrix4fv(mvpLocation_, 1, GL_FALSE, &mvp[0][0]);
    glUniformMatrix4fv(modelViewLocation_, 1, GL_FALSE, &modelView[0][0]);
    glUniformMatrix3fv(normalMatrixLocation_, 1, GL_FALSE, &normalMatrix[0][0]);
    glUniform1i(fogEnabledLocation_, GL_TRUE);
    glBindVertexArray(gridVertexArray_);
    glDrawArrays(GL_LINES, 0, gridVertexCount_);

    glDepthMask(GL_TRUE);
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    glFrontFace(GL_CCW);
    glUniform1f(brightnessLocation_, 0.85f + 0.15f * std::sin(time));
    glUniform3fv(lightDirectionLocation_, 1, &lightDirectionView[0]);
    glUniform3fv(worldUpLocation_, 1, &worldUpView[0]);
    glUniform2f(viewportSizeLocation_, static_cast<float>(width), static_cast<float>(height));
    glBindVertexArray(vertexArray_);

    const bool needsOpaqueDepthPrepass =
        opaqueIndexCount_ > 0 && (showObjectOutline || hasTransparentFaces_);
    if (needsOpaqueDepthPrepass) {
        glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        glDisable(GL_CULL_FACE);
        glDepthMask(GL_TRUE);
        glUniform1i(outlinePassLocation_, GL_FALSE);
        glUniform1i(opaqueDepthPassLocation_, GL_TRUE);
        glUniform1i(lightingEnabledLocation_, GL_FALSE);
        glUniform1i(fogEnabledLocation_, GL_FALSE);
        glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, nullptr);

        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glEnable(GL_CULL_FACE);
        glCullFace(GL_BACK);
        glUniform1i(opaqueDepthPassLocation_, GL_FALSE);
    }

    const GLsizei outlineIndexCount = hasTransparentFaces_ ? opaqueIndexCount_ : indexCount_;
    if (showObjectOutline && outlineIndexCount > 0) {
        glEnable(GL_CULL_FACE);
        glCullFace(GL_FRONT);
        glUniform1i(outlinePassLocation_, GL_TRUE);
        glUniform1f(outlineExpansionLocation_, 0.005f);
        glDepthMask(GL_FALSE);
        glDrawElements(GL_TRIANGLES, outlineIndexCount, GL_UNSIGNED_INT, nullptr);
        glDepthMask(GL_TRUE);
        glUniform1i(outlinePassLocation_, GL_FALSE);
        glUniform1f(outlineExpansionLocation_, 0.0f);
        glCullFace(GL_BACK);
    }

    if (needsOpaqueDepthPrepass) {
        glDepthFunc(GL_LEQUAL);
    }

    glUniform1i(lightingEnabledLocation_, GL_TRUE);
    glUniform1i(fogEnabledLocation_, GL_TRUE);
    glDepthMask(GL_TRUE);
    if (opaqueIndexCount_ > 0) {
        glDrawElements(GL_TRIANGLES, opaqueIndexCount_, GL_UNSIGNED_INT, nullptr);
    }
    if (hasTransparentFaces_) {
        std::vector<std::pair<float, const TransparentTriangle*>> sortedTriangles;
        sortedTriangles.reserve(transparentTriangles_.size());
        for (const TransparentTriangle& triangle : transparentTriangles_) {
            const glm::vec4 viewCenter = view * glm::vec4(triangle.center, 1.0f);
            sortedTriangles.emplace_back(-viewCenter.z, &triangle);
        }
        std::stable_sort(
            sortedTriangles.begin(),
            sortedTriangles.end(),
            [](const auto& left, const auto& right) {
                return left.first > right.first;
            }
        );
        std::vector<GLuint> transparentIndices;
        transparentIndices.reserve(sortedTriangles.size() * 3);
        for (const auto& entry : sortedTriangles) {
            transparentIndices.insert(
                transparentIndices.end(),
                entry.second->indices.begin(),
                entry.second->indices.end()
            );
        }
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, transparentIndexBuffer_);
        glBufferData(
            GL_ELEMENT_ARRAY_BUFFER,
            static_cast<GLsizeiptr>(transparentIndices.size() * sizeof(GLuint)),
            transparentIndices.empty() ? nullptr : transparentIndices.data(),
            GL_DYNAMIC_DRAW
        );
        if (!transparentIndices.empty()) {
            glDrawElements(
                GL_TRIANGLES,
                static_cast<GLsizei>(transparentIndices.size()),
                GL_UNSIGNED_INT,
                nullptr
            );
        }
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, indexBuffer_);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    }
    if (needsOpaqueDepthPrepass) {
        glDepthFunc(GL_LESS);
    }

    if (showAllCellEdges && cellEdgeVertexCount_ > 0) {
        glUniform1i(lightingEnabledLocation_, GL_FALSE);
        glUniform1i(fogEnabledLocation_, GL_FALSE);
        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glDepthMask(GL_FALSE);
        glDisable(GL_DEPTH_TEST);
        glBindVertexArray(cellEdgeVertexArray_);
        glDrawArrays(GL_LINES, 0, cellEdgeVertexCount_);
        glEnable(GL_DEPTH_TEST);
        glDepthMask(GL_TRUE);
        glDisable(GL_BLEND);
    } else if (showCreaseEdges && edgeVertexCount_ > 0) {
        glUniform1i(lightingEnabledLocation_, GL_FALSE);
        glDepthFunc(GL_LEQUAL);
        glDepthMask(GL_FALSE);
        glBindVertexArray(edgeVertexArray_);
        glDrawArrays(GL_LINES, 0, edgeVertexCount_);
        glDepthMask(GL_TRUE);
        glDepthFunc(GL_LESS);
    }

    const int gizmoSize = std::min({96, width - 24, height - 24});
    if (gizmoSize > 24) {
        constexpr int gizmoMargin = 16;
        glDepthMask(GL_FALSE);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glEnable(GL_SCISSOR_TEST);
        glScissor(gizmoMargin, gizmoMargin, gizmoSize, gizmoSize);
        glClearColor(0.045f, 0.055f, 0.075f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glDisable(GL_SCISSOR_TEST);
        glViewport(gizmoMargin, gizmoMargin, gizmoSize, gizmoSize);

        const glm::mat4 cameraRotation{glm::mat3(view)};
        const glm::mat4 gizmoProjection =
            glm::ortho(-1.35f, 1.35f, -1.35f, 1.35f, -2.0f, 2.0f);
        const glm::mat4 gizmoMvp = gizmoProjection * cameraRotation;
        const glm::mat3 gizmoNormalMatrix =
            glm::transpose(glm::inverse(glm::mat3(cameraRotation)));
        glUniformMatrix4fv(mvpLocation_, 1, GL_FALSE, &gizmoMvp[0][0]);
        glUniformMatrix4fv(modelViewLocation_, 1, GL_FALSE, &cameraRotation[0][0]);
        glUniformMatrix3fv(normalMatrixLocation_, 1, GL_FALSE, &gizmoNormalMatrix[0][0]);
        glUniform1i(lightingEnabledLocation_, GL_FALSE);
        glUniform1i(fogEnabledLocation_, GL_FALSE);
        glBindVertexArray(gizmoVertexArray_);
        glLineWidth(2.0f);
        glDrawArrays(GL_LINES, 0, 6);
        glLineWidth(1.0f);
    }

    glBindVertexArray(0);
    glViewport(0, 0, width, height);
    glDepthMask(GL_TRUE);
    glEnable(GL_DEPTH_TEST);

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
    if (gizmoVertexBuffer_ != 0) {
        glDeleteBuffers(1, &gizmoVertexBuffer_);
        gizmoVertexBuffer_ = 0;
    }
    if (gizmoVertexArray_ != 0) {
        glDeleteVertexArrays(1, &gizmoVertexArray_);
        gizmoVertexArray_ = 0;
    }
    if (edgeVertexBuffer_ != 0) {
        glDeleteBuffers(1, &edgeVertexBuffer_);
        edgeVertexBuffer_ = 0;
    }
    if (edgeVertexArray_ != 0) {
        glDeleteVertexArrays(1, &edgeVertexArray_);
        edgeVertexArray_ = 0;
    }
    if (cellEdgeVertexBuffer_ != 0) {
        glDeleteBuffers(1, &cellEdgeVertexBuffer_);
        cellEdgeVertexBuffer_ = 0;
    }
    if (cellEdgeVertexArray_ != 0) {
        glDeleteVertexArrays(1, &cellEdgeVertexArray_);
        cellEdgeVertexArray_ = 0;
    }
    if (transparentIndexBuffer_ != 0) {
        glDeleteBuffers(1, &transparentIndexBuffer_);
        transparentIndexBuffer_ = 0;
    }
    if (gridVertexBuffer_ != 0) {
        glDeleteBuffers(1, &gridVertexBuffer_);
        gridVertexBuffer_ = 0;
    }
    if (gridVertexArray_ != 0) {
        glDeleteVertexArrays(1, &gridVertexArray_);
        gridVertexArray_ = 0;
    }
    if (backgroundVertexBuffer_ != 0) {
        glDeleteBuffers(1, &backgroundVertexBuffer_);
        backgroundVertexBuffer_ = 0;
    }
    if (backgroundVertexArray_ != 0) {
        glDeleteVertexArrays(1, &backgroundVertexArray_);
        backgroundVertexArray_ = 0;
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

std::size_t Renderer::triangleCount() const noexcept {
    return indexCount_ > 0 ? static_cast<std::size_t>(indexCount_) / 3 : 0;
}

}
