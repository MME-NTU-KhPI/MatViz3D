#include "growthrecorder.h"
#include <QDebug>
#include <algorithm>
#include <limits>
#include <omp.h>

GrowthRecorder::GrowthRecorder(const VoxelGrid& initial, size_t limitBytes)
    : m_size(initial.size()),
      m_limit(limitBytes),
      m_key(initial.data(), initial.data() + initial.voxelCount()),
      m_previous(m_key)
{
}

size_t GrowthRecorder::journalBytes() const
{
    return m_steps.capacity() * sizeof(Step) + total() * sizeof(Change);
}

bool GrowthRecorder::append(const VoxelGrid& grid)
{
    // One scan, disjoint ranges. Concatenating in range order makes the log
    // independent of thread scheduling. Never commit a partial iteration.
    const size_t n = grid.voxelCount();
    const int workers = std::min(omp_get_max_threads(), int(1 + n / 32768));
    std::vector<std::vector<Change>> parts(workers);
    const size_t available = (m_limit - journalBytes()) / sizeof(Change);
    const auto* data = grid.data();
    size_t count = 0;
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
    // Even an unchanged iteration occupies one playback interval.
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

    try {
        if (append(grid)) return;
    } catch (const std::bad_alloc&) {
        // The preallocated comparison buffer can still hold the final state.
    }
    if (m_stride <= std::numeric_limits<size_t>::max() / 2) m_stride *= 2;
    qWarning() << "[GIF] Journal memory limit reached, comparison interval:" << m_stride;
    if (final) {
        std::copy_n(grid.data(), grid.voxelCount(), m_previous.begin());
        m_finalSnapshot = true;
    }
}

std::vector<size_t> GrowthRecorder::selectFrames(int limit) const
{
    if (limit < 0 || limit == 1) return {};
    const size_t available = stateCount();
    const size_t count = limit ? std::min(size_t(limit), available) : available;
    auto iterationAt = [&](size_t i) -> size_t {
        if (!i) return 0;
        return i <= m_steps.size() ? m_steps[i-1].iteration : m_iteration;
    };
    std::vector<size_t> frames(count);
    size_t index = 0;
    for (size_t k = 0; k < count; ++k, ++index) {
        // Choose the closest retained iteration to each evenly spaced target.
        // Leave enough later states for the remaining slots, including the end.
        if (count < available) {
            const double target = double(iterationAt(available-1)) * k / (count-1);
            while (index < available - count + k &&
                   iterationAt(index+1) - target <= target - iterationAt(index))
                ++index;
        }
        frames[k] = iterationAt(index);
    }
    return frames;
}

std::shared_ptr<VoxelGrid> GrowthRecorder::replay(size_t iteration) const
{
    auto frame = VoxelGrid::create(m_size);
    if (!frame) return nullptr;
    std::copy(m_key.begin(), m_key.end(), frame->data());
    if (!advance(*frame, 0, iteration)) return nullptr;
    return frame;
}

bool GrowthRecorder::advance(VoxelGrid& frame, size_t from, size_t to) const
{
    if (frame.size() != m_size || from > to) return false;
    auto find = [&](size_t n) {
        return std::lower_bound(m_steps.begin(), m_steps.end(), n,
            [](const Step& step, size_t iteration) { return step.iteration < iteration; });
    };
    auto first = find(from);
    if (from) {
        if (first == m_steps.end() || first->iteration != from)
            return m_finalSnapshot && from == m_iteration && from == to;
        ++first;
    }
    if (from == to) return true;
    if (m_finalSnapshot && to == m_iteration) {
        std::copy(m_previous.begin(), m_previous.end(), frame.data());
        return true;
    }
    const auto last = find(to);
    if (last == m_steps.end() || last->iteration != to) return false;
    for (auto step = first; step != last + 1; ++step)
        for (const auto& c : step->changes) frame.data()[c.index] = c.id;
    return true;
}
