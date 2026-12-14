#include "growthrecorder.h"
#include <QDebug>
#include <algorithm>
#include <limits>
#include <omp.h>

GrowthRecorder::GrowthRecorder(const VoxelGrid& initial, const QString& algorithm, size_t limitBytes)
    : m_size(initial.size()),
      // These two generators simulate a reveal for the live animation only.
      m_turntable(algorithm == "Lattice" || algorithm == "Composite"),
      m_limit(limitBytes),
      m_key(initial.data(), initial.data() + initial.voxelCount()),
      m_previous(m_key)
{
}

size_t GrowthRecorder::journalBytes() const
{
    return m_steps.capacity() * sizeof(Step) + total() * sizeof(Change);
}

bool GrowthRecorder::append(const VoxelGrid& grid, size_t& count)
{
    // One scan, disjoint ranges. Concatenating in range order makes the log
    // independent of thread scheduling. Never commit a partial iteration.
    const size_t n = grid.voxelCount();
    const int workers = std::min(omp_get_max_threads(), int(1 + n / 32768));
    std::vector<std::vector<Change>> parts(workers);
    const size_t available = (m_limit - journalBytes()) / sizeof(Change);
    const auto* data = grid.data();
    bool failed = false;
    #pragma omp parallel for if(workers > 1) reduction(+:count) reduction(||:failed) num_threads(workers)
    for (int w = 0; w < workers; ++w) {
        auto& changes = parts[w];
        try {
            for (size_t i = n * w / workers; i < n * (w + 1) / workers; ++i) {
                if (data[i] == m_previous[i]) continue;
                ++count;
                if (changes.size() < available)
                    changes.push_back({uint32_t(i), data[i]});
            }
        } catch (const std::bad_alloc&) {
            failed = true;
        }
    }
    if (failed) throw std::bad_alloc();
    if (!count) return true;
    if (count > available) return false;

    const size_t maxSteps = (m_limit - (total() + count) * sizeof(Change)) / sizeof(Step);
    if (m_steps.size() == maxSteps) return false;
    if (m_steps.size() == m_steps.capacity())
        m_steps.reserve(std::min(maxSteps, 2 * m_steps.size() + 1));

    Step step{m_iteration, total() + count, {}};
    step.changes.reserve(count);
    for (const auto& part : parts)
        step.changes.insert(step.changes.end(), part.begin(), part.end());
    m_steps.push_back(std::move(step));
    for (const auto& c : m_steps.back().changes)
        m_previous[c.index] = c.id;
    return true;
}

void GrowthRecorder::capture(const VoxelGrid& grid, bool final)
{
    ++m_iteration;
    if (!final && m_iteration % m_stride) return;

    size_t count = 0;
    try {
        if (append(grid, count)) return;
    } catch (const std::bad_alloc&) {
        // Even if scratch space ran out, the comparison buffer still fits
        // the final state. Count its distance from the last committed step.
        if (final) {
            count = 0;
            for (size_t i = 0; i < grid.voxelCount(); ++i)
                count += grid.data()[i] != m_previous[i];
        }
    }
    if (m_stride <= std::numeric_limits<size_t>::max() / 2) m_stride *= 2;
    qWarning() << "[GIF] Journal memory limit reached, comparison interval:" << m_stride;
    if (final) {
        std::copy_n(grid.data(), grid.voxelCount(), m_previous.begin());
        m_finalChanges = count;
    }
}

std::vector<size_t> GrowthRecorder::selectFrames(int count) const
{
    if (count <= 0) return {};
    const size_t last = m_steps.size() + (m_finalChanges != 0);
    std::vector<size_t> frames(count, 0);
    frames.back() = last;
    // Snap to the closest completed iteration, never a partially applied step.
    const size_t volume = total() + m_finalChanges;
    size_t step = 0;
    for (int k = 1; k < count - 1; ++k) {
        const double target = double(volume) * k / (count - 1);
        while (step < last) {
            const size_t before = step ? m_steps[step - 1].cumulative : 0;
            const size_t after = step < m_steps.size() ? m_steps[step].cumulative : volume;
            if (target - before < after - target) break;
            ++step;
        }
        frames[k] = step;
    }
    return frames;
}

std::shared_ptr<VoxelGrid> GrowthRecorder::replay(size_t step) const
{
    if (step > m_steps.size() + (m_finalChanges != 0)) return nullptr;
    auto frame = VoxelGrid::create(m_size);
    if (!frame) return nullptr;
    if (step > m_steps.size()) {
        std::copy(m_previous.begin(), m_previous.end(), frame->data());
        return frame;
    }
    std::copy(m_key.begin(), m_key.end(), frame->data());
    for (size_t s = 0; s < step; ++s)
        for (const auto& c : m_steps[s].changes)
            frame->data()[c.index] = c.id;
    return frame;
}
