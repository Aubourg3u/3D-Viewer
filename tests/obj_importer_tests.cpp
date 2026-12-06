#include "viewer/geology/model.hpp"
#include "viewer/geology/obj_importer.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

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
            ("viewer_obj_import_test_" + std::to_string(timestamp));
    }

    ~TemporaryFiles() {
        std::error_code error;
        std::filesystem::remove(objPath(), error);
        std::filesystem::remove(vgeoPath(), error);
    }

    std::filesystem::path objPath() const {
        std::filesystem::path path = basePath_;
        path.replace_extension(".obj");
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

std::string validObjFile() {
    return
        "# Wavefront OBJ geology fixture\n"
        "mtllib geology.mtl\n"
        "o Outcrop\n"
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 1 1 0\n"
        "v 0 1 0\n"
        "v 0.5 0.5 1\n"
        "vt 0 0\n"
        "vt 1 0\n"
        "vt 1 1\n"
        "vt 0 1\n"
        "vn 0 0 1\n"
        "g Granite\n"
        "usemtl GraniteMat\n"
        "f 1/1/1 2/2/1 3/3/1 4/4/1\n"
        "g Cover\n"
        "usemtl CoverMat\n"
        "f -5//1 -4//1 -3//1 -2//1 -1//1\n";
}

void writeFile(const std::filesystem::path& path, const std::string& contents) {
    std::ofstream file(path);
    if (!file || !(file << contents)) {
        throw std::runtime_error("Unable to create OBJ test input.");
    }
}

const Region& findRegion(const Mesh& mesh, const std::string& name) {
    for (const Region& region : mesh.regions) {
        if (region.name == name) {
            return region;
        }
    }
    throw std::runtime_error("Expected OBJ region was not created: " + name);
}

void testImportAndSave(const TemporaryFiles& files) {
    writeFile(files.objPath(), validObjFile());
    const GeologicalModel model = importWavefrontObj(files.objPath());

    require(model.name == files.objPath().stem().u8string(), "OBJ filename was not used as the model name.");
    require(model.properties.at("source_format") == PropertyValue(std::string("wavefront_obj")),
        "OBJ source format metadata is missing.");
    require(model.meshes.size() == 1, "OBJ mesh count is incorrect.");
    const Mesh& mesh = model.meshes.front();
    require(mesh.vertices.size() == 5, "OBJ vertex count is incorrect.");
    require(mesh.cells.size() == 4, "OBJ polygons were not triangulated correctly.");
    require(mesh.cells[0].type == CellType::Quadrilateral, "OBJ quad was not preserved.");
    require(mesh.cells[1].type == CellType::Triangle &&
        mesh.cells[3].type == CellType::Triangle, "OBJ n-gon was not triangulated.");
    require(mesh.cells[1].vertexIndices == std::vector<std::uint64_t>({0, 1, 2}),
        "OBJ negative indices were not resolved correctly.");

    require(findRegion(mesh, "object: Outcrop").cellIndices ==
        std::vector<std::uint64_t>({0, 1, 2, 3}), "OBJ object region membership is incorrect.");
    require(findRegion(mesh, "group: Granite").cellIndices ==
        std::vector<std::uint64_t>({0}), "OBJ group region membership is incorrect.");
    require(findRegion(mesh, "material: CoverMat").cellIndices ==
        std::vector<std::uint64_t>({1, 2, 3}), "OBJ material region membership is incorrect.");

    ModelFile::save(files.vgeoPath(), model);
    const GeologicalModel reloaded = ModelFile::load(files.vgeoPath());
    require(reloaded.meshes.front().regions.size() == mesh.regions.size(),
        "Converted VGEO file did not preserve OBJ regions.");
}

void testRejectUnsupportedPrimitive(const TemporaryFiles& files) {
    writeFile(files.objPath(),
        "v 0 0 0\n"
        "v 1 0 0\n"
        "l 1 2\n");

    bool rejected = false;
    try {
        importWavefrontObj(files.objPath());
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "Unsupported OBJ line primitives were not rejected.");
}

void testRejectInvalidNegativeIndex(const TemporaryFiles& files) {
    writeFile(files.objPath(),
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f -4 -2 -1\n");

    bool rejected = false;
    try {
        importWavefrontObj(files.objPath());
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "Out-of-range OBJ negative index was not rejected.");
}

void testRejectMalformedFaceReference(const TemporaryFiles& files) {
    writeFile(files.objPath(),
        "v 0 0 0\n"
        "v 1 0 0\n"
        "v 0 1 0\n"
        "f 1///1 2 3\n");

    bool rejected = false;
    try {
        importWavefrontObj(files.objPath());
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    require(rejected, "Malformed OBJ face reference was not rejected.");
}

}

int main() {
    try {
        TemporaryFiles files;
        testImportAndSave(files);
        testRejectUnsupportedPrimitive(files);
        testRejectInvalidNegativeIndex(files);
        testRejectMalformedFaceReference(files);
    } catch (const std::exception& error) {
        std::cerr << "OBJ importer test failed: " << error.what() << '\n';
        return 1;
    }

    std::cout << "OBJ importer tests passed.\n";
    return 0;
}
