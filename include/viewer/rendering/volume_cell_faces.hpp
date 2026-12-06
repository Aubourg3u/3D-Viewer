#pragma once

#include "viewer/geology/model.hpp"

#include <cstddef>
#include <vector>

namespace viewer::rendering {

std::vector<std::vector<std::size_t>> volumeCellFaces(geology::CellType type);

}
