#include "viewer/rendering/scene_metadata.hpp"

#include <algorithm>
#include <string>
#include <variant>

namespace viewer::rendering {

bool readNorthAxis(const geology::Properties& properties, glm::vec3& northAxis) {
    const auto property = properties.find("north_axis");
    if (property == properties.end()) {
        return false;
    }

    const auto* axisName = std::get_if<std::string>(&property->second);
    if (axisName == nullptr) {
        return false;
    }

    std::string normalized = *axisName;
    std::transform(normalized.begin(), normalized.end(), normalized.begin(), [](char character) {
        return character >= 'A' && character <= 'Z'
            ? static_cast<char>(character - 'A' + 'a')
            : character;
    });

    if (normalized == "+x") {
        northAxis = glm::vec3(1.0f, 0.0f, 0.0f);
    } else if (normalized == "-x") {
        northAxis = glm::vec3(-1.0f, 0.0f, 0.0f);
    } else if (normalized == "+y") {
        northAxis = glm::vec3(0.0f, 1.0f, 0.0f);
    } else if (normalized == "-y") {
        northAxis = glm::vec3(0.0f, -1.0f, 0.0f);
    } else if (normalized == "+z") {
        northAxis = glm::vec3(0.0f, 0.0f, 1.0f);
    } else if (normalized == "-z") {
        northAxis = glm::vec3(0.0f, 0.0f, -1.0f);
    } else {
        return false;
    }
    return true;
}

}
