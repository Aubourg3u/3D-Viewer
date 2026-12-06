#include "viewer/rendering/region_palette.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

namespace viewer::rendering {
namespace {

const std::array<glm::vec3, 8> earthPalette = {{
    {0.72f, 0.50f, 0.31f},
    {0.48f, 0.40f, 0.34f},
    {0.53f, 0.61f, 0.48f},
    {0.43f, 0.56f, 0.63f},
    {0.69f, 0.61f, 0.46f},
    {0.59f, 0.55f, 0.50f},
    {0.65f, 0.47f, 0.43f},
    {0.45f, 0.58f, 0.56f}
}};

const std::array<glm::vec3, 5> viridisStops = {{
    {0.267f, 0.005f, 0.329f},
    {0.230f, 0.322f, 0.545f},
    {0.128f, 0.567f, 0.551f},
    {0.369f, 0.789f, 0.383f},
    {0.993f, 0.906f, 0.144f}
}};

bool getScalarValue(const geology::Region& region, double& value) {
    const auto sourceValue = region.properties.find("source_value");
    if (sourceValue == region.properties.end()) {
        return false;
    }

    if (const auto* integerValue = std::get_if<std::int64_t>(&sourceValue->second)) {
        value = static_cast<double>(*integerValue);
        return true;
    }
    if (const auto* realValue = std::get_if<double>(&sourceValue->second)) {
        value = *realValue;
        return std::isfinite(value);
    }
    return false;
}

glm::vec3 viridisColor(double normalizedValue) {
    const double position = std::clamp(normalizedValue, 0.0, 1.0) *
        static_cast<double>(viridisStops.size() - 1);
    const std::size_t lower = static_cast<std::size_t>(position);
    if (lower + 1 >= viridisStops.size()) {
        return viridisStops.back();
    }

    const float fraction = static_cast<float>(position - static_cast<double>(lower));
    return glm::mix(viridisStops[lower], viridisStops[lower + 1], fraction);
}

}

glm::vec3 defaultRegionColor(const geology::Mesh& mesh, std::size_t regionIndex) {
    if (regionIndex >= mesh.regions.size()) {
        throw std::out_of_range("Region index is outside the mesh.");
    }

    const geology::Region& region = mesh.regions[regionIndex];
    const auto sourceField = region.properties.find("source_field");
    double selectedValue = 0.0;
    if (sourceField == region.properties.end() ||
        !std::holds_alternative<std::string>(sourceField->second) ||
        std::get<std::string>(sourceField->second).empty() ||
        !getScalarValue(region, selectedValue)) {
        return earthPalette[regionIndex % earthPalette.size()];
    }

    const std::string& fieldName = std::get<std::string>(sourceField->second);
    std::vector<double> fieldValues;
    for (const geology::Region& candidate : mesh.regions) {
        const auto candidateField = candidate.properties.find("source_field");
        if (candidateField == candidate.properties.end() ||
            !std::holds_alternative<std::string>(candidateField->second) ||
            std::get<std::string>(candidateField->second) != fieldName) {
            continue;
        }

        double value = 0.0;
        if (getScalarValue(candidate, value)) {
            fieldValues.push_back(value);
        }
    }

    std::sort(fieldValues.begin(), fieldValues.end());
    fieldValues.erase(std::unique(fieldValues.begin(), fieldValues.end()), fieldValues.end());
    const auto valuePosition = std::lower_bound(fieldValues.begin(), fieldValues.end(), selectedValue);
    if (valuePosition == fieldValues.end() || *valuePosition != selectedValue || fieldValues.empty()) {
        return earthPalette[regionIndex % earthPalette.size()];
    }

    const double normalizedValue = fieldValues.size() == 1
        ? 0.5
        : static_cast<double>(std::distance(fieldValues.begin(), valuePosition)) /
            static_cast<double>(fieldValues.size() - 1);
    return viridisColor(normalizedValue);
}

}
