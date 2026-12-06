cmake_minimum_required(VERSION 3.20)
project(Viewer3D LANGUAGES C CXX)

if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)

FetchContent_Declare(glfw GIT_REPOSITORY https://github.com/glfw/glfw.git GIT_TAG 3.4)
FetchContent_Declare(glm  GIT_REPOSITORY https://github.com/g-truc/glm.git GIT_TAG 1.0.1)
FetchContent_MakeAvailable(glfw glm)

FetchContent_Declare(
    imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG v1.91.9b-docking
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(imgui)

FetchContent_Declare(
    sqlite
    URL https://www.sqlite.org/2025/sqlite-amalgamation-3500400.zip
)
FetchContent_MakeAvailable(sqlite)

set(NFD_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(NFD_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
    nfd
    GIT_REPOSITORY https://github.com/btzy/nativefiledialog-extended.git
    GIT_TAG v1.4.1
    GIT_SHALLOW TRUE
)
FetchContent_MakeAvailable(nfd)

add_library(glad STATIC external/glad/src/gl.c)
target_include_directories(glad PUBLIC external/glad/include)

add_library(sqlite3 STATIC ${sqlite_SOURCE_DIR}/sqlite3.c)
target_include_directories(sqlite3 PUBLIC ${sqlite_SOURCE_DIR})

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_glfw.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui PUBLIC
    ${imgui_SOURCE_DIR}
    ${imgui_SOURCE_DIR}/backends
)
target_link_libraries(imgui PUBLIC glfw)

add_library(viewer_core
    src/app.cpp
    src/camera.cpp
    src/geology/model_file.cpp
    src/geology/obj_importer.cpp
    src/geology/vtk_importer.cpp
    src/renderer.cpp
    src/rendering/cell_edges.cpp
    src/rendering/crease_edges.cpp
    src/rendering/mesh_normals.cpp
    src/rendering/region_palette.cpp
    src/rendering/scene_metadata.cpp
    src/rendering/volume_cell_faces.cpp
    src/ui/main_menu.cpp
)
target_include_directories(viewer_core PUBLIC include)
target_link_libraries(viewer_core PUBLIC glfw glm::glm glad imgui sqlite3 nfd)

add_executable(viewer src/main.cpp)
target_link_libraries(viewer PRIVATE viewer_core)

include(CTest)
if(BUILD_TESTING)
    add_executable(viewer_camera_tests tests/camera_tests.cpp)
    target_link_libraries(viewer_camera_tests PRIVATE viewer_core)
    add_test(NAME viewer_camera_tests COMMAND viewer_camera_tests)

    add_executable(viewer_mesh_normals_tests tests/mesh_normals_tests.cpp)
    target_link_libraries(viewer_mesh_normals_tests PRIVATE viewer_core)
    add_test(NAME viewer_mesh_normals_tests COMMAND viewer_mesh_normals_tests)

    add_executable(viewer_crease_edges_tests tests/crease_edges_tests.cpp)
    target_link_libraries(viewer_crease_edges_tests PRIVATE viewer_core)
    add_test(NAME viewer_crease_edges_tests COMMAND viewer_crease_edges_tests)

    add_executable(viewer_cell_edges_tests tests/cell_edges_tests.cpp)
    target_link_libraries(viewer_cell_edges_tests PRIVATE viewer_core)
    add_test(NAME viewer_cell_edges_tests COMMAND viewer_cell_edges_tests)

    add_executable(viewer_region_palette_tests tests/region_palette_tests.cpp)
    target_link_libraries(viewer_region_palette_tests PRIVATE viewer_core)
    add_test(NAME viewer_region_palette_tests COMMAND viewer_region_palette_tests)

    add_executable(viewer_scene_metadata_tests tests/scene_metadata_tests.cpp)
    target_link_libraries(viewer_scene_metadata_tests PRIVATE viewer_core)
    add_test(NAME viewer_scene_metadata_tests COMMAND viewer_scene_metadata_tests)

    add_executable(viewer_volume_cell_faces_tests tests/volume_cell_faces_tests.cpp)
    target_link_libraries(viewer_volume_cell_faces_tests PRIVATE viewer_core)
    add_test(NAME viewer_volume_cell_faces_tests COMMAND viewer_volume_cell_faces_tests)

    add_executable(viewer_model_tests tests/model_file_tests.cpp)
    target_link_libraries(viewer_model_tests PRIVATE viewer_core)
    add_test(NAME viewer_model_tests COMMAND viewer_model_tests)

    add_executable(viewer_vtk_importer_tests tests/vtk_importer_tests.cpp)
    target_link_libraries(viewer_vtk_importer_tests PRIVATE viewer_core)
    add_test(NAME viewer_vtk_importer_tests COMMAND viewer_vtk_importer_tests)

    add_executable(viewer_obj_importer_tests tests/obj_importer_tests.cpp)
    target_link_libraries(viewer_obj_importer_tests PRIVATE viewer_core)
    add_test(NAME viewer_obj_importer_tests COMMAND viewer_obj_importer_tests)
endif()