#include "cellstiffness_gpu.h"

#include <QMutex>
#include <QMutexLocker>

#include <algorithm>
#include <chrono>
#include <cmath>

#include "fft_gpu_solver.h"
#include "matviz_homog.hpp"
#include "parameters.h"

#ifdef _OPENMP
#include <omp.h>
#endif

namespace cellstiff {

namespace {

struct Pass {
    bool ok = false;
    bool cancelled = false;
    std::string error;
    propsearch::Mat6 C{};
    double share = 1.0;
    int iterations = 0;
    bool converged = true;
};

// The six unit loads with one void stiffness on the GPU, as cellstiffness.cpp's solvePass gives them: C symmetrised,
// in the pipeline order xx, yy, zz, xy, yz, xz with engineering shear, and the smallest solid share of the strain energy.
Pass gpuPass(const std::vector<uint8_t>& solid, int n, const mvh::Mat6& mandel, double voidEta, const Settings& s, int pass,
             const Progress& progress, const std::atomic<bool>* cancel)
{
    fftgpu::Problem pb;
    pb.n = n;
    pb.solid = solid.data();
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 6; ++j) pb.Cs[i][j] = mandel[size_t(i)][size_t(j)];
    pb.voidEta = voidEta;
    pb.tol = s.tol;
    pb.maxIter = s.maxIter;
    fftgpu::Progress report;
    if (progress)
        report = [&progress, pass](int steps, double residual, int done) { progress(pass, -(1 + done), steps, residual); };
    const fftgpu::Result r = fftgpu::solve(pb, report, cancel);

    Pass out;
    out.cancelled = r.cancelled;
    out.error = r.error;
    if (!r.ok) return out;
    static const int perm[6] = { 0, 1, 2, 5, 3, 4 };   // pipeline index -> Mandel index
    const double scale[6] = { 1.0, 1.0, 1.0, std::sqrt(2.0), std::sqrt(2.0), std::sqrt(2.0) };
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 6; ++j) {
            const int a = perm[i], b = perm[j];
            out.C[size_t(i)][size_t(j)] = 0.5 * (r.C[a][b] + r.C[b][a]) / (scale[a] * scale[b]);
        }
    out.share = *std::min_element(std::begin(r.share), std::end(r.share));
    for (int it : r.iterations) out.iterations += it;
    out.converged = r.converged;
    out.ok = true;
    return out;
}

} // namespace

GpuSolver gpuSolver()
{
    static QMutex mutex;
    static bool looked = false;
    static GpuSolver found;
    QMutexLocker lock(&mutex);
    if (looked) return found;
    looked = true;
    const fftgpu::Device d = fftgpu::device();   // honours MATVIZ_GPU_SOLVER=0 and MATVIZ_GPU_DEVICE
    if (d.available)
        found.device = QString::fromStdString(d.name);
    else
        found.reason = QString::fromStdString(d.reason);
    return found;
}

Solution solveOnGpu(const GpuSolver& gpu, const std::vector<uint8_t>& solid, int n, const propsearch::Law& material,
                    const Settings& settings, const Progress& progress, const FirstPass& firstPass, const std::atomic<bool>* cancel)
{
    Solution s;
    s.backend = gpu.device.toStdString();
    const auto start = std::chrono::steady_clock::now();
    auto elapsed = [start]() { return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(); };

    const size_t count = size_t(n) * size_t(n) * size_t(n);
    if (n < 2 || solid.size() != count) {
        s.error = "the cell is not an n x n x n field";
        return s;
    }
    size_t filled = 0;
    for (uint8_t v : solid) filled += v ? 1 : 0;
    s.density = double(filled) / double(count);
    if (!gpu.available()) {
        s.error = gpu.reason.toStdString();
        return s;
    }
    if (filled == 0) {
        s.error = "the cell has no material";
        return s;
    }
    if (!fftgpu::supportedSize(n)) {
        s.error = "the GPU solver takes grids of 2^a 3^b 5^c 7^d voxels, not " + std::to_string(n);
        return s;
    }
    double law[6][6];
    if (!Parameters::lawStiffnessPa(material.eGpa, material.nu, material.aniso, law)) {
        s.error = "the material is not a valid elastic law";
        return s;
    }
    // The solid in Mandel form exactly as FFTSolverSession builds it for the CPU solve (identity orientation).
    const mvh::Mat6 mandel = mvh::aniso_grain_mandel(law, 0.0, 0.0, 0.0);

#ifdef _OPENMP
    if (settings.threads > 0) omp_set_num_threads(settings.threads);   // the double-precision part on the CPU
#endif

    const Pass first = gpuPass(solid, n, mandel, settings.voidEta, settings, 0, progress, cancel);
    s.seconds = elapsed();
    if (!first.ok) {
        s.cancelled = first.cancelled;
        s.error = first.error;
        return s;
    }
    s.C = first.C;
    s.share = s.shareFirst = first.share;
    s.iterations = first.iterations;
    s.converged = first.converged;
    s.voidEta = settings.voidEta;
    s.passes = 1;
    s.ok = true;

    // The dataset's rule: the void is propping the cell up in some load, solve again with a softer one.
    const bool again = filled < count && settings.voidEtaFallback > 0.0 && settings.voidEtaFallback < settings.voidEta
                       && !(s.share >= settings.minSolidShare);
    if (!again) return s;
    if (firstPass) firstPass(s);
    const Pass second = gpuPass(solid, n, mandel, settings.voidEtaFallback, settings, 1, progress, cancel);
    s.seconds = elapsed();
    if (!second.ok) {
        if (second.cancelled) {
            s.cancelled = true;    // stopped: the first solve's stiffness stays
            return s;
        }
        s.ok = false;              // the GPU failed: the caller solves both on the CPU
        s.error = "the second solve on the GPU failed: " + second.error;
        return s;
    }
    s.C = second.C;
    s.share = second.share;
    s.iterations += second.iterations;
    s.converged = second.converged;
    s.voidEta = settings.voidEtaFallback;
    s.passes = 2;
    return s;
}

} // namespace cellstiff
