#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <utility>
#include <vector>

namespace viewer::rendering {

std::vector<std::pair<std::uint64_t, std::uint64_t>> findCreaseEdges(
    const std::vector<glm::dvec3>& positions,
    const std::vector<std::vector<std::uint64_t>>& faces,
    double creaseAngleDegrees);

}
