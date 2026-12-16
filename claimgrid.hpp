#ifndef CLAIMGRID_HPP
#define CLAIMGRID_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

/**
 * @brief Claims of growing grains on empty voxels, for a synchronous step of a cellular automaton.
 *
 * Several front cells may claim the same voxel in one step. The claim with the smallest key wins;
 * the high bits of a key are a hash of (seed, step, claiming cell, direction) and the low bits are
 * the grain id. Every claim therefore wins with the same probability whatever the id of its grain,
 * and the winner does not depend on the number of threads or on their schedule. The id decides
 * only when the hash bits are equal: probability 2^-(32 - idBits), 3e-5 for 1e5 grains.
 */
class ClaimGrid
{
public:
    /// Empties the grid of n^3 voxels for grain ids 1..maxId.
    void reset(int n, int maxId)
    {
        m_n = static_cast<size_t>(n);
        m_idBits = 1;
        while (m_idBits < 31 && (static_cast<int64_t>(1) << m_idBits) <= maxId) ++m_idBits;
        m_idMask = (1u << m_idBits) - 1u;
        m_maxId = maxId;
        m_claims.assign(m_n * m_n * m_n, 0u);
    }

    void release() { std::vector<uint32_t>().swap(m_claims); m_n = 0; m_maxId = 0; }

    /// True when the grid was reset for this size and for ids up to maxId.
    bool fits(int n, int maxId) const { return m_n == static_cast<size_t>(n) && maxId <= m_maxId && !m_claims.empty(); }

    uint32_t key(uint32_t seed, uint32_t step, int32_t x, int32_t y, int32_t z, int32_t direction, int32_t grain) const
    {
        uint64_t h = static_cast<uint64_t>(seed) ^ 0xD1B54A32D192ED03ULL;   // salt: independent of hashDice()
        h ^= static_cast<uint64_t>(step) * 0x9e3779b97f4a7c15ULL;
        h ^= static_cast<uint64_t>(x) + (static_cast<uint64_t>(y) << 21) + (static_cast<uint64_t>(z) << 42);
        h ^= static_cast<uint64_t>(direction) * 0x517cc1b727220a95ULL;
        h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ULL;
        h = (h ^ (h >> 27)) * 0x94d049bb133111ebULL;
        h ^= h >> 31;
        return (static_cast<uint32_t>(h >> 32) & ~m_idMask) | static_cast<uint32_t>(grain);
    }

    /// Atomic minimum; 0 means "no claim" (a key is never 0: grain ids start at 1).
    void claim(int32_t x, int32_t y, int32_t z, uint32_t key)
    {
        uint32_t* cell = &m_claims[index(x, y, z)];
        uint32_t cur = *cell;
        while (cur == 0 || key < cur)
        {
            const uint32_t seen = __sync_val_compare_and_swap(cell, cur, key);
            if (seen == cur) break;
            cur = seen;
        }
    }

    /// Grain of the winning claim, 0 when the voxel is not claimed.
    int32_t winner(int32_t x, int32_t y, int32_t z) const { return static_cast<int32_t>(m_claims[index(x, y, z)] & m_idMask); }

    void clear(int32_t x, int32_t y, int32_t z) { m_claims[index(x, y, z)] = 0; }

private:
    size_t index(int32_t x, int32_t y, int32_t z) const { return (static_cast<size_t>(x) * m_n + y) * m_n + z; }

    std::vector<uint32_t> m_claims;
    size_t   m_n = 0;
    int      m_maxId = 0;
    int      m_idBits = 1;
    uint32_t m_idMask = 1;
};

#endif // CLAIMGRID_HPP
