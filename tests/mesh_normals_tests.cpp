#include "viewer/rendering/mesh_normals.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

bool near(float actual, float expected) {
    return std::abs(actual - expected) < 0.0001f;
}

void testPlanarNormals() {
    const std::vector<glm::dvec3> positions = {
        {0.0, 0.0, 0.0},
        {1.0, 0.0, 0.0},
        {1.0, 1.0, 0.0},
        {0.0, 1.0, 0.0}
    };
    const std::vector<std::array<std::uint64_t, 3>> triangles = {
        {0, 1, 2},
        {0, 2, 3}
    };

    const std::vector<glm::vec3> normals =
        viewer::rendering::calculateSmoothVertexNormals(positions, triangles);
    require(normals.size() == positions.size(), "A normal was not created for each vertex.");
    for (const glm::vec3& normal : normals) {
        require(near(normal.x, 0.0f) && near(normal.y, 0.0f) && near(normal.z, 1.0f),
            "Planar mesh normals are not consistently oriented.");
    }
}

void testNormalsAreSmoothedAcrossFaces() {
    const std::vector<glm::dvec3> positions = {
        {0.0, 0.0, 0.0},
        {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0},
        {0.0, 0.0, 1.0}
    };
    const std::vector<std::array<std::uint64_t, 3>> triangles = {
        {0, 1, 2},
        {0, 3, 1}
    };

    const std::vector<glm::vec3> normals =
        viewer::rendering::calculateSmoothVertexNormals(positions, triangles);
    const float diagonal = std::sqrt(0.5f);
    require(near(normals[0].y, diagonal) && near(normals[0].z, diagonal),
        "Shared vertex normal was not averaged across adjacent faces.");
    require(near(normals[2].z, 1.0f), "Unshared vertex normal was unexpectedly smoothed.");
}

void testRejectOutOfRangeTriangleIndex() {
    bool rejected = false;
    try {
        viewer::rendering::calculateSmoothVertexNormals(
            {{0.0, 0.0, 0.0}},
            {{{0, 1, 0}}}
        );
    } catch (const std::out_of_range&) {
        rejected = true;
    }
    require(rejected, "Out-of-range normal triangle index was not rejected.");
}

}

int main() {
    try {
        testPlanarNormals();
        testNormalsAreSmoothedAcrossFaces();
        testRejectOutOfRangeTriangleIndex();
    } catch (const std::exception& error) {
        std::cerr << "Mesh normals test failed: " << error.what() << '\n';
        return 1;
    }

    std::cout << "Mesh normals tests passed.\n";
    return 0;
}
