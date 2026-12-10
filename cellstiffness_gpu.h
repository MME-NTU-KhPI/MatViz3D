#ifndef CELLSTIFFNESS_GPU_H
#define CELLSTIFFNESS_GPU_H

#include <QString>

#include "cellstiffness.h"

/**
 * The solve of cellstiffness.h on the GPU, for the Neural tab's "Solve and compare".
 *
 * The solver is the program's own C++ (fft_gpu_solver.h): the same equations and
 * settings as cellstiff::solve() - six unit loads, conjugate gradients on the
 * projection form, Willot's rotated scheme, tolerance 1e-5, void 1e-4 and a
 * second solve with 1e-6 by the same rule - with the six loads together on the
 * GPU through OpenCL (NVIDIA, AMD and Intel cards on Windows and Linux, Apple's
 * GPUs on macOS; the library is loaded when the program runs, so nothing extra
 * is needed to build it). Stored answers of dataset v1 are reproduced to
 * 0.0003 % of E with the 1e-4 void and to 0.012 % with the 1e-6 void (16 cells of
 * 64^3, the worst ones) in about a fifteenth of the CPU time.
 *
 * When there is no GPU, or a solve fails, the caller solves on the CPU as before.
 */
namespace cellstiff {

struct GpuSolver {
    QString device;   ///< the GPU's name ("Apple M1 Max", "NVIDIA GeForce RTX 3060", ...)
    QString reason;   ///< why there is none (empty when available)
    bool available() const { return !device.isEmpty(); }
};

/**
 * Looked up at the first call (the OpenCL library and its devices: well under a
 * second), then remembered for the run; safe to call from any thread.
 * MATVIZ_GPU_SOLVER=0 turns the GPU solve off, MATVIZ_GPU_DEVICE=<part of the
 * name> picks one of several GPUs, MATVIZ_OPENCL_LIBRARY names the OpenCL library.
 */
GpuSolver gpuSolver();

/**
 * cellstiff::solve() on the GPU, same arguments and the same rules for `cancel`
 * (within ten solver steps) and `firstPass`. The six loads run together, so
 * `progress` gets load = -(1 + loads that have converged) and the solver steps of
 * that solve. `ok` false with an `error` (and not `cancelled`) when the GPU could
 * not give an answer (a grid of a size the FFT kernels do not take, too little
 * GPU memory, a driver error): solve on the CPU then. Solution::backend is the
 * GPU's name. Settings::threads are the CPU threads of the double-precision part.
 */
Solution solveOnGpu(const GpuSolver& gpu, const std::vector<uint8_t>& solid, int n, const propsearch::Law& material,
                    const Settings& settings = Settings(), const Progress& progress = Progress(),
                    const FirstPass& firstPass = FirstPass(), const std::atomic<bool>* cancel = nullptr);

} // namespace cellstiff

#endif // CELLSTIFFNESS_GPU_H
