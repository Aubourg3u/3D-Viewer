#include "viewer/geology/obj_importer.hpp"

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace viewer::geology {
namespace {

using RegionKey = std::pair<std::string, std::string>;

struct PendingFace {
    std::vector<std::uint64_t> vertexIndices;
    std::vector<RegionKey> regions;
};

struct RegionBuilder {
    std::string type;
    std::string name;
    std::vector<std::uint64_t> cellIndices;
};

std::string trim(std::string value) {
    const std::size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const std::size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

double parseReal(const std::string& token, std::size_t lineNumber) {
    char* end = nullptr;
    const double value = std::strtod(token.c_str(), &end);
    if (end == token.c_str() || end != token.c_str() + token.size()) {
        throw std::runtime_error("Invalid OBJ number at line " + std::to_string(lineNumber) + ".");
    }
    return value;
}

std::int64_t parseIndex(const std::string& token, std::size_t lineNumber) {
    std::int64_t value = 0;
    const auto result = std::from_chars(token.data(), token.data() + token.size(), value);
    if (result.ec != std::errc() || result.ptr != token.data() + token.size() || value == 0) {
        throw std::runtime_error("Invalid OBJ vertex index at line " + std::to_string(lineNumber) + ".");
    }
    return value;
}

std::uint64_t resolveVertexIndex(
    const std::string& faceVertex,
    std::size_t vertexCount,
    std::size_t lineNumber) {
    const std::size_t separator = faceVertex.find('/');
    const std::string indexText = faceVertex.substr(0, separator);
    if (indexText.empty()) {
        throw std::runtime_error("OBJ face is missing a vertex index at line " +
            std::to_string(lineNumber) + ".");
    }

    if (separator != std::string::npos) {
        const std::size_t secondSeparator = faceVertex.find('/', separator + 1);
        if (secondSeparator == std::string::npos) {
            const std::string textureIndex = faceVertex.substr(separator + 1);
            if (textureIndex.empty()) {
                throw std::runtime_error("Invalid OBJ face reference at line " +
                    std::to_string(lineNumber) + ".");
            }
            parseIndex(textureIndex, lineNumber);
        } else {
            if (faceVertex.find('/', secondSeparator + 1) != std::string::npos) {
                throw std::runtime_error("Invalid OBJ face reference at line " +
                    std::to_string(lineNumber) + ".");
            }
            const std::string textureIndex =
                faceVertex.substr(separator + 1, secondSeparator - separator - 1);
            const std::string normalIndex = faceVertex.substr(secondSeparator + 1);
            if (normalIndex.empty()) {
                throw std::runtime_error("Invalid OBJ face reference at line " +
                    std::to_string(lineNumber) + ".");
            }
            if (!textureIndex.empty()) {
                parseIndex(textureIndex, lineNumber);
            }
            if (!normalIndex.empty()) {
                parseIndex(normalIndex, lineNumber);
            }
        }
    }

    const std::int64_t index = parseIndex(indexText, lineNumber);
    if (index > 0) {
        return static_cast<std::uint64_t>(index - 1);
    }

    if (vertexCount > static_cast<std::size_t>(std::numeric_limits<std::int64_t>::max())) {
        throw std::runtime_error("OBJ has too many vertices to resolve a relative index.");
    }
    const std::int64_t resolved = static_cast<std::int64_t>(vertexCount) + index;
    if (resolved < 0) {
        throw std::runtime_error("OBJ face has a relative vertex index outside the mesh at line " +
            std::to_string(lineNumber) + ".");
    }
    return static_cast<std::uint64_t>(resolved);
}

void addRegionLabel(
    std::vector<RegionKey>& labels,
    const std::string& type,
    const std::string& name) {
    if (!name.empty()) {
        labels.emplace_back(type, name);
    }
}

}

GeologicalModel importWavefrontObj(const std::filesystem::path& path) {
    if (path.empty()) {
        throw std::invalid_argument("An OBJ file path is required.");
    }

    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("Unable to open OBJ file '" + path.u8string() + "'.");
    }

    Mesh mesh;
    mesh.name = path.stem().u8string();
    std::vector<PendingFace> faces;
    std::vector<std::string> activeGroups;
    std::string activeObject;
    std::string activeMaterial;
    std::string line;
    std::size_t lineNumber = 0;

    while (std::getline(file, line)) {
        ++lineNumber;
        const std::size_t comment = line.find('#');
        if (comment != std::string::npos) {
            line.erase(comment);
        }

        std::istringstream lineStream(line);
        std::string directive;
        if (!(lineStream >> directive)) {
            continue;
        }

        if (directive == "v") {
            std::vector<double> coordinates;
            std::string token;
            while (lineStream >> token) {
                coordinates.push_back(parseReal(token, lineNumber));
            }
            if (coordinates.size() != 3 && coordinates.size() != 4 &&
                coordinates.size() != 6 && coordinates.size() != 7) {
                throw std::runtime_error("OBJ vertex must contain XYZ, optional W, and optional RGB at line " +
                    std::to_string(lineNumber) + ".");
            }

            const double weight = coordinates.size() == 4 || coordinates.size() == 7
                ? coordinates[3]
                : 1.0;
            if (weight == 0.0) {
                throw std::runtime_error("OBJ vertex has a zero homogeneous coordinate at line " +
                    std::to_string(lineNumber) + ".");
            }
            mesh.vertices.push_back({
                coordinates[0] / weight,
                coordinates[1] / weight,
                coordinates[2] / weight
            });
        } else if (directive == "f") {
            PendingFace face;
            std::string faceVertex;
            while (lineStream >> faceVertex) {
                face.vertexIndices.push_back(resolveVertexIndex(faceVertex, mesh.vertices.size(), lineNumber));
            }
            if (face.vertexIndices.size() > 1 && face.vertexIndices.front() == face.vertexIndices.back()) {
                face.vertexIndices.pop_back();
            }
            if (face.vertexIndices.size() < 3) {
                throw std::runtime_error("OBJ face must contain at least three vertices at line " +
                    std::to_string(lineNumber) + ".");
            }

            addRegionLabel(face.regions, "object", activeObject);
            for (const std::string& group : activeGroups) {
                addRegionLabel(face.regions, "group", group);
            }
            addRegionLabel(face.regions, "material", activeMaterial);
            std::sort(face.regions.begin(), face.regions.end());
            face.regions.erase(std::unique(face.regions.begin(), face.regions.end()), face.regions.end());
            faces.push_back(std::move(face));
        } else if (directive == "g") {
            activeGroups.clear();
            std::string group;
            while (lineStream >> group) {
                activeGroups.push_back(group);
            }
        } else if (directive == "o" || directive == "usemtl") {
            std::string name;
            std::getline(lineStream, name);
            name = trim(std::move(name));
            if (directive == "o") {
                activeObject = std::move(name);
            } else {
                activeMaterial = std::move(name);
            }
        } else if (directive == "vt" || directive == "vn" || directive == "vp" ||
            directive == "s" || directive == "mtllib") {
            continue;
        } else if (directive == "l" || directive == "p") {
            throw std::runtime_error("OBJ line and point primitives are not supported (line " +
                std::to_string(lineNumber) + ").");
        } else {
            throw std::runtime_error("Unsupported OBJ directive '" + directive + "' at line " +
                std::to_string(lineNumber) + ".");
        }
    }

    if (file.bad()) {
        throw std::runtime_error("Error while reading OBJ file '" + path.u8string() + "'.");
    }

    std::map<RegionKey, RegionBuilder> regions;
    for (const PendingFace& face : faces) {
        const std::size_t firstCell = mesh.cells.size();
        if (face.vertexIndices.size() == 3) {
            mesh.cells.push_back({CellType::Triangle, face.vertexIndices});
        } else if (face.vertexIndices.size() == 4) {
            mesh.cells.push_back({CellType::Quadrilateral, face.vertexIndices});
        } else {
            for (std::size_t index = 1; index + 1 < face.vertexIndices.size(); ++index) {
                mesh.cells.push_back({
                    CellType::Triangle,
                    {face.vertexIndices[0], face.vertexIndices[index], face.vertexIndices[index + 1]}
                });
            }
        }

        for (const RegionKey& label : face.regions) {
            auto& region = regions[label];
            region.type = label.first;
            region.name = label.second;
            for (std::size_t cellIndex = firstCell; cellIndex < mesh.cells.size(); ++cellIndex) {
                region.cellIndices.push_back(static_cast<std::uint64_t>(cellIndex));
            }
        }
    }

    for (auto& entry : regions) {
        Region region;
        region.name = entry.first.first + ": " + entry.first.second;
        region.cellIndices = std::move(entry.second.cellIndices);
        region.properties.emplace("source_type", entry.second.type);
        region.properties.emplace("source_name", entry.second.name);
        mesh.regions.push_back(std::move(region));
    }

    GeologicalModel model;
    model.name = mesh.name;
    model.properties.emplace("source_format", std::string("wavefront_obj"));
    model.properties.emplace("source_file_name", path.filename().u8string());
    mesh.properties.emplace("source_format", std::string("wavefront_obj"));
    model.meshes.push_back(std::move(mesh));
    validateModel(model);
    return model;
}

}
