#pragma once

#include "viewer/geology/model.hpp"

#include <glm/glm.hpp>

namespace viewer::rendering {

bool readNorthAxis(const geology::Properties& properties, glm::vec3& northAxis);

}
