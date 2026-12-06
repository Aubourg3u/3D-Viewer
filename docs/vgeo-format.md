# VGEO model format

`.vgeo` is a SQLite database intended to be the native, versioned container for geological models. It stores one named model, one or more named meshes, typed metadata, mesh vertices, surface or volume cells, and named regions made up of mesh cells.

The initial schema is version 1. SQLite `application_id` is `0x5647454F` (`VGEO`), and `user_version` identifies the schema version. Readers must reject unknown application IDs and unsupported schema versions rather than interpreting them as version 1.

The schema uses `model` and `model_properties` for model-level data; `meshes`, `mesh_properties`, `vertices`, and `cells` for geometry; and `regions`, `region_properties`, and `region_cells` for cell groups. Vertex and cell IDs are zero-based, contiguous indices within a mesh. Region IDs are zero-based within their mesh. A model file may contain several meshes; region membership always refers to cells in its own mesh.

## Geometry

Vertex and cell indices are zero-based and local to their mesh. A cell stores its ordered vertex indices. The initial fixed-arity cell types are:

| ID | Type | Vertices |
| --- | --- | ---: |
| 1 | Triangle | 3 |
| 2 | Quadrilateral | 4 |
| 3 | Tetrahedron | 4 |
| 4 | Hexahedron | 8 |
| 5 | Wedge | 6 |
| 6 | Pyramid | 5 |

Coordinates are stored as SQLite `REAL` values (IEEE-754 doubles). Cell connectivity is stored as a BLOB containing unsigned 64-bit vertex indices in little-endian order. The cell type determines the BLOB length.

## Regions and properties

A region is a named set of cell indices in one mesh; regions may overlap. This allows different classifications, such as lithology, stratigraphy, or material assignment, to coexist. Region properties, mesh properties, and model properties use string keys and typed values: boolean, signed 64-bit integer, finite double, or UTF-8 string.

Common model properties may include `crs` and `length_unit`. Imported source format and source file details can also be recorded as metadata.

## Schema evolution

Schema changes require incrementing `user_version`. A future reader may migrate older versions, but must never silently load a newer unsupported schema. The SQLite schema uses foreign keys to keep mesh, cell, and region membership consistent.

## Conversion

The importers accept legacy VTK ASCII `UNSTRUCTURED_GRID` files and Wavefront OBJ files. VTK triangles, quads, tetrahedra, hexahedra, wedges, and pyramids map to the corresponding VGEO cell types. Single-component integer `CELL_DATA SCALARS` are converted into regions grouped by each distinct value; the source field and value are retained as region properties.

OBJ vertex positions and polygon faces are imported. Positive and negative vertex indices are supported; texture-coordinate and normal indices are accepted but their data is not retained. Triangles and quads map directly, while larger polygons are triangulated as a fan. OBJ objects, groups, and `usemtl` assignments become overlapping cell regions. Material libraries, vertex colors, normals, and texture coordinates are not retained; line and point primitives are rejected.

Binary VTK, `POLYDATA`, point-data arrays, non-integer or multi-component cell scalars, and unsupported VTK cell/attribute types are rejected with an error rather than silently discarded. Additional file formats should be implemented as separate import adapters that normalize into `GeologicalModel` and save through `ModelFile`.

In the application, **File > Open VGEO…** loads an existing `.vgeo` directly. **File > Convert Mesh…** accepts VTK and OBJ files; the resulting `.vgeo` is written next to the source file. If the destination already exists, the application asks before replacing it. After conversion, the saved file is reopened and its mesh is displayed in the renderer. Surface cells are drawn directly; for volume cells, only exterior faces are drawn. The Region Explorer lists regions by mesh, shows cell counts, cell types, and region properties, and allows changing display colors for the current session.
