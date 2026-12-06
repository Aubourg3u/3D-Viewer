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

class VtkAsciiParser {
public:
    VtkAsciiParser(const std::filesystem::path& path, std::istream& stream, std::string title)
        : path_(path), stream_(stream), reader_(stream), title_(std::move(title)) {}

    GeologicalModel parse() {
        reader_.expect("DATASET");
        const std::string datasetType = reader_.require("dataset type");
        if (datasetType != "UNSTRUCTURED_GRID") {
            throw std::runtime_error("Unsupported legacy VTK dataset '" + datasetType +
                "'; only UNSTRUCTURED_GRID is currently supported.");
        }

        bool havePoints = false;
        bool haveCells = false;
        bool haveCellTypes = false;
        bool haveCellData = false;
        std::uint64_t cellDataCount = 0;
        Mesh mesh;
        mesh.name = path_.stem().u8string();
        std::vector<ScalarField> fields;

        std::string section;
        while (reader_.next(section)) {
            if (section == "POINTS") {
                if (havePoints) {
                    throw std::runtime_error("VTK file contains more than one POINTS section.");
                }
                readPoints(mesh);
                havePoints = true;
            } else if (section == "CELLS") {
                if (haveCells) {
                    throw std::runtime_error("VTK file contains more than one CELLS section.");
                }
                readCells(mesh);
                haveCells = true;
            } else if (section == "CELL_TYPES") {
                if (!haveCells || haveCellTypes) {
                    throw std::runtime_error("VTK CELL_TYPES section is misplaced or duplicated.");
                }
                readCellTypes(mesh);
                haveCellTypes = true;
            } else if (section == "CELL_DATA") {
                if (!haveCellTypes || haveCellData) {
                    throw std::runtime_error("VTK CELL_DATA section is misplaced or duplicated.");
                }
                cellDataCount = reader_.unsignedInteger("cell data count");
                if (cellDataCount != mesh.cells.size()) {
                    throw std::runtime_error("VTK CELL_DATA count does not match the number of cells.");
                }
                haveCellData = true;
            } else if (section == "SCALARS") {
                if (!haveCellData) {
                    throw std::runtime_error("VTK SCALARS data is only supported inside CELL_DATA.");
                }
                fields.push_back(readIntegerScalar(cellDataCount));
            } else if (section == "POINT_DATA") {
                throw std::runtime_error("VTK POINT_DATA arrays are not supported by this importer yet.");
            } else {
                throw std::runtime_error("Unsupported VTK section '" + section +
                    "'. This importer currently accepts geometry and integer CELL_DATA SCALARS only.");
            }
        }

        if (!havePoints || !haveCells || !haveCellTypes) {
            throw std::runtime_error("VTK UNSTRUCTURED_GRID must contain POINTS, CELLS, and CELL_TYPES.");
        }

        addRegions(mesh, fields);
        GeologicalModel model;
        model.name = title_.empty() ? path_.stem().u8string() : title_;
        model.properties.emplace("source_format", std::string("legacy_vtk_ascii"));
        model.properties.emplace("source_file_name", path_.filename().u8string());
        model.properties.emplace("source_title", title_);
        mesh.properties.emplace("source_dataset", std::string("UNSTRUCTURED_GRID"));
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

    void readCells(Mesh& mesh) {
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
        }

        if (actualConnectivitySize != declaredConnectivitySize) {
            throw std::runtime_error("VTK CELLS connectivity size does not match its header.");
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

    ScalarField readIntegerScalar(std::uint64_t count) {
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
            if (isUnsignedIntegerType(dataType)) {
                const std::uint64_t value = reader_.unsignedInteger("scalar value");
                if (value > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
                    throw std::runtime_error("VTK scalar field '" + field.name +
                        "' contains a value outside the supported signed 64-bit range.");
                }
                field.values.push_back(static_cast<std::int64_t>(value));
            } else {
                field.values.push_back(reader_.signedInteger("scalar value"));
            }
        }
        return field;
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
