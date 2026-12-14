#include "growthrecorder.h"
#include <QDebug>
#include <algorithm>
#include <functional>
#include <limits>
#include <omp.h>
#include <queue>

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
    const size_t volume = total() + m_finalChanges;
    std::vector<size_t> frames(count);
    frames.back() = volume;
    for (int k = 1; k < count - 1; ++k)
        frames[k] = (uint64_t(volume) * k + (count - 1) / 2) / (count - 1);
    return frames;
}

void GrowthRecorder::applyFront(VoxelGrid& frame, const std::vector<Change>& changes,
                                size_t count, bool periodic) const
{
    // One simultaneous iteration has no recorded internal chronology. Follow
    // face-connected paths through its changes, never through unrecorded cells.
    const int n = m_size;
    auto neighbours = [=](int i, auto visit) {
        for (int stride : {1, n, n*n}) {
            const int pos = (i / stride) % n;
            if (pos > 0) visit(i - stride);
            else if (periodic) visit(i + (n-1)*stride);
            if (pos < n-1) visit(i + stride);
            else if (periodic) visit(i - (n-1)*stride);
        }
    };
    std::vector<int> slot(frame.voxelCount(), -1);
    std::vector<int> depth(changes.size(), -1), wave;
    wave.reserve(changes.size());
    for (int i = 0; i < int(changes.size()); ++i) {
        const auto& c = changes[i];
        slot[c.index] = i;
        neighbours(c.index, [&](int j) {
            if (frame.data()[j] == c.id) depth[i] = 0;
        });
        if (depth[i] == 0) wave.push_back(i);
    }

    // Multi-source breadth-first search, also for retreat into void (id 0).
    for (size_t t = 0; t < wave.size(); ++t) {
        const int i = wave[t];
        neighbours(changes[i].index, [&](int j) {
            const int next = slot[j];
            if (next >= 0 && depth[next] < 0 && changes[next].id == changes[i].id) {
                depth[next] = depth[i] + 1;
                wave.push_back(next);
            }
        });
    }
    // A disconnected new nucleus has no previous front. Treat each such
    // region as one connected patch after the supported layers.
    const int layer = count <= wave.size() ? depth[wave[count-1]] : -1;
    auto apply = [&](int i) { frame.data()[changes[i].index] = changes[i].id; };
    for (int i : wave) {
        if (depth[i] == layer) break;
        apply(i);
        --count;
    }

    // Split only the boundary layer. Merge connected patches by relative
    // progress so no grain has to finish growing before the others start.
    struct Patch { size_t begin, size, used; };
    // Compare (used + 1/2) / size without rounding. A larger requested
    // volume must always extend the same prefix, even at exact ties.
    auto later = [](const Patch& a, const Patch& b) {
        const uint64_t x = (2ULL*a.used + 1) * b.size;
        const uint64_t y = (2ULL*b.used + 1) * a.size;
        return x != y ? x > y : a.begin > b.begin;
    };
    std::priority_queue<Patch, std::vector<Patch>, decltype(later)> patches(later);
    wave.clear();
    for (int i = 0; i < int(changes.size()); ++i) {
        if (depth[i] != layer || slot[changes[i].index] < 0) continue;
        const size_t begin = wave.size();
        // Continue local rows along the face to minimize new edges. Only
        // immediate neighbours of this connected prefix may join the queue.
        std::priority_queue<int, std::vector<int>, std::greater<int>> rim;
        rim.push(i);
        slot[changes[i].index] = -1;
        while (!rim.empty()) {
            const int k = rim.top();
            rim.pop();
            wave.push_back(k);
            neighbours(changes[k].index, [&](int j) {
                const int next = slot[j];
                if (next >= 0 && depth[next] == layer && changes[next].id == changes[i].id) {
                    rim.push(next);
                    slot[j] = -1;
                }
            });
        }
        patches.push({begin, wave.size() - begin, 0});
    }
    for (size_t k = 0; k < count; ++k) {
        auto patch = patches.top();
        patches.pop();
        apply(wave[patch.begin + patch.used]);
        if (++patch.used < patch.size) patches.push(patch);
    }
}

std::shared_ptr<VoxelGrid> GrowthRecorder::replay(size_t volume, bool periodic) const
{
    if (volume > total() + m_finalChanges) return nullptr;
    auto frame = VoxelGrid::create(m_size);
    if (!frame) return nullptr;
    auto* data = frame->data();
    if (m_finalChanges && volume == total() + m_finalChanges) {
        std::copy(m_previous.begin(), m_previous.end(), data);
        return frame;
    }
    std::copy(m_key.begin(), m_key.end(), data);
    for (const auto& step : m_steps) {
        if (volume == 0) return frame;
        if (volume < step.changes.size()) {
            applyFront(*frame, step.changes, volume, periodic);
            return frame;
        }
        for (const auto& c : step.changes) data[c.index] = c.id;
        volume -= step.changes.size();
    }
    if (volume) {
        // The last delta may only exist as the comparison buffer after the
        // journal reached its limit. Reconstruct it solely for this frame.
        std::vector<Change> tail;
        tail.reserve(m_finalChanges);
        for (size_t i = 0; i < m_previous.size(); ++i)
            if (data[i] != m_previous[i]) tail.push_back({uint32_t(i), m_previous[i]});
        applyFront(*frame, tail, volume, periodic);
    }
    return frame;
}
