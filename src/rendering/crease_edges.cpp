#include "viewer/rendering/crease_edges.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace viewer::rendering {

std::vector<std::pair<std::uint64_t, std::uint64_t>> findCreaseEdges(
    const std::vector<glm::dvec3>& positions,
    const std::vector<std::vector<std::uint64_t>>& faces,
    double creaseAngleDegrees) {
    if (!std::isfinite(creaseAngleDegrees) || creaseAngleDegrees < 0.0 ||
        creaseAngleDegrees > 180.0) {
        throw std::invalid_argument("Crease angle must be between 0 and 180 degrees.");
    }

    using Edge = std::pair<std::uint64_t, std::uint64_t>;
    std::map<Edge, std::vector<glm::dvec3>> adjacentNormals;
    for (const std::vector<std::uint64_t>& face : faces) {
        if (face.size() < 3) {
            continue;
        }

        glm::dvec3 weightedNormal(0.0);
        for (const std::uint64_t index : face) {
            if (index >= positions.size()) {
                throw std::out_of_range("Crease edge face index is out of range.");
            }
        }
        const glm::dvec3& origin = positions[static_cast<std::size_t>(face[0])];
        for (std::size_t triangle = 1; triangle + 1 < face.size(); ++triangle) {
            weightedNormal += glm::cross(
                positions[static_cast<std::size_t>(face[triangle])] - origin,
                positions[static_cast<std::size_t>(face[triangle + 1])] - origin
            );
        }
        const double normalLength = glm::length(weightedNormal);
        if (normalLength <= 1e-12) {
            continue;
        }
        const glm::dvec3 faceNormal = weightedNormal / normalLength;

        for (std::size_t index = 0; index < face.size(); ++index) {
            const std::uint64_t first = face[index];
            const std::uint64_t second = face[(index + 1) % face.size()];
            if (first == second) {
                continue;
            }
            adjacentNormals[{std::min(first, second), std::max(first, second)}].push_back(faceNormal);
        }
    }

    const double creaseCosine = std::cos(glm::radians(creaseAngleDegrees));
    std::vector<Edge> creaseEdges;
    for (const auto& entry : adjacentNormals) {
        const std::vector<glm::dvec3>& normals = entry.second;
        bool isCrease = normals.size() == 1;
        for (std::size_t first = 0; first < normals.size() && !isCrease; ++first) {
            for (std::size_t second = first + 1; second < normals.size(); ++second) {
                if (glm::dot(normals[first], normals[second]) < creaseCosine) {
                    isCrease = true;
                    break;
                }
            }
        }
        if (isCrease) {
            creaseEdges.push_back(entry.first);
        }
    }

    return creaseEdges;
}

}
