#pragma once

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace viewer::rendering {

std::vector<glm::vec3> calculateSmoothVertexNormals(
    const std::vector<glm::dvec3>& positions,
    const std::vector<std::array<std::uint64_t, 3>>& triangles);

}
