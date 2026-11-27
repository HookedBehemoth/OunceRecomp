// Meshlet geometry (BFRES shapes with flag 0x10) decoded to plain indexed triangles at load. The game draws these
// shapes with the task + mesh programs of `model_meshlet_taskmesh_override`, whose mesh stage unpacks a bit-packed
// meshlet blob (meshlet.cpp decodes that layout). hr decodes the LODs on the CPU instead and draws each with
// the material's `model` (vertex + fragment) program, STOPGAP(meshlet-decoded-path): only a shape the base set has
// no program for takes the game's task + mesh path (renderer.cpp draw_one). Every read is checked against the blob; a meshlet whose index
// names a vertex it does not have fails the shape.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hr {

/// The vertex attributes a blob can hold: bit i of the blob's attribute mask (header +0x10)
enum MeshletAttr : int { ML_P0, ML_N0, ML_T0, ML_C0, ML_C1, ML_U0, ML_U1, ML_U254, ML_COUNT };

struct MeshletGeometry {
    uint32_t mask = 0;            // (the blob's attribute mask)
    uint32_t vertex_count = 0, meshlets = 0;
    uint32_t stride = 0;          // (bytes per vertex: floats, interleaved)
    int offset[ML_COUNT];         // (byte offset of each attribute in a vertex, -1 absent)
    int components[ML_COUNT];     // (its float count)
    std::vector<float> vertices;
    std::vector<uint32_t> indices;   // (triangle list, counter-clockwise front as the game's)
    std::vector<uint32_t> lod_first, lod_count;   // (per decoded LOD: its range of `indices`)
    uint32_t lod0_vertex_end = 0;    // (LOD 0's vertices are [0, lod0_vertex_end): the box and framing points)
};

/// The shader attribute name (Model's `_p0` ...) each MeshletAttr fills
const char* meshlet_attr_name(int a);

/// Decodes LODs 0..lods - 1 of the blob at file[off, off + size) into one vertex and index stream. LOD L is the
/// meshlets [L ? ends[L - 1] : 0, ends[L]) of the header's cumulative ends u32[16] at +0x14 (the descriptors and the
/// vertex and index starts are absolute). false: error says why (nothing is drawn)
bool decode_meshlets(const uint8_t* file, size_t file_size, uint64_t off, uint32_t size, uint32_t lods, MeshletGeometry& out,
                     std::string& error);

}  // namespace hr
