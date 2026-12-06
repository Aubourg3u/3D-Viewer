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

Schema changes require incrementing `user_version`. Schema version 2 stores numeric point-data scalar arrays; version 1 files remain readable and are upgraded when saved. Readers must never silently load a newer unsupported schema. The SQLite schema uses foreign keys to keep mesh, cell, and region membership consistent.

## Conversion

The importers accept legacy VTK ASCII `UNSTRUCTURED_GRID` files, polygon-face `POLYDATA` files, and Wavefront OBJ files. VTK triangles, quads, tetrahedra, hexahedra, wedges, and pyramids map to the corresponding VGEO cell types. Larger VTK polygons are triangulated as a fan. Single-component integer `CELL_DATA SCALARS` are converted into regions grouped by each distinct value; the source field and value are retained as region properties, including when a polygon is expanded into multiple triangles. Numeric `POINT_DATA` arrays (`SCALARS`, `VECTORS`, `NORMALS`, `TENSORS`, `TEXTURE_COORDINATES`, `COLOR_SCALARS`, `GLOBAL_IDS`, and point `FIELD` arrays) are retained per vertex and their component ranges are shown in the Region Explorer.

OBJ vertex positions and polygon faces are imported. Positive and negative vertex indices are supported; texture-coordinate and normal indices are accepted but their data is not retained. Triangles and quads map directly, while larger polygons are triangulated as a fan. OBJ objects, groups, and `usemtl` assignments become overlapping cell regions. Material libraries, vertex colors, normals, and texture coordinates are not retained; line and point primitives are rejected.

Binary VTK, non-polygon `POLYDATA` primitives (vertices, lines, and triangle strips), non-numeric point-data arrays, non-integer or multi-component cell scalars, and unsupported VTK cell/attribute types are rejected with an error rather than silently discarded. Point `FIELD` arrays must have one tuple per vertex. Additional file formats should be implemented as separate import adapters that normalize into `GeologicalModel` and save through `ModelFile`.

In the application, **File > Open VGEO…** loads an existing `.vgeo` directly. **File > Convert Mesh…** accepts VTK and OBJ files; the resulting `.vgeo` is written next to the source file. If the destination already exists, the application asks before replacing it. After conversion, the saved file is reopened and its mesh is displayed in the renderer. **File > Set Default Model Folder…** chooses the starting directory used by both file dialogs; the setting is saved in the user's application configuration directory. Surface cells are drawn directly; for volume cells, only exterior faces are drawn. The Region Explorer lists regions by mesh, shows cell counts, cell types, and region properties, and allows changing display colors for the current session.

The viewport computes area-weighted smooth vertex normals from its rendered triangles and shades them with a view-space headlight, Lambert diffuse, Blinn-Phong specular, and sky/ground hemispheric ambient light. The normal matrix is derived from the view-model transform so non-uniform model scaling preserves correct lighting. Categorical regions use a muted geological earth-tone palette; regions produced from the same numeric source field are colored by sorted value using Viridis. ICS chronostratigraphic colors require explicit age or period metadata, which the current importers do not provide.

The scene includes a vertical background gradient, a distance-faded ground grid, and an XYZ orientation gizmo. A scale bar is shown in the model's `length_unit` when that model property is a string; otherwise it is labeled in model units. A north compass is shown only when the model has a string `north_axis` property with one of `+x`, `-x`, `+y`, `-y`, `+z`, or `-z`; no geographic orientation is inferred. The dockable Region Explorer lists mesh and region statistics, per-region color swatches, visibility checkboxes, and opacity controls. By default, it is docked to the left of the 3D View, which fills the remaining space; user-adjusted docking layouts are saved. The status bar reports frame rate, rendered triangle count, and source-model coordinates below the cursor when a mesh intersection is found.

The viewport requests 4x window MSAA and uses a multisampled off-screen framebuffer when supported. **View > All cell edges (X-ray)** draws each unique edge from every visible cell, including internal volume-cell edges, through the exterior surfaces; it is enabled by default and can become visually dense on large meshes. While it is enabled, **Crease edges** is temporarily unavailable; when disabled, **View > Crease edges** draws mesh boundaries and edges whose adjacent faces differ by more than 55 degrees, omitting coplanar triangulation diagonals. **View > Object outline** renders an expanded back-face shell around the object and is disabled by default to avoid artifacts on open or layered surfaces. Contour lines are not currently rendered.
