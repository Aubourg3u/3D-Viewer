#include "viewer/rendering/region_palette.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace viewer::geology;
using viewer::rendering::defaultRegionColor;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

bool colorsDiffer(const glm::vec3& left, const glm::vec3& right) {
    return glm::length(left - right) > 0.01f;
}

Region scalarRegion(const std::string& field, std::int64_t value) {
    Region region;
    region.name = field + "=" + std::to_string(value);
    region.properties.emplace("source_field", field);
    region.properties.emplace("source_value", value);
    return region;
}

void testCategoricalRegionsUseMutedEarthColors() {
    Mesh mesh;
    mesh.regions.resize(9);
    for (std::size_t index = 0; index < mesh.regions.size(); ++index) {
        mesh.regions[index].name = "region " + std::to_string(index);
    }

    const glm::vec3 first = defaultRegionColor(mesh, 0);
    const glm::vec3 second = defaultRegionColor(mesh, 1);
    const glm::vec3 repeated = defaultRegionColor(mesh, 8);

    require(colorsDiffer(first, second), "Adjacent geological regions use indistinguishable colors.");
    require(glm::length(first - repeated) < 0.0001f,
        "Categorical geological palette did not repeat predictably.");
    require(first.r < 0.8f && first.g < 0.8f && first.b < 0.8f,
        "Categorical palette contains an overly saturated primary color.");
}

void testNumericRegionsUseViridisInValueOrder() {
    Mesh mesh;
    mesh.regions = {
        scalarRegion("elevation", 50),
        scalarRegion("elevation", 0),
        scalarRegion("elevation", 100)
    };

    const glm::vec3 middle = defaultRegionColor(mesh, 0);
    const glm::vec3 low = defaultRegionColor(mesh, 1);
    const glm::vec3 high = defaultRegionColor(mesh, 2);

    require(low.b > low.r, "Low scalar values do not use the blue end of Viridis.");
    require(middle.g > middle.r && middle.g > middle.b,
        "Middle scalar values do not use the green-teal part of Viridis.");
    require(high.r > high.b && high.g > low.g,
        "High scalar values do not use the yellow end of Viridis.");
}

void testNumericPaletteIsScopedBySourceField() {
    Mesh mesh;
    mesh.regions = {
        scalarRegion("elevation", 0),
        scalarRegion("elevation", 10),
        scalarRegion("density", 3)
    };

    const glm::vec3 minimumElevation = defaultRegionColor(mesh, 0);
    const glm::vec3 maximumElevation = defaultRegionColor(mesh, 1);
    const glm::vec3 onlyDensityValue = defaultRegionColor(mesh, 2);
    require(colorsDiffer(minimumElevation, maximumElevation),
        "Scalar values within a field were not mapped to distinct Viridis colors.");
    require(glm::length(onlyDensityValue - glm::vec3(0.128f, 0.567f, 0.551f)) < 0.01f,
        "Scalar ranges from separate source fields were mixed.");
}

void testRejectInvalidRegionIndex() {
    Mesh mesh;
    bool rejected = false;
    try {
        defaultRegionColor(mesh, 0);
    } catch (const std::out_of_range&) {
        rejected = true;
    }
    require(rejected, "Out-of-range palette region index was not rejected.");
}

}

int main() {
    try {
        testCategoricalRegionsUseMutedEarthColors();
        testNumericRegionsUseViridisInValueOrder();
        testNumericPaletteIsScopedBySourceField();
        testRejectInvalidRegionIndex();
    } catch (const std::exception& error) {
        std::cerr << "Region palette test failed: " << error.what() << '\n';
        return 1;
    }

    std::cout << "Region palette tests passed.\n";
    return 0;
}
