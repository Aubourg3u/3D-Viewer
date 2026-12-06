#pragma once

#include "viewer/geology/model.hpp"

#include <glm/glm.hpp>

#include <cstddef>

namespace viewer::rendering {

glm::vec3 defaultRegionColor(const geology::Mesh& mesh, std::size_t regionIndex);

}
