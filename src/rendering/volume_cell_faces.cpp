#include "viewer/rendering/volume_cell_faces.hpp"

namespace viewer::rendering {

std::vector<std::vector<std::size_t>> volumeCellFaces(geology::CellType type) {
    using Face = std::vector<std::size_t>;
    switch (type) {
    case geology::CellType::Tetrahedron:
        return {Face{0, 2, 1}, Face{0, 1, 3}, Face{1, 2, 3}, Face{2, 0, 3}};
    case geology::CellType::Hexahedron:
        return {
            Face{0, 3, 2, 1}, Face{4, 5, 6, 7},
            Face{0, 1, 5, 4}, Face{1, 2, 6, 5},
            Face{2, 3, 7, 6}, Face{3, 0, 4, 7}
        };
    case geology::CellType::Wedge:
        return {
            Face{0, 2, 1}, Face{3, 4, 5}, Face{0, 1, 4, 3},
            Face{1, 2, 5, 4}, Face{2, 0, 3, 5}
        };
    case geology::CellType::Pyramid:
        return {
            Face{0, 3, 2, 1}, Face{0, 1, 4}, Face{1, 2, 4},
            Face{2, 3, 4}, Face{3, 0, 4}
        };
    default:
        return {};
    }
}

}
