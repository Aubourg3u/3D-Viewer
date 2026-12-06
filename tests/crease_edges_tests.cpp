#include "viewer/rendering/crease_edges.hpp"

#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void testCoplanarSharedEdgeIsNotAFeatureEdge() {
    const std::vector<glm::dvec3> positions = {
        {0.0, 0.0, 0.0}, {1.0, 0.0, 0.0},
        {1.0, 1.0, 0.0}, {0.0, 1.0, 0.0}
    };
    const auto edges = viewer::rendering::findCreaseEdges(
        positions,
        {{0, 1, 2}, {0, 2, 3}},
        35.0
    );

    require(edges.size() == 4, "A coplanar triangulation diagonal was exposed as a crease.");
    require(std::find(edges.begin(), edges.end(), std::make_pair<std::uint64_t, std::uint64_t>(0, 2))
            == edges.end(),
        "The shared coplanar diagonal was included.");
}

void testSharpSharedEdgeIsIncludedAtConfiguredAngle() {
    const std::vector<glm::dvec3> positions = {
        {0.0, 0.0, 0.0}, {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0}, {0.0, 0.0, 1.0}
    };
    const auto sharpEdges = viewer::rendering::findCreaseEdges(
        positions,
        {{0, 1, 2}, {0, 3, 1}},
        35.0
    );
    const auto smoothEdges = viewer::rendering::findCreaseEdges(
        positions,
        {{0, 1, 2}, {0, 3, 1}},
        100.0
    );

    require(sharpEdges.size() == 5, "A sharp shared edge was not included.");
    require(smoothEdges.size() == 4, "An edge under the configured angle threshold was included.");
}

void testCoplanarNonManifoldEdgeIsNotIncluded() {
    const std::vector<glm::dvec3> positions = {
        {0.0, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 1.0, 0.0},
        {0.0, 2.0, 0.0}, {0.0, -1.0, 0.0}
    };
    const auto edges = viewer::rendering::findCreaseEdges(
        positions,
        {{0, 1, 2}, {0, 1, 3}, {1, 0, 4}},
        55.0
    );

    require(edges.size() == 6, "A shared coplanar edge with multiple adjacent faces was exposed.");
    require(std::find(edges.begin(), edges.end(), std::make_pair<std::uint64_t, std::uint64_t>(0, 1))
            == edges.end(),
        "A coplanar non-manifold edge was included.");
}

void testRejectsInvalidAngleAndFaceIndex() {
    bool invalidAngleRejected = false;
    try {
        viewer::rendering::findCreaseEdges({}, {}, 181.0);
    } catch (const std::invalid_argument&) {
        invalidAngleRejected = true;
    }
    require(invalidAngleRejected, "An invalid crease angle was accepted.");

    bool invalidIndexRejected = false;
    try {
        viewer::rendering::findCreaseEdges({{0.0, 0.0, 0.0}}, {{0, 1, 0}}, 35.0);
    } catch (const std::out_of_range&) {
        invalidIndexRejected = true;
    }
    require(invalidIndexRejected, "An out-of-range face index was accepted.");
}

}

int main() {
    try {
        testCoplanarSharedEdgeIsNotAFeatureEdge();
        testSharpSharedEdgeIsIncludedAtConfiguredAngle();
        testCoplanarNonManifoldEdgeIsNotIncluded();
        testRejectsInvalidAngleAndFaceIndex();
    } catch (const std::exception& error) {
        std::cerr << "Crease edges test failed: " << error.what() << '\n';
        return 1;
    }

    std::cout << "Crease edges tests passed.\n";
    return 0;
}
