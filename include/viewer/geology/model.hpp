#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <variant>
#include <vector>

namespace viewer::geology {

enum class CellType : std::uint8_t {
    Triangle = 1,
    Quadrilateral = 2,
    Tetrahedron = 3,
    Hexahedron = 4,
    Wedge = 5,
    Pyramid = 6
};

using PropertyValue = std::variant<bool, std::int64_t, double, std::string>;
using Properties = std::map<std::string, PropertyValue>;

struct Vertex {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

using PointDataValue = std::variant<std::int64_t, double>;

enum class PointDataKind : std::uint8_t {
    Scalar,
    Vector,
    Normal,
    Tensor,
    TextureCoordinate,
    Color,
    Field,
    GlobalIds
};

struct PointDataArray {
    std::string name;
    std::size_t componentCount = 1;
    std::vector<PointDataValue> values;
    PointDataKind kind = PointDataKind::Scalar;
};

struct Cell {
    CellType type = CellType::Triangle;
    std::vector<std::uint64_t> vertexIndices;
};

struct Region {
    std::string name;
    std::vector<std::uint64_t> cellIndices;
    Properties properties;
};

struct Mesh {
    std::string name;
    std::vector<Vertex> vertices;
    std::vector<PointDataArray> pointDataArrays;
    std::vector<Cell> cells;
    std::vector<Region> regions;
    Properties properties;
};

struct GeologicalModel {
    std::string name;
    std::vector<Mesh> meshes;
    Properties properties;
};

void validateModel(const GeologicalModel& model);

class ModelFile {
public:
    static void save(const std::filesystem::path& path, const GeologicalModel& model);
    static GeologicalModel load(const std::filesystem::path& path);
};

}
