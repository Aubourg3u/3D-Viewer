#include "viewer/rendering/mesh_normals.hpp"

#include <cmath>
#include <stdexcept>

namespace viewer::rendering {

std::vector<glm::vec3> calculateSmoothVertexNormals(
    const std::vector<glm::dvec3>& positions,
    const std::vector<std::array<std::uint64_t, 3>>& triangles) {
    std::vector<glm::dvec3> accumulatedNormals(positions.size(), glm::dvec3(0.0));

    for (const glm::dvec3& position : positions) {
        if (!std::isfinite(position.x) || !std::isfinite(position.y) ||
            !std::isfinite(position.z)) {
            throw std::invalid_argument("Vertex positions used for normal calculation must be finite.");
        }
    }

    for (const std::array<std::uint64_t, 3>& triangle : triangles) {
        for (const std::uint64_t vertexIndex : triangle) {
            if (vertexIndex >= positions.size()) {
                throw std::out_of_range("Triangle references a vertex outside the position array.");
            }
        }

        const glm::dvec3& a = positions[static_cast<std::size_t>(triangle[0])];
        const glm::dvec3& b = positions[static_cast<std::size_t>(triangle[1])];
        const glm::dvec3& c = positions[static_cast<std::size_t>(triangle[2])];
        const glm::dvec3 faceNormal = glm::cross(b - a, c - a);
        if (glm::dot(faceNormal, faceNormal) == 0.0) {
            continue;
        }

        for (const std::uint64_t vertexIndex : triangle) {
            accumulatedNormals[static_cast<std::size_t>(vertexIndex)] += faceNormal;
        }
    }

    std::vector<glm::vec3> normals;
    normals.reserve(accumulatedNormals.size());
    for (const glm::dvec3& accumulated : accumulatedNormals) {
        const double magnitude = glm::length(accumulated);
        if (magnitude == 0.0) {
            normals.emplace_back(0.0f, 0.0f, 1.0f);
        } else {
            normals.push_back(glm::vec3(accumulated / magnitude));
        }
    }
    return normals;
}

}
