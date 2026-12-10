// Stand-alone check of the GPU solver (fft_gpu_solver.h, no Qt): solves the cells tools/neural/check_gpu_solver.py exports
// with the rule of the dataset and prints one JSON line per cell, which that script compares with the stored answers.
//
//   clang++ -O2 -std=c++17 -I. tools/neural/gpu_solver_check.cpp fft_gpu_solver.cpp opencl_runtime.cpp -o gpu_solver_check \
//       -Xpreprocessor -fopenmp -I/opt/homebrew/opt/libomp/include -L/opt/homebrew/opt/libomp/lib -lomp
//   (Linux / MinGW: g++ -O2 -std=c++17 -fopenmp -I. ... -ldl)
//   ./gpu_solver_check <list file> [tol]
//
// List file: one cell per line, "id n E_GPa nu aniso min_share path" (path: n^3 bytes, index (iz * n + iy) * n + ix,
// nonzero = solid). The material is the law of the dataset (Parameters::lawStiffnessPa: E and nu in the layer plane, E and
// G across the layers r times those); the void 1e-4 of the solid's C11, and once more with 1e-6 when the solid holds less
// than min_share of the strain energy in some load. C is printed in Pa, order xx, yy, zz, xy, yz, xz, engineering shear.
#include "fft_gpu_solver.h"
#include "matviz_homog.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

// Parameters::lawStiffnessPa: transversely isotropic about z, compliance in Voigt order 11, 22, 33, 23, 13, 12, inverted.
bool law(double eGpa, double nu, double r, double C[6][6])
{
    const double E = eGpa * 1e9, Gp = E / (2.0 * (1.0 + nu)), Gt = r * Gp;
    double A[6][12] = {};
    A[0][0] = A[1][1] = 1.0 / E;
    A[2][2] = 1.0 / (r * E);
    A[0][1] = A[1][0] = A[0][2] = A[2][0] = A[1][2] = A[2][1] = -nu / E;
    A[3][3] = A[4][4] = 1.0 / Gt;
    A[5][5] = 1.0 / Gp;
    for (int i = 0; i < 6; ++i) A[i][i + 6] = 1.0;
    for (int c = 0; c < 6; ++c) {
        int p = c;
        for (int i = c; i < 6; ++i)
            if (std::abs(A[i][c]) > std::abs(A[p][c])) p = i;
        if (A[p][c] == 0.0) return false;
        for (int j = 0; j < 12; ++j) std::swap(A[c][j], A[p][j]);
        const double v = A[c][c];
        for (int j = 0; j < 12; ++j) A[c][j] /= v;
        for (int i = 0; i < 6; ++i)
            if (i != c) {
                const double m = A[i][c];
                for (int j = 0; j < 12; ++j) A[i][j] -= m * A[c][j];
            }
    }
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 6; ++j) C[i][j] = A[i][j + 6];
    return true;
}

// Mandel (xx, yy, zz, yz, xz, xy), columns = loads -> symmetrised, pipeline order (xx, yy, zz, xy, yz, xz), engineering shear
void pipeline(const double M[6][6], double C[6][6])
{
    static const int perm[6] = { 0, 1, 2, 5, 3, 4 };
    const double s[6] = { 1.0, 1.0, 1.0, std::sqrt(2.0), std::sqrt(2.0), std::sqrt(2.0) };
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 6; ++j) {
            const int a = perm[i], b = perm[j];
            C[i][j] = 0.5 * (M[a][b] + M[b][a]) / (s[a] * s[b]);
        }
}

double minShare(const fftgpu::Result& r)
{
    double m = r.share[0];
    for (double v : r.share) m = std::min(m, v);
    return m;
}

int iterations(const fftgpu::Result& r)
{
    int t = 0;
    for (int v : r.iterations) t += v;
    return t;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2) {
        std::fprintf(stderr, "usage: gpu_solver_check <list file> [tol]\n");
        return 2;
    }
    const double tol = argc > 2 ? std::atof(argv[2]) : 1e-5;
    const fftgpu::Device dev = fftgpu::device();
    if (!dev.available) {
        std::fprintf(stderr, "no GPU: %s\n", dev.reason.c_str());
        return 1;
    }
    std::fprintf(stderr, "device %s (%s, %s), %zu MB\n", dev.name.c_str(), dev.version.c_str(), dev.platform.c_str(), dev.globalBytes >> 20);
    std::ifstream list(argv[1]);
    std::string line;
    while (std::getline(list, line)) {
        std::istringstream in(line);
        std::string id, path;
        int n = 0;
        double e = 0, nu = 0, r = 1, share = 0.985;
        if (!(in >> id >> n >> e >> nu >> r >> share >> path)) continue;
        std::vector<uint8_t> solid(size_t(n) * size_t(n) * size_t(n));
        std::ifstream(path, std::ios::binary).read(reinterpret_cast<char*>(solid.data()), std::streamsize(solid.size()));
        double voigt[6][6];
        if (!law(e, nu, r, voigt)) continue;
        const mvh::Mat6 M = mvh::aniso_grain_mandel(voigt, 0.0, 0.0, 0.0);
        fftgpu::Problem pb;
        pb.n = n;
        pb.solid = solid.data();
        pb.tol = tol;
        for (int i = 0; i < 6; ++i)
            for (int j = 0; j < 6; ++j) pb.Cs[i][j] = M[size_t(i)][size_t(j)];
        pb.voidEta = 1e-4;
        const fftgpu::Result first = fftgpu::solve(pb);
        if (!first.ok) {
            std::printf("{\"id\": \"%s\", \"error\": \"%s\"}\n", id.c_str(), first.error.c_str());
            std::fflush(stdout);
            continue;
        }
        fftgpu::Result last = first;
        int passes = 1;
        if (minShare(first) < share) {
            pb.voidEta = 1e-6;
            last = fftgpu::solve(pb);
            passes = 2;
        }
        double C[6][6];
        pipeline(last.C, C);
        double worst = 0.0;
        for (double v : last.residual) worst = std::max(worst, v);
        std::printf("{\"id\": \"%s\", \"n\": %d, \"eta\": %g, \"passes\": %d, \"share\": %.6f, \"share_first\": %.6f, \"iterations\": %d, "
                    "\"refinements\": %d, \"residual\": %.3e, \"converged\": %s, \"seconds\": %.3f, \"C\": [",
                    id.c_str(), n, pb.voidEta, passes, minShare(last), minShare(first), iterations(last) + (passes == 2 ? iterations(first) : 0),
                    last.refinements, worst, last.converged ? "true" : "false", last.seconds + (passes == 2 ? first.seconds : 0.0));
        for (int i = 0; i < 6; ++i)
            for (int j = 0; j < 6; ++j) std::printf("%s%.10e", i + j ? ", " : "", C[i][j]);
        std::printf("]}\n");
        std::fflush(stdout);
    }
    return 0;
}
