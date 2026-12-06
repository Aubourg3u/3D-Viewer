#include "viewer/rendering/scene_metadata.hpp"

#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>

namespace {

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void testReadsSupportedNorthAxes() {
    const std::pair<const char*, glm::vec3> axes[] = {
        {"+x", {1.0f, 0.0f, 0.0f}},
        {"-x", {-1.0f, 0.0f, 0.0f}},
        {"+y", {0.0f, 1.0f, 0.0f}},
        {"-y", {0.0f, -1.0f, 0.0f}},
        {"+z", {0.0f, 0.0f, 1.0f}},
        {"-z", {0.0f, 0.0f, -1.0f}}
    };

    for (const auto& entry : axes) {
        viewer::geology::Properties properties;
        properties.emplace("north_axis", std::string(entry.first));
        glm::vec3 northAxis(0.0f);
        require(viewer::rendering::readNorthAxis(properties, northAxis),
            "A supported north-axis property was rejected.");
        require(northAxis == entry.second, "A north-axis property mapped to the wrong direction.");
    }
}

void testRejectsMissingInvalidAndNonStringNorthAxes() {
    viewer::geology::Properties properties;
    glm::vec3 northAxis(1.0f);
    require(!viewer::rendering::readNorthAxis(properties, northAxis),
        "A missing north-axis property was accepted.");
    require(northAxis == glm::vec3(1.0f), "A missing property changed the output axis.");

    properties.emplace("north_axis", std::string("north"));
    require(!viewer::rendering::readNorthAxis(properties, northAxis),
        "An ambiguous north-axis value was accepted.");
    require(northAxis == glm::vec3(1.0f), "An invalid property changed the output axis.");

    properties["north_axis"] = std::int64_t(1);
    require(!viewer::rendering::readNorthAxis(properties, northAxis),
        "A non-string north-axis property was accepted.");
}

void testNorthAxisParsingIsCaseInsensitive() {
    viewer::geology::Properties properties;
    properties.emplace("north_axis", std::string("-Z"));
    glm::vec3 northAxis(0.0f);
    require(viewer::rendering::readNorthAxis(properties, northAxis),
        "Uppercase north-axis directions were rejected.");
    require(northAxis == glm::vec3(0.0f, 0.0f, -1.0f),
        "Uppercase north-axis direction mapped incorrectly.");
}

}

int main() {
    try {
        testReadsSupportedNorthAxes();
        testRejectsMissingInvalidAndNonStringNorthAxes();
        testNorthAxisParsingIsCaseInsensitive();
    } catch (const std::exception& error) {
        std::cerr << "Scene metadata test failed: " << error.what() << '\n';
        return 1;
    }

    std::cout << "Scene metadata tests passed.\n";
    return 0;
}
