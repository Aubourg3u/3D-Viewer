#include "viewer/rendering/cell_edges.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void testSharedSurfaceEdgesAreUnique() {
    const auto edges = viewer::rendering::allCellEdges({
        {viewer::geology::CellType::Triangle, {0, 1, 2}},
        {viewer::geology::CellType::Triangle, {1, 3, 2}}
    });

    require(edges.size() == 5, "A shared surface edge was emitted more than once.");
    require(std::find(edges.begin(), edges.end(), std::make_pair<std::uint64_t, std::uint64_t>(1, 2))
            != edges.end(),
        "A shared surface edge is missing.");
}

void testVolumeCellEdgesIncludeInteriorConnectivity() {
    const auto edges = viewer::rendering::allCellEdges({
        {viewer::geology::CellType::Tetrahedron, {0, 1, 2, 3}},
        {viewer::geology::CellType::Tetrahedron, {0, 2, 1, 4}}
    });

    require(edges.size() == 9, "Two adjacent tetrahedra did not produce nine unique edges.");
}

void testHiddenCellsAreExcluded() {
    const auto edges = viewer::rendering::allCellEdges(
        {
            {viewer::geology::CellType::Triangle, {0, 1, 2}},
            {viewer::geology::CellType::Triangle, {1, 3, 2}}
        },
        {true, false}
    );

    require(edges.size() == 3, "Edges from a hidden cell were included.");
}

}

int main() {
    try {
        testSharedSurfaceEdgesAreUnique();
        testVolumeCellEdgesIncludeInteriorConnectivity();
        testHiddenCellsAreExcluded();
    } catch (const std::exception& error) {
        std::cerr << "Cell edges test failed: " << error.what() << '\n';
        return 1;
    }

    std::cout << "Cell edges tests passed.\n";
    return 0;
}
