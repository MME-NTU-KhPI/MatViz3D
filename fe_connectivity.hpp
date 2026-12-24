// fe_connectivity.hpp
// Header-only node numbering of a voxel mesh whose bodies are joined through
// common faces only (FemConnectivity::Face, used for DLCA). No Qt dependency.
//
// Merging nodes by coordinate joins two voxels that touch along an edge or at
// a corner. DLCA particles stick through faces, so there such a contact is not
// a bond. Here the up to 8 solid voxels around a grid point (periodic in the
// cube) are split into groups connected through common faces inside that octet,
// and every group gets its own node.
//
// The numbering depends on the voxels alone, so the node ids of a saved result
// can be rebuilt from the voxels stored next to it.

#pragma once

#include "periodic_wrap.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

enum class FemConnectivity { Shared, Face };

namespace feconn {

using Pos = std::array<int, 3>;

/// Offsets of the 8 element nodes from the voxel's low corner (SOLID185 order).
constexpr int kCorner[8][3] = { { 0, 0, 0 }, { 1, 0, 0 }, { 1, 1, 0 }, { 0, 1, 0 },
                                { 0, 0, 1 }, { 1, 0, 1 }, { 1, 1, 1 }, { 0, 1, 1 } };

/// Slot of an octet: the voxel that has the grid point at its corner (cx, cy, cz).
constexpr int slotOf(int cx, int cy, int cz) { return (cx << 2) | (cy << 1) | cz; }

/// Face-connected groups of the occupied slots of an octet: label 0, 1, ... in
/// the order of the lowest slot, -1 for an empty slot.
inline std::array<int, 8> octetGroups(unsigned mask)
{
    std::array<int, 8> label;
    label.fill(-1);
    int next = 0;
    for (int s = 0; s < 8; ++s) {
        if (!(mask >> s & 1u) || label[s] >= 0) continue;
        int stack[8], top = 0;
        stack[top++] = s;
        label[s] = next;
        while (top > 0) {
            const int c = stack[--top];
            for (int bit = 1; bit < 8; bit <<= 1) {   // one step along one axis = a common face
                const int t = c ^ bit;
                if ((mask >> t & 1u) && label[t] < 0) {
                    label[t] = next;
                    stack[top++] = t;
                }
            }
        }
        ++next;
    }
    return label;
}

/// One face-connected group at a grid point of the cube's boundary, with its
/// node on every face, edge or corner of the cube the group reaches.
struct BoundaryGroup {
    Pos point{};                          ///< grid point, 0 .. n-1 per axis
    int voxels = 0;                       ///< voxels of the octet in this group
    std::size_t firstVoxel = 0;           ///< its smallest voxel number, (x * n + y) * n + z
    int part = -1;                        ///< part of the solid it belongs to
    std::vector<int> nodes;               ///< 0-based node ids, by position (x, then y, then z)
};

struct FaceMesh {
    int n = 0;
    std::vector<int> elementOfVoxel;      ///< by voxel number; -1 = void
    std::vector<std::size_t> voxelOfElement;
    std::vector<int> elementNodes;        ///< 8 per element, 0-based ids
    std::vector<Pos> nodePos;             ///< coordinates by node id; several nodes may share them
    std::vector<int> elementOfNode;       ///< first element of every node

    // Parts of the solid: joined through faces, periodic in the cube.
    std::vector<int> partOfElement;
    int parts = 0;
    int mainPart = -1;                    ///< the largest (first one on a tie)
    std::size_t mainPartVoxels = 0;
    int wrapRank = 0;                     ///< independent directions the main part crosses the cube in

    std::size_t voxelIndex(int x, int y, int z) const
    {
        return (std::size_t(x) * std::size_t(n) + std::size_t(y)) * std::size_t(n) + std::size_t(z);
    }
    Pos voxelPos(std::size_t v) const
    {
        const std::size_t e = std::size_t(n);
        return { int(v / (e * e)), int(v / e % e), int(v % e) };
    }
    std::size_t elements() const { return voxelOfElement.size(); }
    double outsideFraction() const
    {
        return elements() ? double(elements() - mainPartVoxels) / double(elements()) : 0.0;
    }
    /// 0-based node of a voxel's corner, -1 for a void voxel or one outside the cube.
    int nodeAt(int x, int y, int z, int cx, int cy, int cz) const
    {
        if (x < 0 || y < 0 || z < 0 || x >= n || y >= n || z >= n) return -1;
        const int e = elementOfVoxel[voxelIndex(x, y, z)];
        if (e < 0) return -1;
        for (int l = 0; l < 8; ++l)
            if (kCorner[l][0] == cx && kCorner[l][1] == cy && kCorner[l][2] == cz)
                return elementNodes[std::size_t(e) * 8 + std::size_t(l)];
        return -1;
    }
};

namespace detail {

/// Voxel of slot s around grid point p, periodic.
inline Pos slotVoxel(const Pos& p, int s, int n)
{
    const int c[3] = { s >> 2 & 1, s >> 1 & 1, s & 1 };
    Pos v;
    for (int a = 0; a < 3; ++a) v[a] = (p[a] - c[a] + n) % n;
    return v;
}

inline unsigned octetMask(const FaceMesh& m, const Pos& p)
{
    unsigned mask = 0;
    for (int s = 0; s < 8; ++s) {
        const Pos v = slotVoxel(p, s, m.n);
        if (m.elementOfVoxel[m.voxelIndex(v[0], v[1], v[2])] >= 0) mask |= 1u << s;
    }
    return mask;
}

/// Do two slots see the grid point at the same place of the cube? On the
/// boundary (coordinate 0) corner 0 is the low side and corner 1 the high one.
inline bool samePlace(const Pos& p, int s, int t)
{
    for (int a = 0; a < 3; ++a)
        if (p[a] == 0 && ((s ^ t) >> (2 - a) & 1)) return false;
    return true;
}

inline void findParts(FaceMesh& m)
{
    static const int kSteps[6][3] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 } };
    m.partOfElement.assign(m.elements(), -1);
    std::vector<int> queue;
    for (std::size_t start = 0; start < m.elements(); ++start) {
        if (m.partOfElement[start] >= 0) continue;
        queue.assign(1, int(start));
        m.partOfElement[start] = m.parts;
        for (std::size_t head = 0; head < queue.size(); ++head) {
            const Pos v = m.voxelPos(m.voxelOfElement[std::size_t(queue[head])]);
            for (const auto& d : kSteps) {
                const int e = m.elementOfVoxel[m.voxelIndex((v[0] + d[0] + m.n) % m.n, (v[1] + d[1] + m.n) % m.n,
                                                            (v[2] + d[2] + m.n) % m.n)];
                if (e < 0 || m.partOfElement[std::size_t(e)] >= 0) continue;
                m.partOfElement[std::size_t(e)] = m.parts;
                queue.push_back(e);
            }
        }
        if (queue.size() > m.mainPartVoxels) {
            m.mainPartVoxels = queue.size();
            m.mainPart = m.parts;
        }
        ++m.parts;
    }

    struct Coord { int x, y, z; };
    std::vector<Coord> body;
    body.reserve(m.mainPartVoxels);
    for (std::size_t e = 0; e < m.elements(); ++e) {
        if (m.partOfElement[e] != m.mainPart) continue;
        const Pos v = m.voxelPos(m.voxelOfElement[e]);
        body.push_back({ v[0], v[1], v[2] });
    }
    m.wrapRank = periodic::wrapRank6(body, m.n);
}

} // namespace detail

/// Mesh of the solid (id != 0) voxels of an n^3 cube. Elements run over x, y, z
/// with z fastest and nodes are numbered as elements first use them, the same
/// order as the mesh with nodes merged by coordinate, so without weak contacts
/// the two are identical.
inline FaceMesh buildFaceMesh(const int32_t* const* const* voxels, int n)
{
    FaceMesh m;
    if (!voxels || n <= 0) return m;
    m.n = n;
    m.elementOfVoxel.assign(std::size_t(n) * std::size_t(n) * std::size_t(n), -1);
    for (int x = 0; x < n; ++x)
        for (int y = 0; y < n; ++y)
            for (int z = 0; z < n; ++z)
                if (voxels[x][y][z] != 0) {
                    m.elementOfVoxel[m.voxelIndex(x, y, z)] = int(m.voxelOfElement.size());
                    m.voxelOfElement.push_back(m.voxelIndex(x, y, z));
                }

    m.elementNodes.resize(m.elements() * 8);
    for (std::size_t e = 0; e < m.elements(); ++e) {
        const Pos v = m.voxelPos(m.voxelOfElement[e]);
        for (int l = 0; l < 8; ++l) {
            const int* c = kCorner[l];
            const Pos at = { v[0] + c[0], v[1] + c[1], v[2] + c[2] };
            const Pos p  = { at[0] % n, at[1] % n, at[2] % n };
            const int slot = slotOf(c[0], c[1], c[2]);
            const std::array<int, 8> group = octetGroups(detail::octetMask(m, p));

            // The voxel with the highest slot comes first in the element order
            // among those that see the point at the same place: it makes the node.
            int owner = slot;
            for (int t = 7; t > slot; --t)
                if (group[t] == group[slot] && detail::samePlace(p, slot, t)) { owner = t; break; }

            int node;
            if (owner == slot) {
                node = int(m.nodePos.size());
                m.nodePos.push_back(at);
                m.elementOfNode.push_back(int(e));
            } else {
                const Pos w = detail::slotVoxel(p, owner, n);
                node = m.nodeAt(w[0], w[1], w[2], owner >> 2 & 1, owner >> 1 & 1, owner & 1);
            }
            m.elementNodes[e * 8 + std::size_t(l)] = node;
        }
    }
    detail::findParts(m);
    return m;
}

/// Groups at the grid points of the cube's boundary, i.e. everything that has
/// periodic copies. Ordered by grid point, then by the group's lowest slot.
inline std::vector<BoundaryGroup> boundaryGroups(const FaceMesh& m)
{
    std::vector<BoundaryGroup> out;
    const int n = m.n;
    for (int x = 0; x < n; ++x)
        for (int y = 0; y < n; ++y)
            for (int z = 0; z < n; ++z) {
                if (x != 0 && y != 0 && z != 0) break;   // only z = 0 of an inner column
                const Pos p = { x, y, z };
                const std::array<int, 8> label = octetGroups(detail::octetMask(m, p));
                const std::size_t base = out.size();
                for (int s = 0; s < 8; ++s) {   // ascending slot = ascending position of the copy
                    if (label[s] < 0) continue;
                    const std::size_t g = base + std::size_t(label[s]);
                    if (g >= out.size()) out.resize(g + 1);
                    BoundaryGroup& group = out[g];
                    const Pos v = detail::slotVoxel(p, s, n);
                    const std::size_t voxel = m.voxelIndex(v[0], v[1], v[2]);
                    if (group.voxels == 0) {
                        group.point = p;
                        group.firstVoxel = voxel;
                        group.part = m.partOfElement[std::size_t(m.elementOfVoxel[voxel])];
                    }
                    ++group.voxels;
                    if (voxel < group.firstVoxel) group.firstVoxel = voxel;
                    const int node = m.nodeAt(v[0], v[1], v[2], s >> 2 & 1, s >> 1 & 1, s & 1);
                    bool known = false;
                    for (int have : group.nodes) known = known || have == node;
                    if (!known) group.nodes.push_back(node);
                }
            }
    return out;
}

/// The group at the cube's corner (one grid point, 8 periodic copies) that
/// holds the structure in place: of the main part, the one with the most
/// voxels, on a tie the one with the smallest voxel number. nullptr when the
/// main part does not reach the corner.
inline const BoundaryGroup* cornerAnchor(const FaceMesh& m, const std::vector<BoundaryGroup>& groups)
{
    const BoundaryGroup* best = nullptr;
    for (const BoundaryGroup& g : groups) {
        if (g.point != Pos{ 0, 0, 0 } || g.part != m.mainPart) continue;
        if (!best || g.voxels > best->voxels
            || (g.voxels == best->voxels && g.firstVoxel < best->firstVoxel))
            best = &g;
    }
    return best;
}

/// Node of the main part nearest to the origin, the lowest id on a tie; -1 for
/// an empty mesh.
inline int nearestMainNode(const FaceMesh& m)
{
    int best = -1;
    long long bestR2 = 0;
    for (std::size_t i = 0; i < m.nodePos.size(); ++i) {
        if (m.partOfElement[std::size_t(m.elementOfNode[i])] != m.mainPart) continue;
        const Pos& p = m.nodePos[i];
        const long long r2 = 1LL * p[0] * p[0] + 1LL * p[1] * p[1] + 1LL * p[2] * p[2];
        if (best < 0 || r2 < bestR2) {
            best = int(i);
            bestR2 = r2;
        }
    }
    return best;
}

} // namespace feconn
