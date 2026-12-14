#ifndef GROWTHRECORDER_H
#define GROWTHRECORDER_H

#include "voxelgrid.h"
#include <QString>

// The key and comparison grids are private copies. The budget covers the
// retained journal, independently of those two fixed-size buffers.
class GrowthRecorder
{
public:
    explicit GrowthRecorder(const VoxelGrid& initial, const QString& algorithm = {},
                            size_t limitBytes = size_t(1) << 30);

    // Call once per completed iteration, including the last even when sampling.
    void capture(const VoxelGrid& grid, bool final);
    bool prefersTurntable() const { return m_turntable; }
    bool isTurntable() const { return m_turntable || m_iteration <= 2; }
    size_t stride() const { return m_stride; }
    size_t journalBytes() const;

    // Cumulative change counts, including positions inside a recorded step.
    // Partial steps are for presentation only. The journal stays immutable.
    std::vector<size_t> selectFrames(int count) const;
    std::shared_ptr<VoxelGrid> replay(size_t volume, bool periodic = false) const;

private:
    struct Change { uint32_t index; int32_t id; };
    struct Step {
        size_t iteration;
        size_t cumulative;
        std::vector<Change> changes;
    };
    void applyFront(VoxelGrid& frame, const std::vector<Change>& changes,
                    size_t count, bool periodic) const;
    bool append(const VoxelGrid& grid, size_t& count);
    size_t total() const { return m_steps.empty() ? 0 : m_steps.back().cumulative; }

    int m_size;
    bool m_turntable;
    size_t m_limit;
    size_t m_iteration = 0;
    size_t m_stride = 1;
    size_t m_finalChanges = 0;
    std::vector<int32_t> m_key, m_previous;
    std::vector<Step> m_steps;
};

#endif
