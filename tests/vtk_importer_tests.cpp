#include "viewer/geology/model.hpp"
#include "viewer/geology/vtk_importer.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace viewer::geology;

void require(bool condition, const char* message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

class TemporaryFiles {
public:
    TemporaryFiles() {
        const auto timestamp = std::chrono::high_resolution_clock::now().time_since_epoch().count();
        basePath_ = std::filesystem::current_path() /
            ("viewer_vtk_import_test_" + std::to_string(timestamp));
    }

    ~TemporaryFiles() {
        std::error_code error;
        std::filesystem::remove(vtkPath(), error);
        std::filesystem::remove(vgeoPath(), error);
    }

    std::filesystem::path vtkPath() const {
        std::filesystem::path path = basePath_;
        path.replace_extension(".vtk");
        return path;
    }

    std::filesystem::path vgeoPath() const {
        std::filesystem::path path = basePath_;
        path.replace_extension(".vgeo");
        return path;
    }

private:
    std::filesystem::path basePath_;
};

std::string validVtkFile() {
    return
        "# vtk DataFile Version 3.0\n"
        "Geology test model\n"
        "ASCII\n"
        "DATASET UNSTRUCTURED_GRID\n"
        "POINTS 8 double\n"
        "0 0 0\n"
        "1 0 0\n"
        "1 1 0\n"
        "0 1 0\n"
        "0 0 1\n"
        "1 0 1\n"
        "1 1 1\n"
        "0 1 1\n"
        "CELLS 6 36\n"
        "3 0 1 2\n"
        "4 0 1 2 3\n"
        "4 0 1 2 4\n"
        "8 0 1 2 3 4 5 6 7\n"
        "6 0 1 2 4 5 6\n"
        "5 0 1 2 3 4\n"
        "CELL_TYPES 6\n"
        "5 9 10 12 13 14\n"
        "CELL_DATA 6\n"
        "SCALARS lithology int 1\n"
        "LOOKUP_TABLE default\n"
        "2 2 5 5 2 8\n";
}

void writeFile(const std::filesystem::path& path, const std::string& contents) {
    std::ofstream file(path);
    if (!file || !(file << contents)) {
        throw std::runtime_error("Unable to create VTK test input.");
    }
}

void testImportAndSave(const TemporaryFiles& files) {
    writeFile(files.vtkPath(), validVtkFile());
    const GeologicalModel model = importLegacyVtkAscii(files.vtkPath());

    require(model.name == "Geology test model", "VTK title was not imported as the model name.");
    require(model.meshes.size() == 1, "VTK mesh count is incorrect.");
    const Mesh& mesh = model.meshes.front();
    require(mesh.vertices.size() == 8, "VTK point count is incorrect.");
    require(mesh.cells.size() == 6, "VTK cell count is incorrect.");
    require(mesh.cells[0].type == CellType::Triangle, "VTK triangle was not mapped.");
    require(mesh.cells[1].type == CellType::Quadrilateral, "VTK quad was not mapped.");
    require(mesh.cells[2].type == CellType::Tetrahedron, "VTK tetrahedron was not mapped.");
    require(mesh.cells[3].type == CellType::Hexahedron, "VTK hexahedron was not mapped.");
    require(mesh.cells[4].type == CellType::Wedge, "VTK wedge was not mapped.");
    require(mesh.cells[5].type == CellType::Pyramid, "VTK pyramid was not mapped.");
    require(mesh.regions.size() == 3, "Integer VTK labels were not converted to regions.");
    require(mesh.regions[0].name == "lithology=2", "Region name does not include its label.");
    require(mesh.regions[0].cellIndices == std::vector<std::uint64_t>({0, 1, 4}),
        "VTK region membership is incorrect.");
    require(std::get<std::int64_t>(mesh.regions[0].properties.at("source_value")) == 2,
        "VTK region label metadata was not preserved.");

    ModelFile::save(files.vgeoPath(), model);
    const GeologicalModel reloaded = ModelFile::load(files.vgeoPath());
    require(reloaded.meshes.front().regions.size() == 3,
        "Converted VGEO file did not preserve regions.");
}

void testImportPolyDataPolygons(const TemporaryFiles& files) {
    writeFile(files.vtkPath(),
        "# vtk DataFile Version 3.0\n"
        "Polygon surface\n"
        "ASCII\n"
        "DATASET POLYDATA\n"
        "POINTS 5 double\n"
        "0 0 0\n"
        "1 0 0\n"
        "1 1 0\n"
        "0 1 0\n"
        "-1 0 0\n"
        "POLYGONS 2 10\n"
        "3 0 1 2\n"
        "5 0 1 2 3 4\n"
        "CELL_DATA 2\n"
        "SCALARS formation int 1\n"
        "LOOKUP_TABLE default\n"
        "7 9\n"
        "POINT_DATA 5\n"
        "SCALARS elevation float 1\n"
        "LOOKUP_TABLE default\n"
        "0 1 2 3 4\n"
        "SCALARS offset int 2\n"
        "LOOKUP_TABLE default\n"
        "0 1 1 2 2 3 3 4 4 5\n"
        "VECTORS gradient float\n"
        "1 0 0 0 1 0 0 0 1 1 1 0 0 1 1\n"
        "FIELD attributes 1\n"
        "direction 2 5 double\n"
        "0 1 1 2 2 3 3 4 4 5\n");

    const GeologicalModel model = importLegacyVtkAscii(files.vtkPath());
    require(model.meshes.size() == 1, "VTK POLYDATA mesh count is incorrect.");
    const Mesh& mesh = model.meshes.front();
    require(mesh.cells.size() == 4, "VTK POLYDATA polygons were not triangulated correctly.");
    require(mesh.cells[0].type == CellType::Triangle, "VTK POLYDATA triangle was not mapped.");
    require(mesh.cells[1].type == CellType::Triangle &&
            mesh.cells[2].type == CellType::Triangle &&
            mesh.cells[3].type == CellType::Triangle,
        "VTK POLYDATA polygon was not triangulated as a fan.");
    require(mesh.regions.size() == 2, "VTK POLYDATA cell data was not converted to regions.");
    require(mesh.regions[0].cellIndices == std::vector<std::uint64_t>({0}),
        "VTK POLYDATA triangle region membership is incorrect.");
    require(mesh.regions[1].cellIndices == std::vector<std::uint64_t>({1, 2, 3}),
        "VTK POLYDATA polygon data was not applied to each generated triangle.");
    require(std::get<std::string>(mesh.properties.at("source_dataset")) == "POLYDATA",
        "VTK POLYDATA source dataset metadata was not preserved.");
    require(mesh.pointDataArrays.size() == 4, "VTK point data arrays were not imported.");
    require(mesh.pointDataArrays[0].name == "elevation" &&
            mesh.pointDataArrays[0].values.size() == 5 &&
            std::get<double>(mesh.pointDataArrays[0].values[4]) == 4.0,
        "VTK real point scalar values were not preserved.");
    require(mesh.pointDataArrays[1].name == "offset" &&
            mesh.pointDataArrays[1].componentCount == 2 &&
            std::get<std::int64_t>(mesh.pointDataArrays[1].values[9]) == 5,
        "VTK multi-component integer point scalar values were not preserved.");
    require(mesh.pointDataArrays[2].kind == PointDataKind::Vector &&
            mesh.pointDataArrays[2].componentCount == 3 &&
            std::get<double>(mesh.pointDataArrays[2].values[14]) == 1.0,
        "VTK point vectors were not preserved.");
    require(mesh.pointDataArrays[3].kind == PointDataKind::Field &&
            mesh.pointDataArrays[3].componentCount == 2 &&
            std::get<double>(mesh.pointDataArrays[3].values[9]) == 5.0,
        "VTK point FIELD arrays were not preserved.");

    ModelFile::save(files.vgeoPath(), model);
    const GeologicalModel reloaded = ModelFile::load(files.vgeoPath());
    require(reloaded.meshes.front().pointDataArrays.size() == mesh.pointDataArrays.size() &&
            reloaded.meshes.front().pointDataArrays[1].values == mesh.pointDataArrays[1].values &&
            reloaded.meshes.front().pointDataArrays[2].kind == PointDataKind::Vector,
        "VTK point data did not survive conversion to VGEO.");
}

void testRejectUnsupportedDataset(const TemporaryFiles& files) {
    writeFile(files.vtkPath(),
        "# vtk DataFile Version 3.0\n"
        "Unsupported surface dataset\n"
        "ASCII\n"
        "DATASET STRUCTURED_GRID\n");

    bool rejected = false;
    try {
        importLegacyVtkAscii(files.vtkPath());
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "Unsupported VTK dataset was not rejected.");
}

void testRejectNonIntegerCellData(const TemporaryFiles& files) {
    std::string contents = validVtkFile();
    const std::string integerField = "SCALARS lithology int 1";
    const std::size_t fieldPosition = contents.find(integerField);
    require(fieldPosition != std::string::npos, "VTK test scalar field is missing.");
    contents.replace(fieldPosition, integerField.size(), "SCALARS density float 1");
    writeFile(files.vtkPath(), contents);

    bool rejected = false;
    try {
        importLegacyVtkAscii(files.vtkPath());
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "Non-integer VTK cell data was silently discarded.");
}

}

int main() {
    try {
        TemporaryFiles files;
        testImportAndSave(files);
        testImportPolyDataPolygons(files);
        testRejectUnsupportedDataset(files);
        testRejectNonIntegerCellData(files);
    } catch (const std::exception& error) {
        std::cerr << "VTK importer test failed: " << error.what() << '\n';
        return 1;
    }

    std::cout << "VTK importer tests passed.\n";
    return 0;
}
