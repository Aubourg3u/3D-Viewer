#pragma once

#include "viewer/geology/model.hpp"

#include <cstdint>
#include <utility>
#include <vector>

namespace viewer::rendering {

std::vector<std::pair<std::uint64_t, std::uint64_t>> allCellEdges(
    const std::vector<geology::Cell>& cells,
    const std::vector<bool>& visibleCells = {});

}
