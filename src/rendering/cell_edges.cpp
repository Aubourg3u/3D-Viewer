#include "viewer/rendering/cell_edges.hpp"

#include "viewer/rendering/volume_cell_faces.hpp"

#include <algorithm>
#include <functional>
#include <stdexcept>
#include <unordered_set>

namespace viewer::rendering {
namespace {

using Edge = std::pair<std::uint64_t, std::uint64_t>;

struct EdgeHash {
    std::size_t operator()(const Edge& edge) const noexcept {
        const std::size_t first = std::hash<std::uint64_t>{}(edge.first);
        const std::size_t second = std::hash<std::uint64_t>{}(edge.second);
        return first ^ (second + 0x9e3779b9U + (first << 6) + (first >> 2));
    }
};

void addFaceEdges(
    const std::vector<std::uint64_t>& face,
    std::unordered_set<Edge, EdgeHash>& edges) {
    if (face.size() < 2) {
        return;
    }
    for (std::size_t index = 0; index < face.size(); ++index) {
        const std::uint64_t first = face[index];
        const std::uint64_t second = face[(index + 1) % face.size()];
        edges.emplace(std::min(first, second), std::max(first, second));
    }
}

}

std::vector<std::pair<std::uint64_t, std::uint64_t>> allCellEdges(
    const std::vector<geology::Cell>& cells,
    const std::vector<bool>& visibleCells) {
    if (!visibleCells.empty() && visibleCells.size() != cells.size()) {
        throw std::invalid_argument("Cell visibility must match the cell count.");
    }

    std::unordered_set<Edge, EdgeHash> uniqueEdges;
    for (std::size_t cellIndex = 0; cellIndex < cells.size(); ++cellIndex) {
        if (!visibleCells.empty() && !visibleCells[cellIndex]) {
            continue;
        }
        const geology::Cell& cell = cells[cellIndex];
        if (cell.type == geology::CellType::Triangle ||
            cell.type == geology::CellType::Quadrilateral) {
            addFaceEdges(cell.vertexIndices, uniqueEdges);
            continue;
        }

        for (const std::vector<std::size_t>& localFace : volumeCellFaces(cell.type)) {
            std::vector<std::uint64_t> face;
            face.reserve(localFace.size());
            for (const std::size_t localIndex : localFace) {
                face.push_back(cell.vertexIndices[localIndex]);
            }
            addFaceEdges(face, uniqueEdges);
        }
    }

    std::vector<Edge> edges(uniqueEdges.begin(), uniqueEdges.end());
    std::sort(edges.begin(), edges.end());
    return edges;
}

}
