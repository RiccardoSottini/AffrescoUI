/// @file
/// Expression functions of polygon meshes, and of node transforms: their rows. Their work needs the 3D scene module, so
/// the interface gives it (InterfaceParts.hpp).

#include "ExpressionFunctions.hpp"

#include <array>

namespace affresco::format::detail {
namespace {

/// The table.
constexpr auto table = std::to_array<Function>({
    {.name = "meshPrimitive",
	 .arguments = "name",
	 .about = "A primitive ('cube', 'plane', 'sphere', 'cylinder', 'cone', 'torus') as an editable mesh "
	          "{ vertices, faces, smooth }; null for another name",
	 .fewest = 1,
	 .most = 1},
    {.name = "meshExtrude",
	 .arguments = "mesh, faces, distance",
	 .about = "The mesh with a region of faces moved out along their normals, walls joining their outline",
	 .fewest = 2,
	 .most = 3},
    {.name = "meshInset",
	 .arguments = "mesh, faces, amount",
	 .about = "The mesh with each face inset (amount 0 to 1 towards its centre), a ring of quads around it",
	 .fewest = 2,
	 .most = 3},
    {.name = "meshDeleteFaces",
	 .arguments = "mesh, faces",
	 .about = "The mesh without those faces, nor the vertices no face uses then",
	 .fewest = 2,
	 .most = 2},
    {.name = "meshDeleteVertices",
	 .arguments = "mesh, vertices",
	 .about = "The mesh without those vertices and every face using one",
	 .fewest = 2,
	 .most = 2},
    {.name = "meshLoopCut",
	 .arguments = "mesh, edge",
	 .about = "The mesh with the ring of quads across an edge [a, b] cut in two at their middles",
	 .fewest = 2,
	 .most = 2},
    {.name = "meshBevel",
	 .arguments = "mesh, edge, amount?",
	 .about = "The mesh with an edge [a, b] held by two faces bevelled: a narrow face in its place (amount 0 to 0.5 "
	          "of the edges beside it), the new face last",
	 .fewest = 2,
	 .most = 3},
    {.name = "meshMove",
	 .arguments = "mesh, vertices, delta, radius?",
	 .about = "The mesh with vertices moved by [dx, dy, dz]; with a radius, the ones near them too, less the further "
	          "(proportional editing)",
	 .fewest = 3,
	 .most = 4},
    {.name = "meshScale",
	 .arguments = "mesh, vertices, factor, radius?",
	 .about = "The mesh with vertices scaled about their centre; with a radius, the ones near them too",
	 .fewest = 3,
	 .most = 4},
    {.name = "meshRotate",
	 .arguments = "mesh, vertices, rotation, radius?",
	 .about = "The mesh with vertices turned by a rotation [x, y, z, w] about their centre; with a radius, the ones "
	          "near them too",
	 .fewest = 3,
	 .most = 4},
    {.name = "meshFaceVertices",
	 .arguments = "mesh, faces",
	 .about = "The vertex indices of some faces, each once",
	 .fewest = 2,
	 .most = 2},
    {.name = "meshFaces",
	 .arguments = "mesh, faces, offset?",
	 .about = "A mesh of those faces alone, pushed out along their normals by offset (a selection to draw)",
	 .fewest = 2,
	 .most = 3},
    {.name = "meshCentre",
	 .arguments = "mesh, vertices",
	 .about = "The middle [x, y, z] of some vertices of a mesh; null when it has none of them",
	 .fewest = 2,
	 .most = 2},
    {.name = "meshModifiers",
	 .arguments = "mesh, modifiers",
	 .about = "The mesh with a stack of modifiers applied in order: { type: 'mirror', axis }, { type: 'array', count, "
	          "offset }, { type: 'subdivision', levels }",
	 .fewest = 2,
	 .most = 2},
    {.name = "meshEdges",
	 .arguments = "mesh, thickness, edges?",
	 .about = "Thin bars along a mesh's edges (every one, or a list of [a, b]): a wireframe to draw in any material",
	 .fewest = 2,
	 .most = 3},
    {.name = "meshFlip",
	 .arguments = "mesh",
	 .about = "The mesh with every face turned the other way (its normals flipped)",
	 .fewest = 1,
	 .most = 1},
    {.name = "meshMirror",
	 .arguments = "mesh, axis",
	 .about = "The mesh and its mirror image across the plane through the origin normal to 'x', 'y' or 'z'",
	 .fewest = 2,
	 .most = 2},
    {.name = "meshArray",
	 .arguments = "mesh, count, offset",
	 .about = "Count copies of the mesh (1 to 64), each moved by [dx, dy, dz] from the last",
	 .fewest = 3,
	 .most = 3},
    {.name = "meshSubdivide",
	 .arguments = "mesh, levels",
	 .about = "The mesh subdivided (Catmull-Clark, 0 to 4 levels), shaded smooth",
	 .fewest = 2,
	 .most = 2},
    {.name = "meshPick",
	 .arguments = "mesh, point, mode, node?",
	 .about = "What is at a picked world point: the nearest vertex, edge [a, b] or face by mode ('vertex', 'edge', "
	          "'face'), the point taken into the node's { translation, rotation, scale } first",
	 .fewest = 3,
	 .most = 4},
    {.name = "meshStats",
	 .arguments = "mesh",
	 .about = "{ vertices, edges, faces }: how many a mesh has",
	 .fewest = 1,
	 .most = 1},
    {.name = "gltfScene",
	 .arguments = "gltf, prefix",
	 .about = "A .gltf file's JSON (its buffers as data: URIs) as a scene's { nodes, meshes, materials }, the meshes "
	          "editable, every id prefixed; null when it can't be loaded",
	 .fewest = 1,
	 .most = 2},
    {.name = "transformCompose",
	 .arguments = "outer, inner",
	 .about = "The inner { translation, rotation or rotationDegrees, scale } taken out of the outer's space: a "
	          "child's transform in its parent's, as { translation, rotationDegrees, scale }",
	 .fewest = 2,
	 .most = 2},
    {.name = "transformRelative",
	 .arguments = "transform, outer",
	 .about = "A transform taken into the outer's space (what keeps a child in place under a new parent); null if "
	          "it can't be",
	 .fewest = 2,
	 .most = 2},
});

} // namespace

std::span<const Function> meshFunctions() { return table; }

} // namespace affresco::format::detail
