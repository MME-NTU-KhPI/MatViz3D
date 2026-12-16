#ifndef GRAINCLEAN_HPP
#define GRAINCLEAN_HPP

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

/**
 * @brief Cleanup of a grown grain map: boundary smoothing and removal of torn-off pieces.
 *
 * All functions work in place on a cube of n^3 grain ids allocated as one block (v[0][0] is the
 * first voxel, z runs fastest), as Parent_Algorithm::Allocate_Memory() makes it. Grains are never
 * renumbered, because the orientation of a grain is looked up by its id; a grain may disappear.
 * The id 0 (empty voxel) stays where it is. The result does not depend on the number of threads.
 */
namespace grainclean {

/**
 * @brief One synchronous 3x3x3 majority pass; returns the number of changed voxels.
 *
 * A voxel goes to the grain that is strictly more frequent among its 26 neighbours than its own.
 * Between equally frequent grains the first one in the order (dx, dy, dz) = (-1,-1,-1) .. (1,1,1)
 * wins. Empty voxels do not vote. Without periodicity the outer layer is repeated outside the cube.
 */
inline size_t majorityPass(int32_t*** v, int n, bool periodic)
{
    const size_t N = static_cast<size_t>(n) * n * n;
    int32_t* voxels = v[0][0];
    std::vector<int32_t> out(voxels, voxels + N);
    size_t changed = 0;

    auto neighbour = [n, periodic](int i) {
        return periodic ? (i + n) % n : std::clamp(i, 0, n - 1);
    };

    #pragma omp parallel for schedule(static) reduction(+:changed)
    for (int x = 0; x < n; ++x)
        for (int y = 0; y < n; ++y)
            for (int z = 0; z < n; ++z)
            {
                const int32_t own = v[x][y][z];
                if (own == 0) continue;

                int32_t label[26];
                int count[26];
                int labels = 0, ownCount = 0;
                for (int dx = -1; dx <= 1; ++dx)
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dz = -1; dz <= 1; ++dz)
                        {
                            if (dx == 0 && dy == 0 && dz == 0) continue;
                            const int32_t l = v[neighbour(x + dx)][neighbour(y + dy)][neighbour(z + dz)];
                            if (l == own) { ++ownCount; continue; }
                            if (l == 0) continue;
                            int i = 0;
                            while (i < labels && label[i] != l) ++i;
                            if (i == labels) { label[i] = l; count[i] = 0; ++labels; }
                            ++count[i];
                        }

                int bestCount = ownCount;
                int32_t best = own;
                for (int i = 0; i < labels; ++i)
                    if (count[i] > bestCount) { bestCount = count[i]; best = label[i]; }
                if (best != own)
                {
                    out[(static_cast<size_t>(x) * n + y) * n + z] = best;
                    ++changed;
                }
            }

    std::copy(out.begin(), out.end(), voxels);
    return changed;
}

/**
 * @brief Keeps the largest 6-connected part of every grain; returns the number of voxels given away.
 *
 * The other parts are refilled from their rim inwards, layer by layer: a voxel takes the grain of
 * the face neighbour that has the most face neighbours of the same grain around the voxel. A part
 * with no filled voxel around it (an island in empty space) keeps its own id.
 */
inline size_t largestPart(int32_t*** v, int n, bool periodic)
{
    const size_t N = static_cast<size_t>(n) * n * n;
    int32_t* voxels = v[0][0];

    // Index of the face neighbour in direction d, -1 outside a non-periodic cube
    auto neighbour = [n, periodic](size_t i, int d) -> int64_t {
        static const int D[6][3] = {{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}};
        const size_t s = static_cast<size_t>(n);
        int x = static_cast<int>(i / (s * s)) + D[d][0];
        int y = static_cast<int>(i / s % s) + D[d][1];
        int z = static_cast<int>(i % s) + D[d][2];
        if (periodic) { x = (x + n) % n; y = (y + n) % n; z = (z + n) % n; }
        else if (x < 0 || y < 0 || z < 0 || x >= n || y >= n || z >= n) return -1;
        return (static_cast<int64_t>(x) * n + y) * n + z;
    };

    // Connected parts in the order of their first voxel
    std::vector<int32_t> part(N, -1);
    std::vector<size_t> partSize, queue;
    std::vector<int32_t> partGrain;
    for (size_t start = 0; start < N; ++start)
    {
        if (part[start] >= 0 || voxels[start] == 0) continue;
        const int32_t id = static_cast<int32_t>(partSize.size());
        queue.assign(1, start);
        part[start] = id;
        for (size_t head = 0; head < queue.size(); ++head)
            for (int d = 0; d < 6; ++d)
            {
                const int64_t j = neighbour(queue[head], d);
                if (j >= 0 && part[j] < 0 && voxels[j] == voxels[start])
                {
                    part[j] = id;
                    queue.push_back(static_cast<size_t>(j));
                }
            }
        partSize.push_back(queue.size());
        partGrain.push_back(voxels[start]);
    }
    if (partSize.empty()) return 0;

    // The largest part of every grain; of equal ones the first
    std::vector<int32_t> largest(static_cast<size_t>(*std::max_element(partGrain.begin(), partGrain.end())) + 1, -1);
    for (size_t p = 0; p < partSize.size(); ++p)
    {
        int32_t& best = largest[partGrain[p]];
        if (best < 0 || partSize[p] > partSize[best]) best = static_cast<int32_t>(p);
    }

    using Voxel = std::pair<size_t, int32_t>;   // index, grain
    std::vector<Voxel> freed, filled, rest;
    for (size_t i = 0; i < N; ++i)
        if (voxels[i] != 0 && part[i] != largest[voxels[i]]) freed.push_back({i, voxels[i]});
    for (const Voxel& f : freed) voxels[f.first] = 0;

    size_t given = freed.size();
    while (!freed.empty())
    {
        filled.clear();
        rest.clear();
        for (const Voxel& f : freed)
        {
            int32_t grain[6];
            for (int d = 0; d < 6; ++d)
            {
                const int64_t j = neighbour(f.first, d);
                grain[d] = j >= 0 ? voxels[j] : 0;
            }
            int32_t best = 0;
            int bestCount = 0;
            for (int d = 0; d < 6; ++d)
            {
                if (grain[d] == 0) continue;
                const int c = static_cast<int>(std::count(grain, grain + 6, grain[d]));
                if (c > bestCount) { bestCount = c; best = grain[d]; }
            }
            if (best != 0) filled.push_back({f.first, best});
            else rest.push_back(f);
        }
        if (filled.empty())   // only islands in empty space are left
        {
            for (const Voxel& f : rest) voxels[f.first] = f.second;
            given -= rest.size();
            break;
        }
        for (const Voxel& f : filled) voxels[f.first] = f.second;
        freed.swap(rest);
    }
    return given;
}

/// Number of different grain ids > 0 in the cube.
inline size_t countGrains(int32_t*** v, int n)
{
    const size_t N = static_cast<size_t>(n) * n * n;
    const int32_t* voxels = v[0][0];
    if (N == 0) return 0;
    std::vector<char> seen(static_cast<size_t>(std::max(0, *std::max_element(voxels, voxels + N))) + 1, 0);
    for (size_t i = 0; i < N; ++i)
        if (voxels[i] > 0) seen[voxels[i]] = 1;
    return static_cast<size_t>(std::count(seen.begin(), seen.end(), 1));
}

/**
 * @brief passes majority passes, then the largest part of every grain; nothing for passes <= 0.
 * @return number of voxels whose grain differs from the one they had before the call
 */
inline size_t clean(int32_t*** v, int n, bool periodic, int passes)
{
    if (passes <= 0 || n <= 0) return 0;
    const size_t N = static_cast<size_t>(n) * n * n;
    const int32_t* voxels = v[0][0];
    const std::vector<int32_t> before(voxels, voxels + N);

    for (int i = 0; i < passes; ++i)
        if (majorityPass(v, n, periodic) == 0) break;
    largestPart(v, n, periodic);

    size_t changed = 0;
    for (size_t i = 0; i < N; ++i) changed += voxels[i] != before[i];
    return changed;
}

} // namespace grainclean

#endif // GRAINCLEAN_HPP
