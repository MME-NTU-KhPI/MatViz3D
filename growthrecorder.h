#ifndef GROWTHRECORDER_H
#define GROWTHRECORDER_H

#include "voxelgrid.h"

// The key and comparison grids are private copies. The budget covers the
// retained journal, independently of those two fixed-size buffers.
class GrowthRecorder
{
public:
    explicit GrowthRecorder(const VoxelGrid& initial, size_t limitBytes = size_t(1) << 30);

    // Call once per completed iteration, including the last even when sampling.
    void capture(const VoxelGrid& grid, bool final);
    size_t stride() const { return m_stride; }
    size_t journalBytes() const;

    // Original iteration numbers. Zero is the initial state, limit 0 keeps all.
    size_t stateCount() const { return 1 + m_steps.size() + m_finalSnapshot; }
    std::vector<size_t> selectFrames(int limit) const;
    std::shared_ptr<VoxelGrid> replay(size_t iteration) const;
    // Advance a private replay grid at 'from' through whole recorded steps.
    bool advance(VoxelGrid& frame, size_t from, size_t to) const;

private:
    struct Change { uint32_t index; int32_t id; };
    struct Step {
        size_t iteration;
        size_t cumulative;
        std::vector<Change> changes;
    };
    bool append(const VoxelGrid& grid);
    size_t total() const { return m_steps.empty() ? 0 : m_steps.back().cumulative; }

    int m_size;
    size_t m_limit;
    size_t m_iteration = 0;
    size_t m_stride = 1;
    bool m_finalSnapshot = false;
    std::vector<int32_t> m_key, m_previous;
    std::vector<Step> m_steps;
};

#endif
