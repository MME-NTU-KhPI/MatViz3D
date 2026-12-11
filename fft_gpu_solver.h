#ifndef FFT_GPU_SOLVER_H
#define FFT_GPU_SOLVER_H

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

/**
 * The stiffness of a solid / void voxel cell on the GPU: the six unit loads of
 * FFTSolverSession's stiffness run, solved together on the graphics card.
 *
 * Same equations as the program's CPU solver with the settings of dataset v1
 * (fft_homog.hpp, cellstiffness.cpp): the unknown is the zero-mean compatible
 * strain fluctuation e of the periodic cell, strain = E + e for a unit load E;
 * conjugate gradients on A e = G : C : e with b = -A E, G the compatibility
 * projection in Fourier space with Willot's rotated wave vectors
 * xi_j = sin(pi q_j / n) prod_{m != j} cos(pi q_m / n) (the cosine 0 at the
 * Nyquist index); the void is an isotropic phase of E = voidEta x C11 of the
 * solid with nu 0.3; a load stops at |r| / |b| < tol.
 *
 * The GPU part is OpenCL (opencl_runtime.h): NVIDIA, AMD and Intel cards on
 * Windows and Linux, Apple's GPUs on macOS, loaded when the program runs. The
 * kernels are the program's own, no FFT library: the six loads are packed in
 * pairs into three complex fields per strain component (load 2k the real part,
 * 2k + 1 the imaginary part; G is real and even in the wave vector, so the two
 * halves do not mix), 18 complex fields of n^3 in all, transformed by a mixed-
 * radix Stockham FFT (radices 4, 2, 3, 5, 7) along x, y and z, one pass per axis
 * in the work-group's local memory. The projection is applied mode by mode from
 * the wave vector (no stored operator). The CG scalars stay on the GPU; the host
 * reads them every 10 steps (progress, stop, convergence).
 *
 * Precision: the GPU computes in single precision (Apple's GPUs have no double).
 * That reaches the tolerance while the void is 1e-4 of the solid. With a softer
 * void the residual the CG recurrence carries drifts from the true one, so below
 * a void of 1e-5 - and whenever the plain solve misses the tolerance - the true
 * residual b - A e is computed in double precision on the CPU (the same operator
 * with fft_homog.hpp's FFT) and the GPU solves only the corrections, each to
 * 1e-3 of its right side (iterative refinement, at most 12 rounds). The same
 * scheme as tools/neural/gpu_stiffness.py, which it replaces in the program.
 *
 * Pure C++ (no Qt), safe to call from any thread; solves are serialised.
 */
namespace fftgpu {

/// The GPU the solver runs on. Looked up once per run.
struct Device {
    bool available = false;
    std::string name;       ///< "Apple M1 Max", "NVIDIA GeForce RTX 3060", ...
    std::string vendor;
    std::string version;    ///< "OpenCL 1.2"
    std::string platform;
    size_t globalBytes = 0;
    size_t maxAllocBytes = 0;
    size_t localBytes = 0;
    std::string reason;     ///< why there is none (empty when available)
};

/**
 * The device, looked up at the first call. MATVIZ_GPU_SOLVER=0 turns the GPU
 * off; MATVIZ_GPU_DEVICE=<part of the name> picks a device when there are
 * several (else a card with its own memory before an integrated one, then the
 * larger memory). The library itself: see opencl_runtime.h.
 */
Device device();

/// Grid sizes the FFT kernels take: n = 2^a 3^b 5^c 7^d from 2 to 1024.
bool supportedSize(int n);

/// The OpenCL source of the kernels for a grid of n with `pairs` packed load
/// pairs, as handed to the driver (no device needed; tests check its numbers).
std::string kernelSource(int n, int pairs = 3);

/// GPU memory one solve of an n^3 cell takes with `loads` loads at once (four vectors of 12 floats per voxel per
/// pair of loads, and the phase of every voxel).
size_t bytesNeeded(int n, int loads = 6);

using Mat6 = std::array<std::array<double, 6>, 6>;
using Vec6 = std::array<double, 6>;

/**
 * Any number of load cases on a cell of any number of phases: the general form the Stress Analysis window
 * uses (polycrystals with a rotated stiffness per grain, composites of several constituents, porous cells).
 *
 * Same equations as FFTHomogenizer's CG scheme (fft_homog.hpp): strain = E + e, e the zero-mean compatible
 * fluctuation, conjugate gradients on G : C : e = -G : C : E, G the compatibility projection of the chosen
 * discretization - Willot's rotated wave vector or the continuous one of Moulinec-Suquet. For the continuous
 * one the projection of a mode with a Nyquist index is averaged with its mirror mode, which is what taking the
 * real part of the inverse transform does in the CPU solver, so both converge to the same strain field.
 */
struct Batch {
    int n = 0;
    const int32_t* phase = nullptr;   ///< n^3 phase indices into `materials`, index (iz * n + iy) * n + ix
    std::vector<Mat6> materials;      ///< Mandel stiffness per phase (Pa), components xx, yy, zz, yz, xz, xy
    std::vector<Vec6> loads;          ///< 1..6 macro strains, Mandel components
    bool rotated = true;              ///< Willot's rotated scheme, else the continuous Green operator
    double tol = 1e-5;                ///< per load: |b - A e| / |b| < tol
    int maxIter = 10000;              ///< CG steps per load, refinement included
    /// Refine in double precision on the CPU when the softest phase present is below this share of the
    /// stiffest (C11 against C11): a porous cell with a 1e-6 void. Above it one single-precision run is enough.
    double refineBelowContrast = 1e-5;
    int softPhase = -1;               ///< phase whose share of the strain energy is reported apart (the void), -1 none
    bool keepStrain = true;           ///< return the strain field of every load
};

struct BatchResult {
    bool ok = false;
    bool cancelled = false;
    std::string error;
    std::vector<Vec6> meanStress;              ///< per load, Mandel, Pa (the mean over the whole cell)
    std::vector<std::vector<float>> strain;    ///< per load: total strain E + e, 6 Mandel components of n^3, c * n^3 + v
    std::vector<double> residual;              ///< per load |b - A e| / |b|
    std::vector<int> iterations;               ///< per load CG steps
    std::vector<double> softShare;             ///< per load share of the strain energy outside `softPhase`
    bool converged = false;
    int refinements = 0;
    double seconds = 0.0;
    std::string device;
};

/// Per load: (load, CG steps so far, relative residual estimate). Called every ten steps from the solving thread.
using LoadProgress = std::function<void(int load, int steps, double residual)>;

/**
 * Solves the loads of `batch`, up to six at once (two per complex field). Memory: when the six do not fit the GPU
 * or 3 GB of host memory together, they are solved two at a time. `cancel` ends the solve within ten CG steps.
 */
BatchResult solveBatch(const Batch& batch, const LoadProgress& progress = LoadProgress(),
                       const std::atomic<bool>* cancel = nullptr);

struct Problem {
    int n = 0;
    const uint8_t* solid = nullptr;   ///< n^3 bytes, index (iz * n + iy) * n + ix, nonzero = solid
    double Cs[6][6] = {};             ///< the solid, Pa, Mandel components in the order xx, yy, zz, yz, xz, xy
    double voidEta = 1e-4;            ///< the void: isotropic, E = voidEta x Cs[0][0], nu 0.3
    double tol = 1e-5;                ///< per load: |b - A e| / |b| < tol
    int maxIter = 10000;              ///< CG steps per load, refinement included
    double refineBelowEta = 1e-5;     ///< refine in double precision when voidEta is below this
};

struct Result {
    bool ok = false;           ///< C holds a solved stiffness (converged or not)
    bool cancelled = false;
    std::string error;         ///< why there is no answer
    double C[6][6] = {};       ///< Pa, Mandel, column j = mean stress of the unit Mandel strain j (not symmetrised)
    double share[6] = {};      ///< solid share of the strain energy, per load
    double residual[6] = {};   ///< |b - A e| / |b| per load (double precision when refined)
    int iterations[6] = {};    ///< CG steps per load
    bool converged = false;    ///< every load below tol
    int refinements = 0;       ///< rounds of the double-precision refinement (0 = plain solve)
    double seconds = 0.0;
    std::string device;
};

/// steps: CG steps of this solve so far (all rounds); residual: the largest relative residual; done: loads below tol.
using Progress = std::function<void(int steps, double residual, int done)>;

/**
 * Solves the six unit loads. `cancel`, when it turns true, ends the solve
 * within ten CG steps with `cancelled` and no answer. The CPU part of the
 * refinement uses the calling thread's OpenMP threads.
 */
Result solve(const Problem& problem, const Progress& progress = Progress(), const std::atomic<bool>* cancel = nullptr);

} // namespace fftgpu

#endif // FFT_GPU_SOLVER_H
