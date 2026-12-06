#include "viewer/rendering/volume_cell_faces.hpp"

#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void testTetrahedronAndHexahedronSurfaceFaces() {
    const auto tetrahedron =
        viewer::rendering::volumeCellFaces(viewer::geology::CellType::Tetrahedron);
    const auto hexahedron =
        viewer::rendering::volumeCellFaces(viewer::geology::CellType::Hexahedron);
    require(tetrahedron.size() == 4, "A tetrahedron did not produce four boundary faces.");
    require(hexahedron.size() == 6, "A hexahedron did not produce six boundary faces.");
    for (const auto& face : tetrahedron) {
        require(face.size() == 3, "A tetrahedron boundary face is not triangular.");
    }
    for (const auto& face : hexahedron) {
        require(face.size() == 4, "A hexahedron boundary face is not quadrilateral.");
    }
}

void testSurfaceCellTypesHaveNoVolumeFaces() {
    require(
        viewer::rendering::volumeCellFaces(viewer::geology::CellType::Triangle).empty(),
        "A surface triangle was treated as a volume cell."
    );
    require(
        viewer::rendering::volumeCellFaces(viewer::geology::CellType::Quadrilateral).empty(),
        "A surface quadrilateral was treated as a volume cell."
    );
}

}

int main() {
    try {
        testTetrahedronAndHexahedronSurfaceFaces();
        testSurfaceCellTypesHaveNoVolumeFaces();
    } catch (const std::exception& error) {
        std::cerr << "Volume cell faces test failed: " << error.what() << '\n';
        return 1;
    }

    std::cout << "Volume cell faces tests passed.\n";
    return 0;
}
