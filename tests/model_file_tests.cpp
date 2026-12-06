#include "viewer/geology/model.hpp"

#include <sqlite3.h>

#include <chrono>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {

using namespace viewer::geology;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

GeologicalModel sampleModel() {
    Mesh mesh;
    mesh.name = "main mesh";
    mesh.properties.emplace("length_unit", std::string("m"));
    mesh.vertices = {
        {0.0, 0.0, 0.0},
        {1.0, 0.0, 0.0},
        {1.0, 1.0, 0.0},
        {0.0, 1.0, 0.0},
        {0.0, 0.0, 1.0},
        {1.0, 0.0, 1.0},
        {1.0, 1.0, 1.0},
        {0.0, 1.0, 1.0}
    };
    mesh.pointDataArrays = {
        {"elevation", 1, {
            0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0
        }},
        {"classification", 1, {
            std::int64_t(1), std::int64_t(1), std::int64_t(2), std::int64_t(2),
            std::int64_t(3), std::int64_t(3), std::int64_t(4), std::int64_t(4)
        }},
        {"offset", 2, {
            0.0, 1.0, 1.0, 2.0, 2.0, 3.0, 3.0, 4.0,
            4.0, 5.0, 5.0, 6.0, 6.0, 7.0, 7.0, 8.0
        }}
    };
    mesh.cells = {
        {CellType::Triangle, {0, 1, 2}},
        {CellType::Quadrilateral, {0, 1, 2, 3}},
        {CellType::Tetrahedron, {0, 1, 2, 4}},
        {CellType::Hexahedron, {0, 1, 2, 3, 4, 5, 6, 7}},
        {CellType::Wedge, {0, 1, 2, 4, 5, 6}},
        {CellType::Pyramid, {0, 1, 2, 3, 4}}
    };

    Region lithology;
    lithology.name = "granite";
    lithology.cellIndices = {2, 4};
    lithology.properties.emplace("density", 2670.5);
    lithology.properties.emplace("is_active", true);
    lithology.properties.emplace("source", std::string("survey A"));

    Region simulation;
    simulation.name = "simulation domain";
    simulation.cellIndices = {4, 5};
    simulation.properties.emplace("material_id", std::int64_t(12));
    mesh.regions = {lithology, simulation};

    Mesh surface;
    surface.name = "surface";
    surface.vertices = {
        {0.0, 0.0, 0.0},
        {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0}
    };
    surface.cells = {{CellType::Triangle, {0, 1, 2}}};
    Region surfaceRegion;
    surfaceRegion.name = "surface cover";
    surfaceRegion.cellIndices = {0};
    surfaceRegion.properties.emplace("class", std::string("outcrop"));
    surface.regions = {surfaceRegion};

    GeologicalModel model;
    model.name = "Test model";
    model.properties.emplace("crs", std::string("EPSG:32631"));
    model.properties.emplace("revision", std::int64_t(3));
    model.meshes = {mesh, surface};
    return model;
}

class TemporaryFile {
public:
    TemporaryFile() {
        const auto timestamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        path_ = std::filesystem::current_path() /
            ("viewer_model_file_test_" + std::to_string(timestamp) + ".vgeo");
    }

    ~TemporaryFile() {
        std::error_code error;
        std::filesystem::remove(path_, error);
    }

    const std::filesystem::path& path() const noexcept {
        return path_;
    }

private:
    std::filesystem::path path_;
};

void testRoundTrip(const std::filesystem::path& path) {
    const GeologicalModel expected = sampleModel();
    ModelFile::save(path, expected);
    const GeologicalModel actual = ModelFile::load(path);

    require(actual.name == expected.name, "Model name did not survive round-trip.");
    require(actual.properties == expected.properties, "Model properties did not survive round-trip.");
    require(actual.meshes.size() == 2, "Mesh count did not survive round-trip.");
    require(actual.meshes[0].vertices.size() == 8, "Vertex count did not survive round-trip.");
    require(actual.meshes[0].cells.size() == 6, "Cell count did not survive round-trip.");
    require(actual.meshes[0].pointDataArrays.size() == 3,
        "Point data array count did not survive round-trip.");
    require(actual.meshes[0].pointDataArrays[0].name == "elevation" &&
            actual.meshes[0].pointDataArrays[0].values == expected.meshes[0].pointDataArrays[0].values,
        "Real point data values did not survive round-trip.");
    require(actual.meshes[0].pointDataArrays[1].values == expected.meshes[0].pointDataArrays[1].values,
        "Integer point data values did not survive round-trip.");
    require(actual.meshes[0].pointDataArrays[2].componentCount == 2 &&
            actual.meshes[0].pointDataArrays[2].values == expected.meshes[0].pointDataArrays[2].values,
        "Multi-component point data values did not survive round-trip.");
    for (std::size_t i = 0; i < expected.meshes[0].cells.size(); ++i) {
        require(actual.meshes[0].cells[i].type == expected.meshes[0].cells[i].type,
            "Cell type did not survive round-trip.");
        require(actual.meshes[0].cells[i].vertexIndices == expected.meshes[0].cells[i].vertexIndices,
            "Cell connectivity did not survive round-trip.");
    }
    require(actual.meshes[0].regions.size() == 2, "Region count did not survive round-trip.");
    require(actual.meshes[0].regions[0].cellIndices == std::vector<std::uint64_t>({2, 4}),
        "Region membership did not survive round-trip.");
    require(actual.meshes[0].regions[0].properties == expected.meshes[0].regions[0].properties,
        "Region properties did not survive round-trip.");
    require(actual.meshes[1].regions.size() == 1, "Second mesh region did not survive round-trip.");
    require(actual.meshes[1].regions[0].properties == expected.meshes[1].regions[0].properties,
        "Region properties were not scoped to their mesh.");

    GeologicalModel replacement = expected;
    replacement.name = "Replacement model";
    replacement.meshes.resize(1);
    ModelFile::save(path, replacement);
    const GeologicalModel overwritten = ModelFile::load(path);
    require(overwritten.name == replacement.name, "Existing VGEO model was not replaced.");
    require(overwritten.meshes.size() == 1, "Old meshes remained after replacing a VGEO model.");
}

void testReadVersionOneFile(const std::filesystem::path& path) {
    GeologicalModel legacyModel = sampleModel();
    legacyModel.meshes[0].pointDataArrays.clear();
    ModelFile::save(path, legacyModel);

    sqlite3* database = nullptr;
    require(sqlite3_open(path.u8string().c_str(), &database) == SQLITE_OK,
        "Unable to open model database for schema compatibility test.");
    const int result = sqlite3_exec(
        database,
        "DROP TABLE point_data_arrays; PRAGMA user_version = 1",
        nullptr,
        nullptr,
        nullptr
    );
    sqlite3_close(database);
    require(result == SQLITE_OK, "Unable to create a schema version 1 test file.");

    const GeologicalModel loaded = ModelFile::load(path);
    require(loaded.meshes.front().pointDataArrays.empty(),
        "Schema version 1 model data was not read compatibly.");
}

void testInvalidConnectivity() {
    GeologicalModel model = sampleModel();
    model.meshes[0].cells[0].vertexIndices[0] = 100;
    bool rejected = false;
    try {
        validateModel(model);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    require(rejected, "Out-of-range cell connectivity was not rejected.");
}

void testRejectInvalidModelData() {
    GeologicalModel nonFiniteCoordinate = sampleModel();
    nonFiniteCoordinate.meshes[0].vertices[0].x =
        std::numeric_limits<double>::quiet_NaN();

    bool rejectedNonFiniteCoordinate = false;
    try {
        validateModel(nonFiniteCoordinate);
    } catch (const std::invalid_argument&) {
        rejectedNonFiniteCoordinate = true;
    }
    require(rejectedNonFiniteCoordinate, "Non-finite mesh coordinates were not rejected.");

    GeologicalModel repeatedVertex = sampleModel();
    repeatedVertex.meshes[0].cells[0].vertexIndices = {0, 0, 2};
    bool rejectedRepeatedVertex = false;
    try {
        validateModel(repeatedVertex);
    } catch (const std::invalid_argument&) {
        rejectedRepeatedVertex = true;
    }
    require(rejectedRepeatedVertex, "Cells with repeated vertices were not rejected.");

    GeologicalModel repeatedRegionCell = sampleModel();
    repeatedRegionCell.meshes[0].regions[0].cellIndices = {2, 2};
    bool rejectedRepeatedRegionCell = false;
    try {
        validateModel(repeatedRegionCell);
    } catch (const std::invalid_argument&) {
        rejectedRepeatedRegionCell = true;
    }
    require(rejectedRepeatedRegionCell, "Regions with repeated cells were not rejected.");
}

void testUnsupportedVersion(const std::filesystem::path& path) {
    sqlite3* database = nullptr;
    require(sqlite3_open(path.u8string().c_str(), &database) == SQLITE_OK,
        "Unable to open model database for version test.");
    const int result = sqlite3_exec(database, "PRAGMA user_version = 999", nullptr, nullptr, nullptr);
    sqlite3_close(database);
    require(result == SQLITE_OK, "Unable to set unsupported schema version.");

    bool rejected = false;
    try {
        ModelFile::load(path);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "Unsupported schema version was not rejected.");
}

}

int main() {
    try {
        TemporaryFile temporaryFile;
        testRoundTrip(temporaryFile.path());
        testReadVersionOneFile(temporaryFile.path());
        testInvalidConnectivity();
        testRejectInvalidModelData();
        testUnsupportedVersion(temporaryFile.path());
    } catch (const std::exception& error) {
        std::cerr << "Model file test failed: " << error.what() << '\n';
        return 1;
    }

    std::cout << "Model file tests passed.\n";
    return 0;
}
