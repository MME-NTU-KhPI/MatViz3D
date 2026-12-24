#ifndef VOXELGRID_H
#define VOXELGRID_H

#include <cstddef>
#include <cstdint>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

/// A cube of n^3 grain ids (0 = void), stored flat: voxel (x, y, z) is
/// data()[(x * n + y) * n + z], the layout Parent_Algorithm::Create3D used,
/// so rows()[x][y][z] reads the same voxel for code that still indexes
/// int32_t***. Every index and count is size_t.
///
/// The structure the program works on is held as
/// std::shared_ptr<const VoxelGrid> (Parameters::grid()); a worker that reads
/// it copies that pointer before it starts, so replacing the grid never frees
/// memory a solve, an export or the 3D view is still reading.
class VoxelGrid
{
public:
    /// Largest cube edge the program accepts. The algorithms count voxels in
    /// int (n^3 < 2^31 up to 1290), and 1290^3 voxels are 8.6 GB already.
    static constexpr int kMaxSize = 1290;

    /// A zero-filled cube of edge n, or nullptr with the reason in *error when
    /// n is outside 1..kMaxSize or the memory cannot be had.
    static std::shared_ptr<VoxelGrid> create(int n, std::string* error = nullptr)
    {
        if (n < 1 || n > kMaxSize) {
            if (error)
                *error = "cube size " + std::to_string(n) + " is outside 1.." + std::to_string(kMaxSize);
            return nullptr;
        }
        try {
            return std::shared_ptr<VoxelGrid>(new VoxelGrid(n));
        } catch (const std::bad_alloc&) {
            if (error)
                *error = "not enough memory for a " + std::to_string(n) + "^3 grid ("
                         + std::to_string(voxelBytes(n) >> 20) + " MB)";
            return nullptr;
        }
    }

    /// A copy of an int32_t*** cube of edge n (a file read by LoadStepManager, say).
    static std::shared_ptr<VoxelGrid> copyOf(int32_t*** src, int n, std::string* error = nullptr)
    {
        if (!src) {
            if (error) *error = "no voxel data";
            return nullptr;
        }
        auto g = create(n, error);
        if (!g) return nullptr;
        for (int x = 0; x < n; ++x)
            for (int y = 0; y < n; ++y)
                for (int z = 0; z < n; ++z)
                    g->at(x, y, z) = src[x][y][z];
        return g;
    }

    static std::size_t voxelBytes(int n)
    {
        const std::size_t e = n > 0 ? std::size_t(n) : 0;
        return e * e * e * sizeof(int32_t);
    }

    /// The algorithm that made these voxels, as the factory was asked for it; empty =
    /// unknown. Set before the grid is published (Parameters::setGrid() takes a const
    /// grid), so it always describes the voxels it comes with, whatever the panel shows.
    const std::string& algorithm() const { return m_algorithm; }
    void setAlgorithm(std::string name) { m_algorithm = std::move(name); }
    /// algorithm() of a cell made by the Neural tab: known, and none of the factory's.
    static constexpr const char* kNeural = "Neural";

    bool sameVoxels(const VoxelGrid& other) const { return m_n == other.m_n && m_data == other.m_data; }

    int size() const { return m_n; }
    std::size_t voxelCount() const { return m_data.size(); }

    std::size_t index(int x, int y, int z) const
    {
        return (std::size_t(x) * std::size_t(m_n) + std::size_t(y)) * std::size_t(m_n) + std::size_t(z);
    }
    int32_t  at(int x, int y, int z) const { return m_data[index(x, y, z)]; }
    int32_t& at(int x, int y, int z)       { return m_data[index(x, y, z)]; }

    const int32_t* data() const { return m_data.data(); }
    int32_t*       data()       { return m_data.data(); }

    /// The cube as int32_t*** over data(), for the code that still takes that
    /// type (solvers, HDF5 writer, grain analysis). Readers of a const grid
    /// must not write through it.
    int32_t*** rows() const { return const_cast<int32_t***>(m_planes.data()); }

    VoxelGrid(const VoxelGrid&) = delete;
    VoxelGrid& operator=(const VoxelGrid&) = delete;

private:
    explicit VoxelGrid(int n)
        : m_n(n),
          m_data(std::size_t(n) * std::size_t(n) * std::size_t(n), 0),
          m_rows(std::size_t(n) * std::size_t(n)),
          m_planes(std::size_t(n))
    {
        for (std::size_t x = 0; x < std::size_t(n); ++x) {
            m_planes[x] = &m_rows[x * std::size_t(n)];
            for (std::size_t y = 0; y < std::size_t(n); ++y)
                m_rows[x * std::size_t(n) + y] = &m_data[(x * std::size_t(n) + y) * std::size_t(n)];
        }
    }

    int m_n = 0;
    std::string m_algorithm;
    std::vector<int32_t>   m_data;
    std::vector<int32_t*>  m_rows;     ///< n^2 pointers to the z-rows
    std::vector<int32_t**> m_planes;   ///< n pointers into m_rows
};

#endif // VOXELGRID_H
