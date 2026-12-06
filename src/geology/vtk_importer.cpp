#include "viewer/geology/vtk_importer.hpp"

#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace viewer::geology {
namespace {

class TokenReader {
public:
    explicit TokenReader(std::istream& stream)
        : stream_(stream) {}

    bool next(std::string& token) {
        return static_cast<bool>(stream_ >> token);
    }

    std::string require(const char* description) {
        std::string token;
        if (!next(token)) {
            throw std::runtime_error(std::string("Unexpected end of VTK file while reading ") + description + ".");
        }
        return token;
    }

    void expect(const char* expected) {
        const std::string token = require(expected);
        if (token != expected) {
            throw std::runtime_error("Expected '" + std::string(expected) + "' in VTK file, found '" + token + "'.");
        }
    }

    std::uint64_t unsignedInteger(const char* description) {
        const std::string token = require(description);
        std::uint64_t value = 0;
        const auto result = std::from_chars(token.data(), token.data() + token.size(), value);
        if (result.ec != std::errc() || result.ptr != token.data() + token.size()) {
            throw std::runtime_error("Invalid " + std::string(description) + " in VTK file: '" + token + "'.");
        }
        return value;
    }

    std::int64_t signedInteger(const char* description) {
        const std::string token = require(description);
        std::int64_t value = 0;
        const auto result = std::from_chars(token.data(), token.data() + token.size(), value);
        if (result.ec != std::errc() || result.ptr != token.data() + token.size()) {
            throw std::runtime_error("Invalid " + std::string(description) + " in VTK file: '" + token + "'.");
        }
        return value;
    }

    double real(const char* description) {
        const std::string token = require(description);
        char* end = nullptr;
        const double value = std::strtod(token.c_str(), &end);
        if (end != token.c_str() + token.size() || end == token.c_str()) {
            throw std::runtime_error("Invalid " + std::string(description) + " in VTK file: '" + token + "'.");
        }
        return value;
    }

private:
    std::istream& stream_;
};

std::string trim(std::string value) {
    const std::size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const std::size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::string lower(std::string value) {
    for (char& character : value) {
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    return value;
}

bool isSignedIntegerType(const std::string& type) {
    const std::string normalized = lower(type);
    return normalized == "char" || normalized == "signed_char" ||
        normalized == "short" || normalized == "int" || normalized == "long" ||
        normalized == "long_long" || normalized == "vtktypeint8" ||
        normalized == "vtktypeint16" || normalized == "vtktypeint32" ||
        normalized == "vtktypeint64" || normalized == "vtkidtype";
}

bool isUnsignedIntegerType(const std::string& type) {
    const std::string normalized = lower(type);
    return normalized == "unsigned_char" || normalized == "unsigned_short" ||
        normalized == "unsigned_int" || normalized == "unsigned_long" ||
        normalized == "unsigned_long_long" || normalized == "vtktypeuint8" ||
        normalized == "vtktypeuint16" || normalized == "vtktypeuint32" ||
        normalized == "vtktypeuint64";
}

bool isFloatingPointType(const std::string& type) {
    const std::string normalized = lower(type);
    return normalized == "float" || normalized == "double";
}

CellType vtkCellType(int type) {
    switch (type) {
    case 5:
        return CellType::Triangle;
    case 9:
        return CellType::Quadrilateral;
    case 10:
        return CellType::Tetrahedron;
    case 12:
        return CellType::Hexahedron;
    case 13:
        return CellType::Wedge;
    case 14:
        return CellType::Pyramid;
    default:
        throw std::runtime_error("Unsupported VTK cell type " + std::to_string(type) +
            "; supported types are triangles, quads, tetrahedra, hexahedra, wedges, and pyramids.");
    }
}

struct ScalarField {
    std::string name;
    std::vector<std::int64_t> values;
};

enum class DataAssociation {
    None,
    Cell,
    Point
};

class VtkAsciiParser {
public:
    VtkAsciiParser(const std::filesystem::path& path, std::istream& stream, std::string title)
        : path_(path), stream_(stream), reader_(stream), title_(std::move(title)) {}

    GeologicalModel parse() {
        reader_.expect("DATASET");
        const std::string datasetType = reader_.require("dataset type");
        const bool isUnstructuredGrid = datasetType == "UNSTRUCTURED_GRID";
        const bool isPolyData = datasetType == "POLYDATA";
        if (!isUnstructuredGrid && !isPolyData) {
            throw std::runtime_error("Unsupported legacy VTK dataset '" + datasetType +
                "'; only UNSTRUCTURED_GRID and polygonal POLYDATA are currently supported.");
        }

        bool havePoints = false;
        bool haveCells = false;
        bool haveCellTypes = false;
        bool havePolygons = false;
        bool haveCellData = false;
        bool havePointData = false;
        std::uint64_t cellDataCount = 0;
        std::uint64_t pointDataCount = 0;
        DataAssociation dataAssociation = DataAssociation::None;
        Mesh mesh;
        mesh.name = path_.stem().u8string();
        std::vector<ScalarField> fields;
        std::vector<std::vector<std::uint64_t>> sourceCellOutputIndices;

        std::string section;
        while (reader_.next(section)) {
            if (section == "POINTS") {
                if (havePoints) {
                    throw std::runtime_error("VTK file contains more than one POINTS section.");
                }
                readPoints(mesh);
                havePoints = true;
            } else if (section == "CELLS") {
                if (!isUnstructuredGrid) {
                    throw std::runtime_error("VTK CELLS sections are only valid for UNSTRUCTURED_GRID.");
                }
                if (haveCells) {
                    throw std::runtime_error("VTK file contains more than one CELLS section.");
                }
                readCells(mesh, sourceCellOutputIndices);
                haveCells = true;
            } else if (section == "CELL_TYPES") {
                if (!isUnstructuredGrid || !haveCells || haveCellTypes) {
                    throw std::runtime_error("VTK CELL_TYPES section is misplaced or duplicated.");
                }
                readCellTypes(mesh);
                haveCellTypes = true;
            } else if (section == "POLYGONS") {
                if (!isPolyData || !havePoints || havePolygons) {
                    throw std::runtime_error("VTK POLYGONS section is misplaced or duplicated.");
                }
                readPolygons(mesh, sourceCellOutputIndices);
                havePolygons = true;
            } else if (section == "VERTICES" || section == "LINES" || section == "TRIANGLE_STRIPS") {
                if (!isPolyData) {
                    throw std::runtime_error("VTK " + section + " section is only valid for POLYDATA.");
                }
                const std::uint64_t count = reader_.unsignedInteger("POLYDATA cell count");
                const std::uint64_t connectivitySize =
                    reader_.unsignedInteger("POLYDATA connectivity size");
                if (count != 0 || connectivitySize != 0) {
                    throw std::runtime_error(
                        "VTK POLYDATA currently supports polygon faces only; " + section +
                        " must be empty.");
                }
            } else if (section == "CELL_DATA") {
                if (!havePoints ||
                    (isUnstructuredGrid && !haveCellTypes) ||
                    (isPolyData && !havePolygons) ||
                    haveCellData) {
                    throw std::runtime_error("VTK CELL_DATA section is misplaced or duplicated.");
                }
                cellDataCount = reader_.unsignedInteger("cell data count");
                if (cellDataCount != sourceCellOutputIndices.size()) {
                    throw std::runtime_error("VTK CELL_DATA count does not match the number of cells.");
                }
                haveCellData = true;
                dataAssociation = DataAssociation::Cell;
            } else if (section == "POINT_DATA") {
                if (!havePoints || havePointData) {
                    throw std::runtime_error("VTK POINT_DATA section is misplaced or duplicated.");
                }
                pointDataCount = reader_.unsignedInteger("point data count");
                if (pointDataCount != mesh.vertices.size()) {
                    throw std::runtime_error("VTK POINT_DATA count does not match the number of points.");
                }
                havePointData = true;
                dataAssociation = DataAssociation::Point;
            } else if (section == "SCALARS") {
                if (dataAssociation == DataAssociation::Cell && haveCellData) {
                    fields.push_back(readIntegerScalar(cellDataCount, sourceCellOutputIndices));
                } else if (dataAssociation == DataAssociation::Point && havePointData) {
                    mesh.pointDataArrays.push_back(readPointScalar(pointDataCount));
                } else {
                    throw std::runtime_error("VTK SCALARS data must be inside POINT_DATA or CELL_DATA.");
                }
            } else if (section == "VECTORS" || section == "NORMALS" || section == "TENSORS") {
                if (dataAssociation != DataAssociation::Point || !havePointData) {
                    throw std::runtime_error("VTK " + section + " arrays are only supported inside POINT_DATA.");
                }
                const std::string name = reader_.require("point array name");
                const std::string dataType = reader_.require("point array data type");
                const bool isTensor = section == "TENSORS";
                mesh.pointDataArrays.push_back(readPointArray(
                    name,
                    dataType,
                    isTensor ? 9 : 3,
                    pointDataCount,
                    isTensor
                        ? PointDataKind::Tensor
                        : (section == "NORMALS" ? PointDataKind::Normal : PointDataKind::Vector)
                ));
            } else if (section == "TEXTURE_COORDINATES") {
                if (dataAssociation != DataAssociation::Point || !havePointData) {
                    throw std::runtime_error("VTK TEXTURE_COORDINATES are only supported inside POINT_DATA.");
                }
                const std::string name = reader_.require("texture coordinate array name");
                const std::uint64_t components = reader_.unsignedInteger("texture coordinate component count");
                const std::string dataType = reader_.require("texture coordinate data type");
                if (components == 0 || components > 3) {
                    throw std::runtime_error("VTK texture coordinate arrays must have one to three components.");
                }
                mesh.pointDataArrays.push_back(readPointArray(
                    name,
                    dataType,
                    components,
                    pointDataCount,
                    PointDataKind::TextureCoordinate
                ));
            } else if (section == "COLOR_SCALARS") {
                if (dataAssociation != DataAssociation::Point || !havePointData) {
                    throw std::runtime_error("VTK COLOR_SCALARS are only supported inside POINT_DATA.");
                }
                const std::string name = reader_.require("color scalar array name");
                const std::uint64_t components = reader_.unsignedInteger("color scalar component count");
                if (components == 0 || components > 4) {
                    throw std::runtime_error("VTK color scalar arrays must have one to four components.");
                }
                mesh.pointDataArrays.push_back(readPointArray(
                    name,
                    "float",
                    components,
                    pointDataCount,
                    PointDataKind::Color
                ));
            } else if (section == "GLOBAL_IDS") {
                if (dataAssociation != DataAssociation::Point || !havePointData) {
                    throw std::runtime_error("VTK GLOBAL_IDS are only supported inside POINT_DATA.");
                }
                const std::string name = reader_.require("global id array name");
                const std::string dataType = reader_.require("global id data type");
                mesh.pointDataArrays.push_back(readPointArray(
                    name,
                    dataType,
                    1,
                    pointDataCount,
                    PointDataKind::GlobalIds
                ));
            } else if (section == "FIELD") {
                if (dataAssociation != DataAssociation::Point || !havePointData) {
                    throw std::runtime_error("VTK FIELD arrays are only supported inside POINT_DATA.");
                }
                readPointFieldArrays(pointDataCount, mesh);
            } else {
                if (dataAssociation == DataAssociation::Point) {
                    throw std::runtime_error(
                        "Unsupported VTK POINT_DATA array '" + section +
                        "'; this numeric attribute type is not supported."
                    );
                }
                throw std::runtime_error("Unsupported VTK section '" + section +
                    "'. This importer currently accepts geometry and scalar data only.");
            }
        }

        if (!havePoints ||
            (isUnstructuredGrid && (!haveCells || !haveCellTypes)) ||
            (isPolyData && !havePolygons)) {
            throw std::runtime_error(
                isUnstructuredGrid
                    ? "VTK UNSTRUCTURED_GRID must contain POINTS, CELLS, and CELL_TYPES."
                    : "VTK POLYDATA must contain POINTS and POLYGONS."
            );
        }

        addRegions(mesh, fields);
        GeologicalModel model;
        model.name = title_.empty() ? path_.stem().u8string() : title_;
        model.properties.emplace("source_format", std::string("legacy_vtk_ascii"));
        model.properties.emplace("source_file_name", path_.filename().u8string());
        model.properties.emplace("source_title", title_);
        mesh.properties.emplace("source_dataset", datasetType);
        model.meshes.push_back(std::move(mesh));
        validateModel(model);
        return model;
    }

private:
    void readPoints(Mesh& mesh) {
        const std::uint64_t count = reader_.unsignedInteger("point count");
        const std::string dataType = lower(reader_.require("point data type"));
        if (dataType != "float" && dataType != "double") {
            throw std::runtime_error("VTK POINTS must use float or double coordinates.");
        }

        for (std::uint64_t index = 0; index < count; ++index) {
            mesh.vertices.push_back({
                reader_.real("point x coordinate"),
                reader_.real("point y coordinate"),
                reader_.real("point z coordinate")
            });
        }
    }

    void readCells(
        Mesh& mesh,
        std::vector<std::vector<std::uint64_t>>& sourceCellOutputIndices) {
        const std::uint64_t count = reader_.unsignedInteger("cell count");
        const std::uint64_t declaredConnectivitySize = reader_.unsignedInteger("CELLS connectivity size");
        std::uint64_t actualConnectivitySize = 0;

        for (std::uint64_t cellIndex = 0; cellIndex < count; ++cellIndex) {
            const std::uint64_t vertexCount = reader_.unsignedInteger("cell vertex count");
            if (vertexCount == 0 || vertexCount >= std::numeric_limits<std::uint64_t>::max() - actualConnectivitySize) {
                throw std::runtime_error("VTK cell connectivity size is invalid.");
            }
            actualConnectivitySize += vertexCount + 1;

            Cell cell;
            for (std::uint64_t vertexIndex = 0; vertexIndex < vertexCount; ++vertexIndex) {
                cell.vertexIndices.push_back(reader_.unsignedInteger("cell vertex index"));
            }
            mesh.cells.push_back(std::move(cell));
            sourceCellOutputIndices.push_back({
                static_cast<std::uint64_t>(mesh.cells.size() - 1)
            });
        }

        if (actualConnectivitySize != declaredConnectivitySize) {
            throw std::runtime_error("VTK CELLS connectivity size does not match its header.");
        }
    }

    void readPolygons(
        Mesh& mesh,
        std::vector<std::vector<std::uint64_t>>& sourceCellOutputIndices) {
        const std::uint64_t count = reader_.unsignedInteger("polygon count");
        const std::uint64_t declaredConnectivitySize =
            reader_.unsignedInteger("POLYGONS connectivity size");
        std::uint64_t actualConnectivitySize = 0;

        for (std::uint64_t polygonIndex = 0; polygonIndex < count; ++polygonIndex) {
            const std::uint64_t vertexCount = reader_.unsignedInteger("polygon vertex count");
            if (vertexCount < 3 ||
                vertexCount >= std::numeric_limits<std::uint64_t>::max() - actualConnectivitySize) {
                throw std::runtime_error("VTK polygon connectivity is invalid.");
            }
            actualConnectivitySize += vertexCount + 1;

            std::vector<std::uint64_t> polygon;
            polygon.reserve(static_cast<std::size_t>(vertexCount));
            for (std::uint64_t vertexIndex = 0; vertexIndex < vertexCount; ++vertexIndex) {
                const std::uint64_t index = reader_.unsignedInteger("polygon vertex index");
                if (index >= mesh.vertices.size()) {
                    throw std::runtime_error("VTK polygon references a point outside the POINTS array.");
                }
                polygon.push_back(index);
            }

            std::vector<std::uint64_t> outputCellIndices;
            if (vertexCount == 3 || vertexCount == 4) {
                Cell cell;
                cell.type = vertexCount == 3 ? CellType::Triangle : CellType::Quadrilateral;
                cell.vertexIndices = std::move(polygon);
                mesh.cells.push_back(std::move(cell));
                outputCellIndices.push_back(static_cast<std::uint64_t>(mesh.cells.size() - 1));
            } else {
                outputCellIndices.reserve(static_cast<std::size_t>(vertexCount - 2));
                for (std::size_t vertexIndex = 1; vertexIndex + 1 < polygon.size(); ++vertexIndex) {
                    Cell triangle;
                    triangle.type = CellType::Triangle;
                    triangle.vertexIndices = {
                        polygon[0],
                        polygon[vertexIndex],
                        polygon[vertexIndex + 1]
                    };
                    mesh.cells.push_back(std::move(triangle));
                    outputCellIndices.push_back(static_cast<std::uint64_t>(mesh.cells.size() - 1));
                }
            }
            sourceCellOutputIndices.push_back(std::move(outputCellIndices));
        }

        if (actualConnectivitySize != declaredConnectivitySize) {
            throw std::runtime_error("VTK POLYGONS connectivity size does not match its header.");
        }
    }

    void readCellTypes(Mesh& mesh) {
        const std::uint64_t count = reader_.unsignedInteger("cell type count");
        if (count != mesh.cells.size()) {
            throw std::runtime_error("VTK CELL_TYPES count does not match the number of cells.");
        }

        for (Cell& cell : mesh.cells) {
            const std::int64_t type = reader_.signedInteger("cell type");
            if (type < std::numeric_limits<int>::min() || type > std::numeric_limits<int>::max()) {
                throw std::runtime_error("VTK cell type is out of range.");
            }
            cell.type = vtkCellType(static_cast<int>(type));
        }
    }

    ScalarField readIntegerScalar(
        std::uint64_t count,
        const std::vector<std::vector<std::uint64_t>>& sourceCellOutputIndices) {
        ScalarField field;
        field.name = reader_.require("SCALARS name");
        const std::string dataType = reader_.require("SCALARS data type");
        if (!isSignedIntegerType(dataType) && !isUnsignedIntegerType(dataType)) {
            throw std::runtime_error("VTK scalar field '" + field.name +
                "' is not an integer type and cannot be converted to regions.");
        }

        const std::string componentsOrLookup = reader_.require("SCALARS component count or LOOKUP_TABLE");
        if (componentsOrLookup != "LOOKUP_TABLE") {
            std::uint64_t componentCount = 0;
            const auto result = std::from_chars(
                componentsOrLookup.data(),
                componentsOrLookup.data() + componentsOrLookup.size(),
                componentCount
            );
            if (result.ec != std::errc() ||
                result.ptr != componentsOrLookup.data() + componentsOrLookup.size() ||
                componentCount != 1) {
                throw std::runtime_error("VTK scalar field '" + field.name +
                    "' must have exactly one component.");
            }
            reader_.expect("LOOKUP_TABLE");
        }
        reader_.require("lookup table name");

        for (std::uint64_t index = 0; index < count; ++index) {
            std::int64_t value = 0;
            if (isUnsignedIntegerType(dataType)) {
                const std::uint64_t unsignedValue = reader_.unsignedInteger("scalar value");
                if (unsignedValue > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
                    throw std::runtime_error("VTK scalar field '" + field.name +
                        "' contains a value outside the supported signed 64-bit range.");
                }
                value = static_cast<std::int64_t>(unsignedValue);
            } else {
                value = reader_.signedInteger("scalar value");
            }
            for (const std::uint64_t outputCellIndex :
                sourceCellOutputIndices[static_cast<std::size_t>(index)]) {
                field.values.push_back(value);
            }
        }
        return field;
    }

    PointDataArray readPointScalar(std::uint64_t pointCount) {
        const std::string name = reader_.require("POINT_DATA SCALARS name");
        const std::string dataType = reader_.require("POINT_DATA SCALARS data type");
        const std::string componentsOrLookup =
            reader_.require("POINT_DATA SCALARS component count or LOOKUP_TABLE");
        std::uint64_t componentCount = 1;
        if (componentsOrLookup != "LOOKUP_TABLE") {
            const auto result = std::from_chars(
                componentsOrLookup.data(),
                componentsOrLookup.data() + componentsOrLookup.size(),
                componentCount
            );
            if (result.ec != std::errc() ||
                result.ptr != componentsOrLookup.data() + componentsOrLookup.size() ||
                componentCount == 0) {
                throw std::runtime_error(
                    "VTK point scalar '" + name + "' has an invalid component count.");
            }
            reader_.expect("LOOKUP_TABLE");
        }
        reader_.require("lookup table name");

        return readPointArray(
            name,
            dataType,
            componentCount,
            pointCount,
            PointDataKind::Scalar
        );
    }

    PointDataArray readPointArray(
        std::string name,
        const std::string& dataType,
        std::uint64_t componentCount,
        std::uint64_t tupleCount,
        PointDataKind kind) {
        const bool integerValues = isSignedIntegerType(dataType) || isUnsignedIntegerType(dataType);
        if (!integerValues && !isFloatingPointType(dataType)) {
            throw std::runtime_error("VTK point array '" + name + "' has an unsupported data type.");
        }
        if (componentCount > std::numeric_limits<std::size_t>::max() ||
            (tupleCount != 0 &&
                componentCount > std::numeric_limits<std::uint64_t>::max() / tupleCount)) {
            throw std::runtime_error("VTK point array '" + name + "' is too large to import.");
        }
        const std::uint64_t valueCount = tupleCount * componentCount;
        if (valueCount > std::numeric_limits<std::size_t>::max()) {
            throw std::runtime_error("VTK point array '" + name + "' is too large to import.");
        }

        PointDataArray array;
        array.name = std::move(name);
        array.componentCount = static_cast<std::size_t>(componentCount);
        array.kind = kind;
        array.values.reserve(static_cast<std::size_t>(valueCount));

        for (std::uint64_t valueIndex = 0; valueIndex < valueCount; ++valueIndex) {
            if (isUnsignedIntegerType(dataType)) {
                const std::uint64_t value = reader_.unsignedInteger("point scalar value");
                if (value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
                    throw std::runtime_error("VTK point array '" + array.name +
                        "' contains a value outside the supported signed 64-bit range.");
                }
                array.values.emplace_back(static_cast<std::int64_t>(value));
            } else if (isSignedIntegerType(dataType)) {
                array.values.emplace_back(reader_.signedInteger("point scalar value"));
            } else {
                array.values.emplace_back(reader_.real("point scalar value"));
            }
        }
        return array;
    }

    void readPointFieldArrays(std::uint64_t pointCount, Mesh& mesh) {
        reader_.require("FIELD name");
        const std::uint64_t arrayCount = reader_.unsignedInteger("FIELD array count");
        for (std::uint64_t arrayIndex = 0; arrayIndex < arrayCount; ++arrayIndex) {
            const std::string name = reader_.require("FIELD array name");
            const std::uint64_t componentCount = reader_.unsignedInteger("FIELD component count");
            const std::uint64_t tupleCount = reader_.unsignedInteger("FIELD tuple count");
            const std::string dataType = reader_.require("FIELD data type");
            if (tupleCount != pointCount) {
                throw std::runtime_error(
                    "VTK point FIELD array '" + name + "' does not have one tuple per point.");
            }
            mesh.pointDataArrays.push_back(readPointArray(
                name,
                dataType,
                componentCount,
                tupleCount,
                PointDataKind::Field
            ));
        }
    }

    void addRegions(Mesh& mesh, const std::vector<ScalarField>& fields) const {
        constexpr std::size_t maxValuesPerField = 65536;
        for (const ScalarField& field : fields) {
            std::map<std::int64_t, std::vector<std::uint64_t>> cellGroups;
            for (std::size_t cellIndex = 0; cellIndex < field.values.size(); ++cellIndex) {
                cellGroups[field.values[cellIndex]].push_back(static_cast<std::uint64_t>(cellIndex));
                if (cellGroups.size() > maxValuesPerField) {
                    throw std::runtime_error("VTK scalar field '" + field.name +
                        "' has too many distinct values to convert safely into regions.");
                }
            }

            for (auto& group : cellGroups) {
                Region region;
                region.name = field.name + "=" + std::to_string(group.first);
                region.cellIndices = std::move(group.second);
                region.properties.emplace("source_field", field.name);
                region.properties.emplace("source_value", group.first);
                mesh.regions.push_back(std::move(region));
            }
        }
    }

    const std::filesystem::path& path_;
    std::istream& stream_;
    TokenReader reader_;
    std::string title_;
};

}

GeologicalModel importLegacyVtkAscii(const std::filesystem::path& path) {
    if (path.empty()) {
        throw std::invalid_argument("A VTK file path is required.");
    }

    std::ifstream file(path);
    if (!file) {
        throw std::runtime_error("Unable to open VTK file '" + path.u8string() + "'.");
    }

    std::string signature;
    std::string title;
    std::string encoding;
    if (!std::getline(file, signature) || !std::getline(file, title) || !std::getline(file, encoding)) {
        throw std::runtime_error("VTK file header is incomplete.");
    }
    if (signature.rfind("# vtk DataFile Version", 0) != 0) {
        throw std::runtime_error("File does not have a legacy VTK header.");
    }
    encoding = lower(trim(encoding));
    if (encoding != "ascii") {
        throw std::runtime_error("Only ASCII legacy VTK files can be imported.");
    }

    VtkAsciiParser parser(path, file, trim(title));
    return parser.parse();
}

}
