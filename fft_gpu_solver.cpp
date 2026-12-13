#include "fft_gpu_solver.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <vector>

#include "fft_homog.hpp"
#include "opencl_runtime.h"

namespace fftgpu {

namespace {

using namespace clrt;
using cf = std::complex<float>;
using cd = std::complex<double>;

constexpr int kMaxPairs = 3;      // six loads, two per complex field
constexpr int kCheckEvery = 10;   // CG steps between two reads of the scalars on the host
constexpr int kOuterRounds = 12;  // refinement rounds
constexpr double kInnerTol = 1e-3;    // the most a correction is asked to reduce its right side by
constexpr double kFloatFloor = 1e-5;  // the tightest tolerance a single-precision CG run is given
constexpr int kRoundSteps = 2000;     // CG steps of one round at most: a badly conditioned cell (the continuous scheme on
                                      // pores) stalls in single precision, a fresh round from the true residual goes on
constexpr double kVoidNu = 0.3;
constexpr double kHillTol = 1e-3;         // the most <strain : stress> may miss E : <stress> (share of the largest work)
constexpr double kTableContrast = 1e-3;   // softest / stiffest C11 from which the Nyquist modes take the projector table

// ---------------------------------------------------------------------------------------------------------------
// The kernels. The host puts the sizes in front as defines (N, N3, LINES, WG, GROUPS, PAIRS, FIELDS), the constant
// tables of the odd radices and the sequence of FFT stages (STAGES, FINAL).
//
// Fields: FIELDS = 6 x PAIRS complex fields of N3 values one after the other, field = pair * 6 + strain component
// (Mandel order xx, yy, zz, yz, xz, xy), voxel index (iz * N + iy) * N + ix; the real part is load 2 * pair, the
// imaginary part load 2 * pair + 1. The CG scalars of up to six loads live in `st` (offsets ST_*); a load without a
// right side is inactive from the start.
// ---------------------------------------------------------------------------------------------------------------
const char* const kKernelSource = R"CLC(
typedef float2 cf;

#define ST_RR 0
#define ST_BN 6
#define ST_REL 12
#define ST_ALPHA 18
#define ST_BETA 24
#define ST_ACTIVE 30
#define ST_ITERS 36
#define ST_SCALE 42
#define ST_SIZE 48

cf cmul(cf a, cf b) { return (cf)(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }
// a times -i (forward transform) or +i (inverse)
cf rot(cf a, int inv) { return inv ? (cf)(-a.y, a.x) : (cf)(a.y, -a.x); }

void dft2(cf* v, int inv) { const cf a = v[0], b = v[1]; v[0] = a + b; v[1] = a - b; }
void dft3(cf* v, int inv)
{
    const float c = -0.5f, s = 0.866025403784438647f;   // cos and sin of 2 pi / 3
    const cf a = v[1] + v[2], m = v[0] + c * a, r = s * rot(v[1] - v[2], inv);
    v[0] = v[0] + a; v[1] = m + r; v[2] = m - r;
}
void dft4(cf* v, int inv)
{
    const cf t0 = v[0] + v[2], t1 = v[0] - v[2], t2 = v[1] + v[3], t3 = rot(v[1] - v[3], inv);
    v[0] = t0 + t2; v[1] = t1 + t3; v[2] = t0 - t2; v[3] = t1 - t3;
}
#define DEFINE_ODD_DFT(R)                                                                       \
void dft##R(cf* v, int inv)                                                              \
{                                                                                               \
    cf o[R];                                                                                    \
    for (int s = 0; s < R; ++s) {                                                               \
        cf acc = v[0];                                                                          \
        for (int q = 1; q < R; ++q) {                                                           \
            const int k = (q * s) % R;                                                          \
            acc += cmul(v[q], (cf)(COS##R[k], inv ? SIN##R[k] : -SIN##R[k]));                   \
        }                                                                                       \
        o[s] = acc;                                                                             \
    }                                                                                           \
    for (int s = 0; s < R; ++s) v[s] = o[s];                                                    \
}
DEFINE_ODD_DFT(5)
DEFINE_ODD_DFT(7)

// One Stockham stage of radix R for the LINES lines of the work-group, from -> to (local memory); Ns = product of the
// radices before it. tw[k] = exp(-2 pi i k / N), conjugated for the inverse.
#define DEFINE_STAGE(R)                                                                         \
void stage##R(__local cf* from, __local cf* to, int Ns, __global const cf* tw, int inv, int lid) \
{                                                                                               \
    for (int b = lid; b < LINES * (N / R); b += WG) {                                           \
        const int l = b / (N / R), j = b - l * (N / R);                                         \
        __local cf* src = from + l * N;                                                           \
        __local cf* dst = to + l * N;                                                          \
        const int k = j % Ns, step = (N / (Ns * R)) * k;                                        \
        cf v[R];                                                                                \
        v[0] = src[j];                                                                          \
        for (int r = 1; r < R; ++r) {                                                           \
            cf w = tw[r * step];                                                                \
            if (inv) w.y = -w.y;                                                                \
            v[r] = cmul(src[j + r * (N / R)], w);                                               \
        }                                                                                       \
        dft##R(v, inv);                                                                         \
        const int base = (j / Ns) * Ns * R + k;                                                 \
        for (int r = 0; r < R; ++r) dst[base + r * Ns] = v[r];                                  \
    }                                                                                           \
}
DEFINE_STAGE(2)
DEFINE_STAGE(3)
DEFINE_STAGE(4)
DEFINE_STAGE(5)
DEFINE_STAGE(7)

// Element i of line `line` along `axis` in one field. Lines along y and z: consecutive lines are consecutive x, so a
// work-group of LINES lines reads LINES neighbouring values at a time.
size_t at(int axis, int line, int i)
{
    if (axis == 0) return (size_t)line * N + i;
    if (axis == 1) { const int z = line / N, x = line - z * N; return ((size_t)z * N + i) * N + x; }
    return (size_t)i * (N * N) + line;
}

// The 1-D transforms of all FIELDS fields along one axis (unnormalised), LINES lines per work-group.
__kernel void fft(__global cf* data, __global const cf* tw, int axis, int inv)
{
    __local cf A[LINES * N];
    __local cf B[LINES * N];
    const int lid = get_local_id(0);
    const int per = (N * N) / LINES;
    const int g = get_group_id(0);
    const int f = g / per;
    const int line0 = (g - f * per) * LINES;
    __global cf* fld = data + (size_t)f * N3;
    for (int q = lid; q < LINES * N; q += WG) {
        int l, i;
        if (axis == 0) { l = q / N; i = q - l * N; } else { i = q / LINES; l = q - i * LINES; }
        A[l * N + i] = fld[at(axis, line0 + l, i)];
    }
    barrier(CLK_LOCAL_MEM_FENCE);
    STAGES
    for (int q = lid; q < LINES * N; q += WG) {
        int l, i;
        if (axis == 0) { l = q / N; i = q - l * N; } else { i = q / LINES; l = q - i * LINES; }
        fld[at(axis, line0 + l, i)] = FINAL[l * N + i];
    }
}

// s = C(x) : x with the Mandel stiffness of the voxel's phase (lib: 36 floats per phase).
__kernel void stress(__global const cf* x, __global cf* s, __global const int* ph, __global const float* lib)
{
    const int v = get_global_id(0);
    if (v >= N3) return;
    __global const float* C = lib + (size_t)ph[v] * 36;
    float c[36];
    for (int k = 0; k < 36; ++k) c[k] = C[k];
    for (int p = 0; p < PAIRS; ++p) {
        cf e[6];
        for (int k = 0; k < 6; ++k) e[k] = x[(size_t)(p * 6 + k) * N3 + v];
        for (int i = 0; i < 6; ++i) {
            cf a = (cf)(0.0f, 0.0f);
            for (int j = 0; j < 6; ++j) a += c[i * 6 + j] * e[j];
            s[(size_t)(p * 6 + i) * N3 + v] = a;
        }
    }
}

// The projection of one mode as a 6 x 6 matrix of Mandel components, P_ab = T_a : G(T_b) = 2 (T_a d) . (T_b d) -
// (d T_a d)(d T_b d) for the basis tensors T_a, d the unit wave vector, times `scale`; built so that it is exactly
// symmetric in single precision too: CG on a cell with a 1e-6 void stalls when the operator's rounding is not
// symmetric (a 64^3 mycelium cell: rounds of 2 500 steps that gained a factor 2 instead of 1e-3). `wgt` multiplies
// it into P (P += wgt x projection). Returns 0 when the wave vector vanishes.
int add_projection(float d0, float d1, float d2, float wgt, float P[6][6])
{
    const float q2 = d0 * d0 + d1 * d1 + d2 * d2;
    if (q2 == 0.0f) return 0;
    const float inv = 1.0f / sqrt(q2);
    d0 *= inv; d1 *= inv; d2 *= inv;
    const float h = 0.707106781186547524f, r2 = 1.41421356237309505f;
    const float u[6][3] = { { d0, 0.0f, 0.0f }, { 0.0f, d1, 0.0f }, { 0.0f, 0.0f, d2 },
                            { 0.0f, h * d2, h * d1 }, { h * d2, 0.0f, h * d0 }, { h * d1, h * d0, 0.0f } };
    const float wv[6] = { d0 * d0, d1 * d1, d2 * d2, r2 * (d1 * d2), r2 * (d0 * d2), r2 * (d0 * d1) };
    for (int i = 0; i < 6; ++i)
        for (int j = i; j < 6; ++j) {
            const float v = wgt * (2.0f * (u[i][0] * u[j][0] + u[i][1] * u[j][1] + u[i][2] * u[j][2]) - wv[i] * wv[j]);
            P[i][j] += v;
            if (j != i) P[j][i] += v;
        }
    return 1;
}

// The compatibility projection of every Fourier mode, in place, times `scale` (1 / N3 for the inverse transform):
// g = d (x) (tau d) + (tau d) (x) d - (d . tau . d) d (x) d, d the unit wave vector (rotated: rs = sin, rc = cos;
// continuous: rs = the frequency, rc = 1); 0 where it vanishes. A mode with a Nyquist index (the mirror of index k
// is N - k, the Nyquist index is its own mirror): with the rotated wave vector the mode's projection equals its
// mirror's; with the continuous one (QTABLE 1) the mode takes the orthogonal projector onto the range of the mean
// of the two, precomputed on the host (qn, 36 floats per slot, see nyquistSlot()) - real and even, as the two loads
// sharing a complex field need; used for cells without a soft phase, where it has the CPU's solution (see
// nyquistTable() and solveBatch()); a porous cell keeps the mean of the two projections (QTABLE 0).
int nyquist_slot(int ix, int iy, int iz)
{
    const int h = N / 2;
    if (ix == h) return iy * N + iz;
    if (iy == h) return N * N + iz * N + ix;
    return 2 * N * N + iy * N + ix;
}

__kernel void project(__global cf* w, __global const float* rs, __global const float* rc, __global const float* qn, float scale)
{
    const int m = get_global_id(0);
    if (m >= N3) return;
    const int ix = m % N, iy = (m / N) % N, iz = m / (N * N);
    const size_t F = (size_t)N3;
    float P[6][6];
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 6; ++j) P[i][j] = 0.0f;
    const int nyq = (N % 2 == 0) && (2 * ix == N || 2 * iy == N || 2 * iz == N);
    int any = 0;
    if (QTABLE && nyq) {
        __global const float* q = qn + (size_t)nyquist_slot(ix, iy, iz) * 36;
        for (int i = 0; i < 6; ++i)
            for (int j = 0; j < 6; ++j) {
                P[i][j] = scale * q[i * 6 + j];
                if (P[i][j] != 0.0f) any = 1;
            }
    } else {
        any = add_projection(rs[ix] * rc[iy] * rc[iz], rc[ix] * rs[iy] * rc[iz], rc[ix] * rc[iy] * rs[iz], scale, P);
    }
    if (!any) {
        for (int f = 0; f < FIELDS; ++f) w[(size_t)f * F + m] = (cf)(0.0f, 0.0f);
        return;
    }
    for (int p = 0; p < PAIRS; ++p) {
        __global cf* b = w + (size_t)(p * 6) * F + m;
        cf t[6];
        for (int c = 0; c < 6; ++c) t[c] = b[(size_t)c * F];
        for (int i = 0; i < 6; ++i) {
            cf o = (cf)(0.0f, 0.0f);
            for (int j = 0; j < 6; ++j) o += P[i][j] * t[j];
            b[(size_t)i * F] = o;
        }
    }
}

// a = b = src (the right side and the first search direction), x = 0
__kernel void start(__global const cf* src, __global cf* a, __global cf* b, __global cf* x)
{
    const int v = get_global_id(0);
    if (v >= N3) return;
    for (int f = 0; f < FIELDS; ++f) {
        const size_t i = (size_t)f * N3 + v;
        const cf y = src[i];
        a[i] = y; b[i] = y; x[i] = (cf)(0.0f, 0.0f);
    }
}

void reduce6(float* s, __local float* red, __global float* partial)
{
    const int lid = get_local_id(0);
    for (int l = 0; l < 6; ++l) red[l * WG + lid] = s[l];
    barrier(CLK_LOCAL_MEM_FENCE);
    for (int w = WG / 2; w > 0; w >>= 1) {
        if (lid < w)
            for (int l = 0; l < 6; ++l) red[l * WG + lid] += red[l * WG + lid + w];
        barrier(CLK_LOCAL_MEM_FENCE);
    }
    if (lid == 0)
        for (int l = 0; l < 6; ++l) partial[get_group_id(0) * 6 + l] = red[l * WG];
}

// per load: sum of a . b, one partial sum per work-group (GROUPS groups)
__kernel void dot6(__global const cf* a, __global const cf* b, __global float* partial)
{
    __local float red[6 * WG];
    float s[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    for (int v = get_global_id(0); v < N3; v += get_global_size(0))
        for (int p = 0; p < PAIRS; ++p)
            for (int c = 0; c < 6; ++c) {
                const size_t i = (size_t)(p * 6 + c) * N3 + v;
                const cf x = a[i], y = b[i];
                s[2 * p] += x.x * y.x;
                s[2 * p + 1] += x.y * y.y;
            }
    reduce6(s, red, partial);
}

// x += alpha p, r -= alpha A p, and the partial sums of r . r
__kernel void update_xr(__global cf* x, __global cf* r, __global const cf* p, __global const cf* ap, __global const float* st,
                        __global float* partial)
{
    __local float red[6 * WG];
    cf al[PAIRS];
    for (int q = 0; q < PAIRS; ++q) al[q] = (cf)(st[ST_ALPHA + 2 * q], st[ST_ALPHA + 2 * q + 1]);
    float s[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    for (int v = get_global_id(0); v < N3; v += get_global_size(0))
        for (int q = 0; q < PAIRS; ++q)
            for (int c = 0; c < 6; ++c) {
                const size_t i = (size_t)(q * 6 + c) * N3 + v;
                x[i] += al[q] * p[i];
                const cf rn = r[i] - al[q] * ap[i];
                r[i] = rn;
                s[2 * q] += rn.x * rn.x;
                s[2 * q + 1] += rn.y * rn.y;
            }
    reduce6(s, red, partial);
}

// p = beta p + r
__kernel void update_p(__global cf* p, __global const cf* r, __global const float* st)
{
    const int v = get_global_id(0);
    if (v >= N3) return;
    for (int q = 0; q < PAIRS; ++q) {
        const cf be = (cf)(st[ST_BETA + 2 * q], st[ST_BETA + 2 * q + 1]);
        for (int c = 0; c < 6; ++c) {
            const size_t i = (size_t)(q * 6 + c) * N3 + v;
            p[i] = be * p[i] + r[i];
        }
    }
}

float total(__global const float* partial, int l)
{
    float s = 0.0f;
    for (int g = 0; g < GROUPS; ++g) s += partial[g * 6 + l];
    return s;
}

// One work-item per load. A load whose right side is 0 is done from the start (its answer is e = 0).
__kernel void cg_init(__global const float* partial, __global float* st)
{
    const int l = get_global_id(0);
    if (l >= 6) return;
    const float rr = total(partial, l), bn = sqrt(rr);
    const int active = bn > 0.0f;
    st[ST_RR + l] = rr; st[ST_BN + l] = bn; st[ST_REL + l] = active ? 1.0f : 0.0f;
    st[ST_ALPHA + l] = 0.0f; st[ST_BETA + l] = 0.0f; st[ST_ACTIVE + l] = active ? 1.0f : 0.0f; st[ST_ITERS + l] = 0.0f;
    st[ST_SCALE + l] = 1.0f;
}

// alpha = r.r / p.Ap; a load stops at a breakdown (p.Ap <= 0: the precision is used up)
__kernel void cg_alpha(__global const float* partial, __global float* st)
{
    const int l = get_global_id(0);
    if (l >= 6) return;
    const float pap = total(partial, l);
    const int active = st[ST_ACTIVE + l] > 0.5f && pap > 0.0f;
    st[ST_ACTIVE + l] = active ? 1.0f : 0.0f;
    st[ST_ALPHA + l] = active ? st[ST_RR + l] / pap : 0.0f;
}

__kernel void cg_beta(__global const float* partial, __global float* st, float tol)
{
    const int l = get_global_id(0);
    if (l >= 6) return;
    const float rn = total(partial, l);
    int active = st[ST_ACTIVE + l] > 0.5f;
    if (active) { st[ST_REL + l] = sqrt(rn) / st[ST_BN + l]; st[ST_ITERS + l] += 1.0f; }
    active = active && st[ST_REL + l] >= tol;
    st[ST_ACTIVE + l] = active ? 1.0f : 0.0f;
    st[ST_BETA + l] = active ? rn / st[ST_RR + l] : 0.0f;
    if (active) st[ST_RR + l] = rn;
}

// Two loads share a complex field, and the rounding of the FFT spreads over both halves: once one load has converged
// and its partner has not, the partner's rounding swamps it (a 64^3 cell: true residual 1.4e-3 where the recurrence read
// 1e-5). So every few steps each load's x, r and p are scaled to |r| = 1; CG does not change under that, and the
// accumulated factor (ST_SCALE) is divided out of x at the end.
float load_scale(__global const float* st, int l)
{
    const float rr = st[ST_RR + l];
    return rr > 1e-30f && rr < 1e30f ? rsqrt(rr) : 1.0f;
}

__kernel void rescale(__global cf* x, __global cf* r, __global cf* p, __global const float* st)
{
    const int v = get_global_id(0);
    if (v >= N3) return;
    for (int q = 0; q < PAIRS; ++q) {
        const cf c = (cf)(load_scale(st, 2 * q), load_scale(st, 2 * q + 1));
        for (int k = 0; k < 6; ++k) {
            const size_t i = (size_t)(q * 6 + k) * N3 + v;
            x[i] *= c; r[i] *= c; p[i] *= c;
        }
    }
}

__kernel void rescale_state(__global float* st)
{
    const int l = get_global_id(0);
    if (l >= 6) return;
    const float c = load_scale(st, l);
    st[ST_RR + l] *= c * c; st[ST_BN + l] *= c; st[ST_SCALE + l] *= c;
}
)CLC";

enum { ST_RR = 0, ST_BN = 6, ST_REL = 12, ST_ACTIVE = 30, ST_ITERS = 36, ST_SCALE = 42, ST_SIZE = 48 };

std::vector<int> radixPlan(int n)
{
    std::vector<int> out;
    int m = n;
    for (int r : { 4, 2, 3, 5, 7 })
        while (m % r == 0) { out.push_back(r); m /= r; }
    if (m != 1) out.clear();
    return out;
}

std::string lower(std::string s)
{
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string trimmed(std::string s)
{
    while (!s.empty() && (s.back() == '\0' || std::isspace(static_cast<unsigned char>(s.back())))) s.pop_back();
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}

// ---------------------------------------------------------------------------------------------------------------
// The device, its context and queue: made once, kept for the life of the program (released by the driver at exit).
// ---------------------------------------------------------------------------------------------------------------
struct Program {
    int n = 0, pairs = 0, lines = 0, wg = 0, groups = 0;
    cl_program program = nullptr;
    cl_kernel fft = nullptr, stress = nullptr, project = nullptr, start = nullptr, dot = nullptr,
              updateXR = nullptr, updateP = nullptr, cgInit = nullptr, cgAlpha = nullptr, cgBeta = nullptr, rescale = nullptr,
              rescaleState = nullptr;
};

struct Context {
    const Api* cl = nullptr;
    Device info;
    cl_platform_id platform = nullptr;
    cl_device_id device = nullptr;
    cl_context context = nullptr;
    cl_command_queue queue = nullptr;
    size_t maxWorkGroup = 0;
    std::mutex solving;                       // one solve at a time
    std::map<std::array<int, 3>, Program> programs;   // by grid size, pairs of loads and Nyquist table, built at the first solve
};

std::string deviceText(const Api* cl, cl_device_id d, cl_device_info what)
{
    size_t size = 0;
    if (cl->GetDeviceInfo(d, what, 0, nullptr, &size) != CL_SUCCESS || size == 0) return {};
    std::string s(size, '\0');
    cl->GetDeviceInfo(d, what, size, s.data(), nullptr);
    return trimmed(s);
}

template <typename T>
T deviceValue(const Api* cl, cl_device_id d, cl_device_info what)
{
    T v{};
    if (cl->GetDeviceInfo(d, what, sizeof(T), &v, nullptr) != CL_SUCCESS) return T{};
    return v;
}

// "OpenCL 1.2 ..." -> 12
int versionNumber(const std::string& v)
{
    int major = 0, minor = 0;
    if (std::sscanf(v.c_str(), "OpenCL %d.%d", &major, &minor) != 2) return 0;
    return major * 10 + minor;
}

Context* makeContext()
{
    auto* c = new Context;   // never deleted: releasing OpenCL objects while the driver unloads at exit can crash
    if (const char* off = std::getenv("MATVIZ_GPU_SOLVER"); off && std::string(off) == "0") {
        c->info.reason = "turned off by MATVIZ_GPU_SOLVER=0";
        return c;
    }
    std::string why;
    c->cl = load(&why);
    if (!c->cl) {
        c->info.reason = why;
        return c;
    }
    const Api* cl = c->cl;

    struct Candidate { cl_platform_id platform; cl_device_id device; Device info; bool unified; size_t wg; };
    std::vector<Candidate> found;
    std::string refused;
    cl_uint platforms = 0;
    if (cl->GetPlatformIDs(0, nullptr, &platforms) != CL_SUCCESS || platforms == 0) {
        c->info.reason = "no OpenCL platform (no GPU driver with OpenCL)";
        return c;
    }
    std::vector<cl_platform_id> pids(platforms);
    cl->GetPlatformIDs(platforms, pids.data(), nullptr);
    for (cl_platform_id p : pids) {
        size_t size = 0;
        std::string pname;
        if (cl->GetPlatformInfo(p, CL_PLATFORM_NAME, 0, nullptr, &size) == CL_SUCCESS && size > 0) {
            pname.assign(size, '\0');
            cl->GetPlatformInfo(p, CL_PLATFORM_NAME, size, pname.data(), nullptr);
            pname = trimmed(pname);
        }
        cl_uint count = 0;
        if (cl->GetDeviceIDs(p, CL_DEVICE_TYPE_GPU, 0, nullptr, &count) != CL_SUCCESS || count == 0) continue;
        std::vector<cl_device_id> dids(count);
        cl->GetDeviceIDs(p, CL_DEVICE_TYPE_GPU, count, dids.data(), nullptr);
        for (cl_device_id d : dids) {
            Candidate k{ p, d, Device{}, false, 0 };
            k.info.name = deviceText(cl, d, CL_DEVICE_NAME);
            k.info.vendor = deviceText(cl, d, CL_DEVICE_VENDOR);
            k.info.version = deviceText(cl, d, CL_DEVICE_VERSION);
            k.info.platform = pname;
            k.info.globalBytes = size_t(deviceValue<cl_ulong>(cl, d, CL_DEVICE_GLOBAL_MEM_SIZE));
            k.info.maxAllocBytes = size_t(deviceValue<cl_ulong>(cl, d, CL_DEVICE_MAX_MEM_ALLOC_SIZE));
            k.info.localBytes = size_t(deviceValue<cl_ulong>(cl, d, CL_DEVICE_LOCAL_MEM_SIZE));
            k.unified = deviceValue<cl_bool>(cl, d, CL_DEVICE_HOST_UNIFIED_MEMORY) != 0;
            k.wg = deviceValue<size_t>(cl, d, CL_DEVICE_MAX_WORK_GROUP_SIZE);
            const bool available = deviceValue<cl_bool>(cl, d, CL_DEVICE_AVAILABLE) != 0;
            std::string no;
            if (!available) no = "not available";
            else if (versionNumber(k.info.version) < 12) no = k.info.version + ", 1.2 needed";
            else if (k.info.localBytes < 16384) no = "too little local memory";
            else if (k.wg < 64) no = "work-groups too small";
            if (!no.empty()) {
                refused += (refused.empty() ? "" : "; ") + k.info.name + ": " + no;
                continue;
            }
            found.push_back(k);
        }
    }
    if (found.empty()) {
        c->info.reason = refused.empty() ? "no GPU among the OpenCL devices" : "no usable GPU (" + refused + ")";
        return c;
    }
    const Candidate* pick = nullptr;
    if (const char* named = std::getenv("MATVIZ_GPU_DEVICE"); named && *named) {
        for (const Candidate& k : found)
            if (lower(k.info.name).find(lower(named)) != std::string::npos) { pick = &k; break; }
        if (!pick) {
            c->info.reason = std::string("no GPU named \"") + named + "\" (MATVIZ_GPU_DEVICE)";
            return c;
        }
    } else {
        // A card with its own memory before an integrated GPU, then the larger memory.
        pick = &*std::min_element(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) {
            if (a.unified != b.unified) return !a.unified;
            return a.info.globalBytes > b.info.globalBytes;
        });
    }

    cl_int err = CL_SUCCESS;
    const cl_context_properties props[] = { CL_CONTEXT_PLATFORM, reinterpret_cast<cl_context_properties>(pick->platform), 0 };
    cl_context context = cl->CreateContext(props, 1, &pick->device, nullptr, nullptr, &err);
    if (!context || err != CL_SUCCESS) {
        c->info.reason = pick->info.name + ": the OpenCL context could not be made, " + errorName(err);
        return c;
    }
    cl_command_queue queue = cl->CreateCommandQueue(context, pick->device, 0, &err);
    if (!queue || err != CL_SUCCESS) {
        c->info.reason = pick->info.name + ": the OpenCL queue could not be made, " + errorName(err);
        return c;
    }
    c->platform = pick->platform;
    c->device = pick->device;
    c->context = context;
    c->queue = queue;
    c->maxWorkGroup = pick->wg;
    c->info = pick->info;
    c->info.available = true;
    return c;
}

Context& context()
{
    static Context* c = nullptr;
    static std::once_flag once;
    std::call_once(once, [] { c = makeContext(); });
    return *c;
}

void check(cl_int err, const char* what)
{
    if (err != CL_SUCCESS) throw std::runtime_error(std::string(what) + ": " + errorName(err));
}

std::string number(double v)
{
    char buffer[40];
    std::snprintf(buffer, sizeof buffer, "%.9e", v);
    return buffer;
}


std::string generatedSource(int n, int pairs, int qtable, int lines, int wg, int groups)
{
    std::string s;
    s += "#define N " + std::to_string(n) + "\n";
    s += "#define N3 " + std::to_string(n * n * n) + "\n";
    s += "#define LINES " + std::to_string(lines) + "\n";
    s += "#define WG " + std::to_string(wg) + "\n";
    s += "#define GROUPS " + std::to_string(groups) + "\n";
    s += "#define PAIRS " + std::to_string(pairs) + "\n";
    s += "#define FIELDS " + std::to_string(6 * pairs) + "\n";
    s += "#define QTABLE " + std::to_string(qtable) + "\n";
    for (int r : { 5, 7 }) {
        std::string cs = "__constant float COS" + std::to_string(r) + "[" + std::to_string(r) + "] = {";
        std::string sn = "__constant float SIN" + std::to_string(r) + "[" + std::to_string(r) + "] = {";
        for (int k = 0; k < r; ++k) {
            const double a = 2.0 * M_PI * k / r;
            cs += (k ? ", " : "") + number(std::cos(a)) + "f";
            sn += (k ? ", " : "") + number(std::sin(a)) + "f";
        }
        s += cs + "};\n" + sn + "};\n";
    }
    std::string stages;
    const char* from = "A";
    const char* to = "B";
    int ns = 1;
    for (int r : radixPlan(n)) {
        stages += "stage" + std::to_string(r) + "(" + from + ", " + to + ", " + std::to_string(ns)
                  + ", tw, inv, lid); barrier(CLK_LOCAL_MEM_FENCE); ";
        std::swap(from, to);
        ns *= r;
    }
    s += "#define STAGES " + stages + "\n";
    s += std::string("#define FINAL ") + from + "\n";
    return s + kKernelSource;
}

// Builds the kernels for grid n and `pairs` pairs of loads (once per combination). The work-group size is lowered
// when a kernel cannot take it.
Program& program(Context& c, int n, int pairs, int qtable)
{
    const std::array<int, 3> key{ n, pairs, qtable };
    auto it = c.programs.find(key);
    if (it != c.programs.end()) return it->second;
    const Api* cl = c.cl;

    // Lines per work-group: a divisor of n whose two local buffers fit in local memory (16 KB of the 32 KB most
    // GPUs have, so the reductions' buffer fits next to them on any device).
    const size_t budget = std::min<size_t>(c.info.localBytes, 32768) / 2;
    int lines = 0;
    for (int l = std::min(n, 32); l >= 1; --l)
        if (n % l == 0 && size_t(l) * size_t(n) * 16 <= budget) { lines = l; break; }
    if (lines == 0) throw std::runtime_error("the grid " + std::to_string(n) + " is too large for the GPU's local memory");

    int wg = 1;
    while (wg * 2 <= int(std::min<size_t>(256, c.maxWorkGroup))) wg *= 2;
    const size_t n3 = size_t(n) * size_t(n) * size_t(n);
    for (int attempt = 0; attempt < 4; ++attempt) {
        Program p;
        p.n = n;
        p.pairs = pairs;
        p.lines = lines;
        p.wg = wg;
        p.groups = int(std::min<size_t>(128, std::max<size_t>(1, (n3 + size_t(wg) - 1) / size_t(wg))));
        const std::string src = generatedSource(n, pairs, qtable, lines, wg, p.groups);
        const char* text = src.c_str();
        const size_t length = src.size();
        cl_int err = CL_SUCCESS;
        p.program = cl->CreateProgramWithSource(c.context, 1, &text, &length, &err);
        check(err, "clCreateProgramWithSource");
        err = cl->BuildProgram(p.program, 1, &c.device, "", nullptr, nullptr);
        if (err != CL_SUCCESS) {
            size_t size = 0;
            cl->GetProgramBuildInfo(p.program, c.device, CL_PROGRAM_BUILD_LOG, 0, nullptr, &size);
            std::string log(size, '\0');
            if (size) cl->GetProgramBuildInfo(p.program, c.device, CL_PROGRAM_BUILD_LOG, size, log.data(), nullptr);
            cl->ReleaseProgram(p.program);
            throw std::runtime_error("the GPU kernels did not build (" + errorName(err) + "): " + trimmed(log).substr(0, 1500));
        }
        size_t fits = size_t(wg);
        auto kernel = [&](const char* name) {
            cl_kernel k = cl->CreateKernel(p.program, name, &err);
            check(err, name);
            size_t most = 0;
            if (cl->GetKernelWorkGroupInfo(k, c.device, CL_KERNEL_WORK_GROUP_SIZE, sizeof most, &most, nullptr) == CL_SUCCESS && most > 0)
                fits = std::min(fits, most);
            return k;
        };
        p.fft = kernel("fft");
        p.stress = kernel("stress");
        p.project = kernel("project");
        p.start = kernel("start");
        p.dot = kernel("dot6");
        p.updateXR = kernel("update_xr");
        p.updateP = kernel("update_p");
        p.cgInit = kernel("cg_init");
        p.cgAlpha = kernel("cg_alpha");
        p.cgBeta = kernel("cg_beta");
        p.rescale = kernel("rescale");
        p.rescaleState = kernel("rescale_state");
        if (fits >= size_t(wg)) return c.programs.emplace(key, p).first->second;
        // A kernel needs more registers than the work-group allows: build again with smaller groups.
        for (cl_kernel k : { p.fft, p.stress, p.project, p.start, p.dot, p.updateXR, p.updateP, p.cgInit, p.cgAlpha, p.cgBeta, p.rescale, p.rescaleState })
            cl->ReleaseKernel(k);
        cl->ReleaseProgram(p.program);
        int smaller = 1;
        while (smaller * 2 <= int(fits)) smaller *= 2;
        if (smaller < 32) break;
        wg = smaller;
    }
    throw std::runtime_error("the GPU cannot run the solver's kernels with work-groups of 32 or more");
}

// o = G(d) : t for one mode (Mandel components, d not normalised); false when d vanishes
bool projectMode(double d0, double d1, double d2, const cd t[6], cd o[6])
{
    const double q2 = d0 * d0 + d1 * d1 + d2 * d2;
    if (q2 == 0.0) return false;
    const double u = 1.0 / std::sqrt(q2);
    d0 *= u; d1 *= u; d2 *= u;
    const double h = 1.0 / std::sqrt(2.0), r2 = std::sqrt(2.0);
    const cd t00 = t[0], t11 = t[1], t22 = t[2], t12 = h * t[3], t02 = h * t[4], t01 = h * t[5];
    const cd m0 = d0 * t00 + d1 * t01 + d2 * t02;
    const cd m1 = d0 * t01 + d1 * t11 + d2 * t12;
    const cd m2 = d0 * t02 + d1 * t12 + d2 * t22;
    const cd q = d0 * m0 + d1 * m1 + d2 * m2;
    o[0] = 2.0 * d0 * m0 - (d0 * d0) * q;
    o[1] = 2.0 * d1 * m1 - (d1 * d1) * q;
    o[2] = 2.0 * d2 * m2 - (d2 * d2) * q;
    o[3] = r2 * (d1 * m2 + d2 * m1 - (d1 * d2) * q);
    o[4] = r2 * (d0 * m2 + d2 * m0 - (d0 * d2) * q);
    o[5] = r2 * (d0 * m1 + d1 * m0 - (d0 * d1) * q);
    return true;
}

// The orthogonal projector onto the range of the symmetric 6 x 6 matrix M (Mandel), by cyclic Jacobi: the
// eigenvectors whose eigenvalue is above 1e-9 of the largest.
void rangeProjector(double M[6][6], double Q[6][6])
{
    double V[6][6] = {};
    for (int i = 0; i < 6; ++i) V[i][i] = 1.0;
    for (int sweep = 0; sweep < 30; ++sweep) {
        double off = 0.0;
        for (int i = 0; i < 6; ++i)
            for (int j = i + 1; j < 6; ++j) off += M[i][j] * M[i][j];
        if (off < 1e-30) break;
        for (int pp = 0; pp < 6; ++pp)
            for (int q = pp + 1; q < 6; ++q) {
                if (std::abs(M[pp][q]) < 1e-300) continue;
                const double th = 0.5 * (M[q][q] - M[pp][pp]) / M[pp][q];
                const double t = (th >= 0.0 ? 1.0 : -1.0) / (std::abs(th) + std::sqrt(th * th + 1.0));
                const double c = 1.0 / std::sqrt(t * t + 1.0), sn = t * c;
                for (int k = 0; k < 6; ++k) {
                    const double a = M[k][pp], b = M[k][q];
                    M[k][pp] = c * a - sn * b;
                    M[k][q] = sn * a + c * b;
                }
                for (int k = 0; k < 6; ++k) {
                    const double a = M[pp][k], b = M[q][k];
                    M[pp][k] = c * a - sn * b;
                    M[q][k] = sn * a + c * b;
                }
                for (int k = 0; k < 6; ++k) {
                    const double a = V[k][pp], b = V[k][q];
                    V[k][pp] = c * a - sn * b;
                    V[k][q] = sn * a + c * b;
                }
            }
    }
    double top = 0.0;
    for (int i = 0; i < 6; ++i) top = std::max(top, std::abs(M[i][i]));
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 6; ++j) {
            double acc = 0.0;
            for (int k = 0; k < 6; ++k)
                if (std::abs(M[k][k]) > 1e-9 * top) acc += V[i][k] * V[j][k];
            Q[i][j] = acc;
        }
}


// Slot of a mode with a Nyquist index in the table of nyquistTable() (as the kernel's nyquist_slot()); 3 n^2 slots.
size_t nyquistSlot(int ix, int iy, int iz, int n)
{
    const int h = n / 2;
    if (ix == h) return size_t(iy) * size_t(n) + size_t(iz);
    if (iy == h) return size_t(n) * size_t(n) + size_t(iz) * size_t(n) + size_t(ix);
    return 2 * size_t(n) * size_t(n) + size_t(iy) * size_t(n) + size_t(ix);
}

/**
 * The projector of every mode with a Nyquist index for the continuous wave vector on an even grid: 36 numbers per
 * slot (Mandel, row-major). The CPU solver takes the real part of the inverse transform, which at such a mode
 * applies M = (G(d) + G(d')) / 2, d' the wave vector of the mirror mode; M is symmetric and positive semi-definite
 * but not a projection, and the conjugate gradients on G C e = b need thousands of steps on it in double precision
 * and do not converge in single precision (a porous octet cell at 32^3: 3 000 - 15 000 steps on the CPU). Its null
 * space is that of Q, the orthogonal projector onto its range, so M C (E + e) = 0 and Q C (E + e) = 0 have the same
 * solutions e in the range of Q - which is where the CPU's iterates live. With Q the operator is a projection again,
 * symmetric positive definite on its range, and converges like any other mode. Only for dense cells: the range of Q
 * holds strains that are not compatible, which a cell with a soft void leans on (see solveBatch()).
 */
std::vector<double> nyquistTable(int n, const std::vector<double>& rs, const std::vector<double>& rc)
{
    std::vector<double> out(3 * size_t(n) * size_t(n) * 36, 0.0);
    if (n % 2 != 0) return out;
    const int h = n / 2;
    auto fill = [&](int ix, int iy, int iz) {
        const int jx = (n - ix) % n, jy = (n - iy) % n, jz = (n - iz) % n;
        const double a0 = rs[size_t(ix)] * rc[size_t(iy)] * rc[size_t(iz)], a1 = rc[size_t(ix)] * rs[size_t(iy)] * rc[size_t(iz)],
                     a2 = rc[size_t(ix)] * rc[size_t(iy)] * rs[size_t(iz)];
        const double b0 = rs[size_t(jx)] * rc[size_t(jy)] * rc[size_t(jz)], b1 = rc[size_t(jx)] * rs[size_t(jy)] * rc[size_t(jz)],
                     b2 = rc[size_t(jx)] * rc[size_t(jy)] * rs[size_t(jz)];
        double M[6][6], Q[6][6];
        for (int c = 0; c < 6; ++c) {
            cd t[6] = {}, o[6], o2[6];
            t[c] = 1.0;
            if (!projectMode(a0, a1, a2, t, o)) std::fill(o, o + 6, cd(0.0));
            if (!projectMode(b0, b1, b2, t, o2)) std::fill(o2, o2 + 6, cd(0.0));
            for (int r = 0; r < 6; ++r) M[r][c] = 0.5 * (o[r].real() + o2[r].real());
        }
        for (int r = 0; r < 6; ++r)
            for (int c = r + 1; c < 6; ++c) M[r][c] = M[c][r] = 0.5 * (M[r][c] + M[c][r]);
        rangeProjector(M, Q);
        double* q = out.data() + nyquistSlot(ix, iy, iz, n) * 36;
        for (int r = 0; r < 6; ++r)
            for (int c = 0; c < 6; ++c) q[r * 6 + c] = Q[r][c];
    };
    for (int a = 0; a < n; ++a)
        for (int b = 0; b < n; ++b) {
            fill(h, a, b);
            if (b != h) fill(b, h, a);
            if (a != h && b != h) fill(b, a, h);
        }
    return out;
}

// ---------------------------------------------------------------------------------------------------------------
// The operator in double precision on the CPU, for the right side and the true residual of the refinement: the
// same equations with fft_homog.hpp's FFT. Vectors in the layout of the GPU (6 x pairs complex fields, the loads in
// pairs).
// ---------------------------------------------------------------------------------------------------------------
class CpuOperator {
public:
    /// nyq: the projectors of the Nyquist modes (nyquistTable(), continuous wave vector on an even grid), else null
    CpuOperator(int n, int pairs, const int32_t* phase, const std::vector<Mat6>& lib, const std::vector<double>& rs,
                const std::vector<double>& rc, const std::vector<double>* nyq)
        : n_(n), pairs_(pairs), fields_(6 * pairs), n3_(size_t(n) * size_t(n) * size_t(n)), phase_(phase), lib_(lib),
          rs_(rs), rc_(rc), nyq_(nyq), work_(size_t(6 * pairs), std::vector<cd>(n3_))
    {
    }

    size_t size() const { return size_t(fields_) * n3_; }

    /// out = A x = G : (C : x)
    void apply(const std::vector<cd>& x, std::vector<cd>& out)
    {
        const long long n3 = static_cast<long long>(n3_);
        #pragma omp parallel for schedule(static)
        for (long long v = 0; v < n3; ++v) {
            const Mat6& C = lib_[size_t(phase_[v])];
            for (int p = 0; p < pairs_; ++p) {
                cd e[6];
                for (int c = 0; c < 6; ++c) e[c] = x[size_t(p * 6 + c) * n3_ + size_t(v)];
                for (int i = 0; i < 6; ++i) {
                    cd a = 0.0;
                    for (int j = 0; j < 6; ++j) a += C[size_t(i)][size_t(j)] * e[j];
                    work_[size_t(p * 6 + i)][size_t(v)] = a;
                }
            }
        }
        projectWork(out);
    }

    /// out = A E for the uniform strains of the loads (load 2p the real part of pair p, 2p + 1 the imaginary part)
    void applyUniform(const std::vector<Vec6>& loads, std::vector<cd>& out)
    {
        const long long n3 = static_cast<long long>(n3_);
        const int count = int(loads.size());
        #pragma omp parallel for schedule(static)
        for (long long v = 0; v < n3; ++v) {
            const Mat6& C = lib_[size_t(phase_[v])];
            for (int p = 0; p < pairs_; ++p)
                for (int i = 0; i < 6; ++i) {
                    double re = 0.0, im = 0.0;
                    for (int j = 0; j < 6; ++j) {
                        if (2 * p < count) re += C[size_t(i)][size_t(j)] * loads[size_t(2 * p)][size_t(j)];
                        if (2 * p + 1 < count) im += C[size_t(i)][size_t(j)] * loads[size_t(2 * p + 1)][size_t(j)];
                    }
                    work_[size_t(p * 6 + i)][size_t(v)] = cd(re, im);
                }
        }
        projectWork(out);
    }

    /// out = G : x, the part of x in the range of the operator's projection (the zero-mean compatible strains)
    void project(const std::vector<cf>& x, std::vector<cd>& out)
    {
        for (int f = 0; f < fields_; ++f)
            for (size_t v = 0; v < n3_; ++v) work_[size_t(f)][v] = cd(x[size_t(f) * n3_ + v]);
        projectWork(out);
    }

private:
    // The fields in work_ -> G applied in Fourier space -> out, as the GPU's kernel does it: a mode with a Nyquist
    // index takes the table's projector (continuous wave vector, see nyquistTable()) or, for the rotated wave vector,
    // the mean of its own projection and its mirror's, which are the same.
    void projectWork(std::vector<cd>& out)
    {
        const long long n3 = static_cast<long long>(n3_);
        for (auto& f : work_) ffth::fft3d(f, n_, n_, n_, true);
        const double scale = 1.0 / double(n3_);
        const int n = n_;
        #pragma omp parallel for schedule(static)
        for (long long m = 0; m < n3; ++m) {
            const int ix = int(m % n), iy = int((m / n) % n), iz = int(m / (static_cast<long long>(n) * n));
            const bool nyq = n % 2 == 0 && (2 * ix == n || 2 * iy == n || 2 * iz == n);
            if (nyq && nyq_) {
                const double* Q = nyq_->data() + nyquistSlot(ix, iy, iz, n) * 36;
                for (int p = 0; p < pairs_; ++p) {
                    cd t[6];
                    for (int c = 0; c < 6; ++c) t[c] = work_[size_t(p * 6 + c)][size_t(m)];
                    for (int r = 0; r < 6; ++r) {
                        cd acc = 0.0;
                        for (int c = 0; c < 6; ++c) acc += Q[r * 6 + c] * t[c];
                        work_[size_t(p * 6 + r)][size_t(m)] = scale * acc;
                    }
                }
                continue;
            }
            const double a0 = rs_[size_t(ix)] * rc_[size_t(iy)] * rc_[size_t(iz)];
            const double a1 = rc_[size_t(ix)] * rs_[size_t(iy)] * rc_[size_t(iz)];
            const double a2 = rc_[size_t(ix)] * rc_[size_t(iy)] * rs_[size_t(iz)];
            const int jx = (n - ix) % n, jy = (n - iy) % n, jz = (n - iz) % n;
            const double b0 = rs_[size_t(jx)] * rc_[size_t(jy)] * rc_[size_t(jz)];
            const double b1 = rc_[size_t(jx)] * rs_[size_t(jy)] * rc_[size_t(jz)];
            const double b2 = rc_[size_t(jx)] * rc_[size_t(jy)] * rs_[size_t(jz)];
            for (int p = 0; p < pairs_; ++p) {
                cd t[6], o[6], o2[6];
                for (int c = 0; c < 6; ++c) t[c] = work_[size_t(p * 6 + c)][size_t(m)];
                const bool first = projectMode(a0, a1, a2, t, o);
                if (!first) std::fill(o, o + 6, cd(0.0));
                double k = scale;
                if (nyq) {
                    if (!projectMode(b0, b1, b2, t, o2)) std::fill(o2, o2 + 6, cd(0.0));
                    for (int c = 0; c < 6; ++c) o[c] += o2[c];
                    k = 0.5 * scale;
                }
                for (int c = 0; c < 6; ++c) work_[size_t(p * 6 + c)][size_t(m)] = k * o[c];
            }
        }
        for (auto& f : work_) ffth::fft3d(f, n_, n_, n_, false);
        out.resize(size());
        for (int f = 0; f < fields_; ++f)
            std::copy(work_[size_t(f)].begin(), work_[size_t(f)].end(), out.begin() + std::ptrdiff_t(size_t(f) * n3_));
    }

    int n_, pairs_, fields_;
    size_t n3_;
    const int32_t* phase_;
    const std::vector<Mat6>& lib_;
    std::vector<double> rs_, rc_;
    const std::vector<double>* nyq_;
    std::vector<std::vector<cd>> work_;
};

// Per load: |a|^2 of a vector in the pair layout.
std::array<double, 6> norms2(const std::vector<cd>& a, size_t n3, int pairs)
{
    std::array<double, 6> s{};
    for (int p = 0; p < pairs; ++p)
        for (int c = 0; c < 6; ++c) {
            const cd* f = a.data() + size_t(p * 6 + c) * n3;
            double re = 0.0, im = 0.0;
            for (size_t v = 0; v < n3; ++v) { re += f[v].real() * f[v].real(); im += f[v].imag() * f[v].imag(); }
            s[size_t(2 * p)] += re;
            s[size_t(2 * p + 1)] += im;
        }
    return s;
}

// ---------------------------------------------------------------------------------------------------------------
// One solve on the GPU: the buffers, the operator and conjugate gradients for up to six loads at once.
// ---------------------------------------------------------------------------------------------------------------
class GpuRun {
public:
    GpuRun(Context& c, Program& p, int n, const int32_t* phase, const std::vector<float>& lib,
           const std::vector<double>& rs, const std::vector<double>& rc, const std::vector<float>& nyq)
        : c_(c), p_(p), cl_(c.cl), n_(n), fields_(6 * p.pairs), n3_(size_t(n) * size_t(n) * size_t(n))
    {
        const size_t bytes = size_t(fields_) * n3_ * sizeof(cf);
        x_ = buffer(bytes);
        r_ = buffer(bytes);
        pv_ = buffer(bytes);
        w_ = buffer(bytes);
        partial_ = buffer(size_t(p.groups) * 6 * sizeof(float));
        st_ = buffer(ST_SIZE * sizeof(float));
        ph_ = buffer(n3_ * sizeof(int32_t), phase);
        lib_ = buffer(lib.size() * sizeof(float), lib.data());
        std::vector<cf> tw(static_cast<size_t>(n));
        for (int k = 0; k < n; ++k) {
            const double a = -2.0 * M_PI * k / n;
            tw[size_t(k)] = cf(float(std::cos(a)), float(std::sin(a)));
        }
        tw_ = buffer(tw.size() * sizeof(cf), tw.data());
        std::vector<float> fs(rs.begin(), rs.end()), fc(rc.begin(), rc.end());
        rs_ = buffer(fs.size() * sizeof(float), fs.data());
        rc_ = buffer(fc.size() * sizeof(float), fc.data());
        const float none = 0.0f;
        qn_ = nyq.empty() ? buffer(sizeof(float), &none) : buffer(nyq.size() * sizeof(float), nyq.data());

        const float scale = float(1.0 / double(n3_));
        arg(p.stress, 0, pv_); arg(p.stress, 1, w_); arg(p.stress, 2, ph_); arg(p.stress, 3, lib_);
        arg(p.project, 0, w_); arg(p.project, 1, rs_); arg(p.project, 2, rc_); arg(p.project, 3, qn_); value(p.project, 4, scale);
        arg(p.fft, 0, w_); arg(p.fft, 1, tw_);
        arg(p.start, 0, w_); arg(p.start, 1, r_); arg(p.start, 2, pv_); arg(p.start, 3, x_);
        arg(p.updateXR, 0, x_); arg(p.updateXR, 1, r_); arg(p.updateXR, 2, pv_); arg(p.updateXR, 3, w_);
        arg(p.updateXR, 4, st_); arg(p.updateXR, 5, partial_);
        arg(p.updateP, 0, pv_); arg(p.updateP, 1, r_); arg(p.updateP, 2, st_);
        arg(p.cgInit, 0, partial_); arg(p.cgInit, 1, st_);
        arg(p.cgAlpha, 0, partial_); arg(p.cgAlpha, 1, st_);
        arg(p.cgBeta, 0, partial_); arg(p.cgBeta, 1, st_);
        arg(p.rescale, 0, x_); arg(p.rescale, 1, r_); arg(p.rescale, 2, pv_); arg(p.rescale, 3, st_);
        arg(p.rescaleState, 0, st_);
    }

    ~GpuRun()
    {
        for (cl_mem m : { x_, r_, pv_, w_, partial_, st_, ph_, lib_, tw_, rs_, rc_, qn_ })
            if (m) cl_->ReleaseMemObject(m);
    }

    GpuRun(const GpuRun&) = delete;
    GpuRun& operator=(const GpuRun&) = delete;

    /// A right side from the host (pair layout): r = p = b, x = 0.
    void setRhs(const std::vector<cf>& b)
    {
        check(cl_->EnqueueWriteBuffer(c_.queue, w_, CL_TRUE, 0, b.size() * sizeof(cf), b.data(), 0, nullptr, nullptr), "upload");
        run(p_.start, n3_);
    }

    /// x of the last cg(), the loads' scaling taken out
    void readX(std::vector<cf>& x)
    {
        x.resize(size_t(fields_) * n3_);
        check(cl_->EnqueueReadBuffer(c_.queue, x_, CL_TRUE, 0, x.size() * sizeof(cf), x.data(), 0, nullptr, nullptr), "download");
        float st[ST_SIZE] = {};
        readState(st);
        for (int q = 0; q < p_.pairs; ++q) {
            const float a = st[ST_SCALE + 2 * q] > 0.0f ? 1.0f / st[ST_SCALE + 2 * q] : 1.0f;
            const float b = st[ST_SCALE + 2 * q + 1] > 0.0f ? 1.0f / st[ST_SCALE + 2 * q + 1] : 1.0f;
            for (size_t i = size_t(q * 6) * n3_; i < size_t(q * 6 + 6) * n3_; ++i) x[i] = cf(x[i].real() * a, x[i].imag() * b);
        }
    }

    /**
     * Conjugate gradients from x = 0 on the right side in r / p, all loads at once. A load stops when the residual
     * the recurrence carries is under tol |b|, or at a breakdown. Every ten steps `tick` gets the step and the
     * state (relative residuals at ST_REL, steps at ST_ITERS); it returns false to stop. Returns false when stopped.
     */
    bool cg(double tol, int maxIter, const std::function<bool(int, const float*)>& tick, std::array<double, 6>& rel,
            std::array<int, 6>& iters)
    {
        const float ftol = float(tol);
        value(p_.cgBeta, 2, ftol);
        dot(r_, r_);
        run(p_.cgInit, 8, 0);
        float st[ST_SIZE] = {};
        for (int it = 1; it <= maxIter; ++it) {
            applyA();
            dot(pv_, w_);
            run(p_.cgAlpha, 8, 0);
            runGroups(p_.updateXR);
            run(p_.cgBeta, 8, 0);
            run(p_.updateP, n3_);
            if (it % kCheckEvery == 0) {
                run(p_.rescale, n3_);
                run(p_.rescaleState, 8, 0);
            }
            if (it % kCheckEvery == 0 || it == maxIter) {
                readState(st);
                int active = 0;
                for (int l = 0; l < 6; ++l) active += st[ST_ACTIVE + l] > 0.5f ? 1 : 0;
                if (tick && !tick(it, st)) return false;
                if (active == 0) break;
            }
        }
        readState(st);
        for (int l = 0; l < 6; ++l) {
            rel[size_t(l)] = double(st[ST_REL + l]);
            iters[size_t(l)] = int(st[ST_ITERS + l] + 0.5f);
        }
        return true;
    }

private:
    cl_mem buffer(size_t bytes, const void* host = nullptr)
    {
        cl_int err = CL_SUCCESS;
        cl_mem m = cl_->CreateBuffer(c_.context, CL_MEM_READ_WRITE | (host ? CL_MEM_COPY_HOST_PTR : 0), bytes, const_cast<void*>(host), &err);
        check(err, "clCreateBuffer");
        return m;
    }
    void arg(cl_kernel k, cl_uint i, cl_mem m) { check(cl_->SetKernelArg(k, i, sizeof(cl_mem), &m), "clSetKernelArg"); }
    template <typename T>
    void value(cl_kernel k, cl_uint i, const T& v) { check(cl_->SetKernelArg(k, i, sizeof(T), &v), "clSetKernelArg"); }

    // A kernel over `items` work-items in groups of the program's size (`local` 0: the driver chooses).
    void run(cl_kernel k, size_t items, size_t local = size_t(-1))
    {
        if (local == size_t(-1)) local = size_t(p_.wg);
        const size_t global = local ? (items + local - 1) / local * local : items;
        check(cl_->EnqueueNDRangeKernel(c_.queue, k, 1, nullptr, &global, local ? &local : nullptr, 0, nullptr, nullptr),
              "clEnqueueNDRangeKernel");
    }
    void runGroups(cl_kernel k) { run(k, size_t(p_.groups) * size_t(p_.wg)); }

    void dot(cl_mem a, cl_mem b)
    {
        arg(p_.dot, 0, a);
        arg(p_.dot, 1, b);
        arg(p_.dot, 2, partial_);
        runGroups(p_.dot);
    }

    // w = A p
    void applyA()
    {
        run(p_.stress, n3_);
        fftAll(0);
        run(p_.project, n3_);
        fftAll(1);
    }

    void fftAll(int inverse)
    {
        const size_t groups = size_t(fields_) * size_t(n_) * size_t(n_) / size_t(p_.lines);
        value(p_.fft, 3, inverse);
        for (int axis = 0; axis < 3; ++axis) {
            value(p_.fft, 2, axis);
            run(p_.fft, groups * size_t(p_.wg));
        }
    }

    void readState(float* st)
    {
        check(cl_->EnqueueReadBuffer(c_.queue, st_, CL_TRUE, 0, ST_SIZE * sizeof(float), st, 0, nullptr, nullptr), "read state");
    }

    Context& c_;
    Program& p_;
    const Api* cl_;
    int n_, fields_;
    size_t n3_;
    cl_mem x_ = nullptr, r_ = nullptr, pv_ = nullptr, w_ = nullptr, partial_ = nullptr, st_ = nullptr, ph_ = nullptr,
           lib_ = nullptr, tw_ = nullptr, rs_ = nullptr, rc_ = nullptr, qn_ = nullptr;
};

// Host memory of one chunk of loads: seven double-precision vectors and two single-precision ones of 6 x pairs fields.
size_t hostBytes(int n, int loads)
{
    const size_t n3 = size_t(n) * size_t(n) * size_t(n);
    return size_t(6 * ((loads + 1) / 2)) * n3 * (7 * sizeof(cd) + 2 * sizeof(cf));
}

constexpr size_t kHostBudget = size_t(3) << 30;

/**
 * Up to six loads of the batch, `first` .. `first + count - 1`, in one run of the GPU with the double-precision
 * refinement on the CPU. Fills those entries of `out`. Returns false when cancelled.
 */
bool solveChunk(Context& c, const Batch& bt, int first, int count, const std::vector<float>& libf, double contrast,
                const std::vector<double>& rs, const std::vector<double>& rc, const std::vector<double>* nyq,
                const std::vector<float>& nyqf, const LoadProgress& progress,
                const std::atomic<bool>* cancel, BatchResult& out, std::vector<std::array<double, 2>>& hill)
{
    const int n = bt.n;
    const int pairs = (count + 1) / 2;
    const size_t n3 = size_t(n) * size_t(n) * size_t(n);
    std::vector<Vec6> loads(bt.loads.begin() + first, bt.loads.begin() + first + count);
    Program& prog = program(c, n, pairs, nyq ? 1 : 0);
    GpuRun gpu(c, prog, n, bt.phase, libf, rs, rc, nyqf);

    // Rounds of: the residual in double precision on the CPU -> conjugate gradients in single precision on the GPU
    // for the correction -> e += correction and the true residual b - A e in double precision. The first round goes
    // straight to `tol` while the softest phase is at least `refineBelowContrast` of the stiffest (a polycrystal, a
    // composite, a 1e-4 void: one round and at most a short second one), else to 1e-3 of its right side like every
    // later round.
    //
    // The correction is first projected onto the compatible zero-mean strains (G : d, the operator's own projection,
    // in double precision). The single-precision iterates carry rounding noise that is not a compatible strain; A sees
    // only part of it, and the mean stress of the cell picked up the rest (12^3 cell, void 1e-4: C11 off by 2e-4 with
    // the residual at 1e-9; 64^3 cells of dataset v1: E within 0.023 % of the stored answer, against 0.0003 % with
    // the projection). The projection takes that noise out of e, and the next round restores what it held up, so the
    // answer is the compatible solution the CPU solver's double-precision CG converges to. With a 1e-6 void the noise
    // is no longer small: the strains of the void are ~1e6 times the solid's and the rounding of the FFT spreads a
    // share of them over the solid, so a projected correction undoes most of its own gain (a 64^3 mycelium cell:
    // rounds of 2 500 steps that gained a factor 2). When a projected round gains less than a factor 2 on a load, that
    // load takes the correction as the GPU gave it, and the later rounds do the same - the scheme of the PyTorch
    // solver, which reproduces the dataset to 0.003 % on such cells.
    CpuOperator cpu(n, pairs, bt.phase, bt.materials, rs, rc, nyq);
    std::vector<cd> b, res, eOld, resOld, d;
    cpu.applyUniform(loads, b);
    for (cd& v : b) v = -v;
    std::vector<cd> e(cpu.size(), 0.0);   // the answer, pair layout
    res = b;
    const std::array<double, 6> bn2 = norms2(b, n3, pairs);
    std::array<double, 6> bn{};
    for (int l = 0; l < 6; ++l) bn[size_t(l)] = std::sqrt(bn2[size_t(l)]);
    // a load whose right side is 0 (a homogeneous cell, shear in the plane of flat layers: the stress is already in
    // equilibrium) is solved by e = 0, its relative residual is 0
    auto relOf = [&](const std::vector<cd>& r) {
        const std::array<double, 6> r2 = norms2(r, n3, pairs);
        std::array<double, 6> o{};
        for (int l = 0; l < count; ++l) o[size_t(l)] = bn[size_t(l)] > 0.0 ? std::sqrt(r2[size_t(l)]) / bn[size_t(l)] : 0.0;
        return o;
    };
    // load l of `to` = load l of `from` + k x load l of `add` (no `add`: a copy)
    auto setLoad = [&](std::vector<cd>& to, const std::vector<cd>& from, int l, const std::vector<cd>* add, double k) {
        const size_t p = size_t(l / 2);
        const bool im = l % 2 == 1;
        for (size_t i = p * 6 * n3; i < (p * 6 + 6) * n3; ++i) {
            const double v = (im ? from[i].imag() : from[i].real()) + (add ? k * (im ? (*add)[i].imag() : (*add)[i].real()) : 0.0);
            to[i] = im ? cd(to[i].real(), v) : cd(v, to[i].imag());
        }
    };
    // the same with a single-precision `add` (the correction as the GPU gave it)
    auto setLoadRaw = [&](std::vector<cd>& to, const std::vector<cd>& from, int l, const std::vector<cf>& add, double k) {
        const size_t p = size_t(l / 2);
        const bool im = l % 2 == 1;
        for (size_t i = p * 6 * n3; i < (p * 6 + 6) * n3; ++i) {
            const double v = (im ? from[i].imag() : from[i].real()) + k * double(im ? add[i].imag() : add[i].real());
            to[i] = im ? cd(to[i].real(), v) : cd(v, to[i].imag());
        }
    };
    auto residual = [&] {
        cpu.apply(e, res);
        for (size_t i = 0; i < b.size(); ++i) res[i] = b[i] - res[i];
        return relOf(res);
    };
    std::array<double, 6> rel = relOf(res);
    std::array<int, 6> total{};
    std::array<bool, 6> project{};
    project.fill(true);
    std::vector<cf> rhs(cpu.size()), xf;
    int rounds = 0;
    auto worst = [&] {
        double w = 0.0;
        for (int l = 0; l < count; ++l) w = std::max(w, rel[size_t(l)]);
        return w;
    };
    auto mostIters = [&] { return *std::max_element(total.begin(), total.begin() + count); };
    auto open = [&](int l) { return l < count && !(rel[size_t(l)] < bt.tol); };
    auto anyOpen = [&] {
        for (int l = 0; l < count; ++l)
            if (open(l)) return true;
        return false;
    };
    while (rounds < 1 + kOuterRounds && anyOpen() && mostIters() < bt.maxIter) {
        // Each unfinished load's residual scaled to 1 is the right side of the correction; a finished one gets 0.
        const std::array<double, 6> r2 = norms2(res, n3, pairs);
        std::array<double, 6> s{};
        for (int l = 0; l < count; ++l) s[size_t(l)] = open(l) && r2[size_t(l)] > 0.0 ? std::sqrt(r2[size_t(l)]) : 0.0;
        for (int p = 0; p < pairs; ++p) {
            const double a = s[size_t(2 * p)] > 0.0 ? 1.0 / s[size_t(2 * p)] : 0.0;
            const double bb = s[size_t(2 * p + 1)] > 0.0 ? 1.0 / s[size_t(2 * p + 1)] : 0.0;
            for (size_t i = size_t(p * 6) * n3; i < size_t(p * 6 + 6) * n3; ++i)
                rhs[i] = cf(float(res[i].real() * a), float(res[i].imag() * bb));
        }
        const bool plain = rounds == 0 && contrast >= bt.refineBelowContrast;
        gpu.setRhs(rhs);
        std::array<double, 6> innerRel{};
        std::array<int, 6> its{};
        const std::array<double, 6> before = rel;
        // The correction's own tolerance, relative to its right side: the plain round to `tol` (not below what
        // single precision resolves: run past it, CG in float wanders off), a later round to what the worst load
        // still lacks, at most 1e-3.
        const double inner = plain ? std::max(bt.tol, kFloatFloor) : std::max(kInnerTol, std::min(0.5, 0.3 * bt.tol / worst()));
        auto tick = [&](int, const float* st) {
            if (progress)
                for (int l = 0; l < count; ++l)
                    if (s[size_t(l)] > 0.0)
                        progress(first + l, total[size_t(l)] + int(st[ST_ITERS + l] + 0.5f),
                                 before[size_t(l)] * double(st[ST_REL + l]));
            return !(cancel && cancel->load());
        };
        if (!gpu.cg(inner, std::min(kRoundSteps, bt.maxIter - mostIters()), tick, innerRel, its)) return false;
        for (int l = 0; l < count; ++l) total[size_t(l)] += its[size_t(l)];
        ++rounds;
        gpu.readX(xf);
        const bool anyProjected = std::any_of(project.begin(), project.begin() + count, [](bool v) { return v; });
        if (anyProjected) cpu.project(xf, d);
        eOld = e;
        resOld = res;
        for (int l = 0; l < count; ++l)
            if (s[size_t(l)] > 0.0) {
                if (project[size_t(l)]) setLoad(e, eOld, l, &d, s[size_t(l)]);
                else setLoadRaw(e, eOld, l, xf, s[size_t(l)]);
            }
        rel = residual();
        // A projected correction that gained less than a factor 2: that load goes on with the corrections as they come
        // - unless its conjugate gradients stopped at the step cap short of `inner`. Such an iterate is no solution of
        // anything, and taken unprojected it brings strains that A hardly sees (C^-1 of an equilibrated stress, huge in
        // the void) but that move the mean stress: DLCA 50 % at 32^3 with the 1e-4 void, the plain round stopped at
        // 2 000 steps, the unprojected iterates came back with |e| ~ 4 000 against ~ 6, later rounds brought the
        // residual to 3e-6 and C was nonsense (E x 3.5 TPa, a negative G). A capped round keeps its correction
        // projected, or not at all (below: a load it made worse takes it back).
        std::array<bool, 6> capped{};
        for (int l = 0; l < count; ++l) capped[size_t(l)] = s[size_t(l)] > 0.0 && !(innerRel[size_t(l)] < inner);
        bool again = false;
        for (int l = 0; l < count; ++l)
            if (s[size_t(l)] > 0.0 && project[size_t(l)] && !capped[size_t(l)] && open(l)
                && !(rel[size_t(l)] <= 0.5 * before[size_t(l)])) {
                project[size_t(l)] = false;
                setLoadRaw(e, eOld, l, xf, s[size_t(l)]);
                again = true;
            }
        if (again) rel = residual();
        // A load the round made worse (CG broke down in single precision) takes its correction back.
        bool undone = false;
        for (int l = 0; l < count; ++l) {
            if (s[size_t(l)] == 0.0 || (rel[size_t(l)] <= before[size_t(l)] && std::isfinite(rel[size_t(l)]))) continue;
            setLoad(e, eOld, l, nullptr, 0.0);
            setLoad(res, resOld, l, nullptr, 0.0);
            rel[size_t(l)] = before[size_t(l)];
            undone = true;
        }
        if (progress)
            for (int l = 0; l < count; ++l)
                if (s[size_t(l)] > 0.0) progress(first + l, total[size_t(l)], rel[size_t(l)]);
        if (std::getenv("MATVIZ_GPU_SOLVER_TRACE")) {   // a line per round and load on stderr
            const std::array<double, 6> en = norms2(e, n3, pairs);
            std::fprintf(stderr, "[gpu solve] loads %d..%d round %d%s inner %.1e\n", first, first + count - 1, rounds,
                         plain ? " (plain)" : "", inner);
            for (int l = 0; l < count; ++l)
                std::fprintf(stderr, "    load %d: its %5d  cg %.2e  rel %.2e -> %.2e  |e| %.3e%s\n", first + l, its[size_t(l)],
                             innerRel[size_t(l)], before[size_t(l)], rel[size_t(l)], std::sqrt(en[size_t(l)] / double(n3)),
                             project[size_t(l)] ? "" : "  raw");
        }
        if (cancel && cancel->load()) return false;
        if (undone && !plain) break;   // the corrections stopped helping: what there is, is the answer
    }
    out.refinements = std::max(out.refinements, rounds - 1);
    eOld.clear(); eOld.shrink_to_fit();
    resOld.clear(); resOld.shrink_to_fit();
    d.clear(); d.shrink_to_fit();
    res.clear(); res.shrink_to_fit();
    b.clear(); b.shrink_to_fit();

    // Mean stress of every load and the share of the strain energy outside the soft phase, in double precision;
    // the strain field E + e when asked for.
    for (int l = 0; l < count; ++l) {
        const int k = first + l;
        out.residual[size_t(k)] = rel[size_t(l)];
        out.iterations[size_t(k)] = total[size_t(l)];
        const int p = l / 2;
        const bool imag = l % 2 == 1;
        const Vec6& E = loads[size_t(l)];
        std::vector<float> field;
        if (bt.keepStrain) field.resize(6 * n3);
        double sum[6] = {}, softEnergy = 0.0, energy = 0.0;
        for (size_t v = 0; v < n3; ++v) {
            double eps[6];
            for (int q = 0; q < 6; ++q) {
                const cd& z = e[size_t(p * 6 + q) * n3 + v];
                eps[q] = E[size_t(q)] + (imag ? z.imag() : z.real());
                if (bt.keepStrain) field[size_t(q) * n3 + v] = float(eps[q]);
            }
            const int ph = bt.phase[v];
            const Mat6& C = bt.materials[size_t(ph)];
            double w = 0.0;
            for (int i = 0; i < 6; ++i) {
                double a = 0.0;
                for (int j = 0; j < 6; ++j) a += C[size_t(i)][size_t(j)] * eps[j];
                sum[i] += a;
                w += eps[i] * a;
            }
            energy += w;
            if (ph == bt.softPhase) softEnergy += w;
        }
        // Hill's lemma: for a compatible zero-mean e and an equilibrated stress <strain : stress> = E : <stress>, up to
        // the residual. solveBatch() checks it over all loads once they are solved.
        double work = 0.0;
        for (int i = 0; i < 6; ++i) work += E[size_t(i)] * sum[i] / double(n3);
        hill[size_t(k)] = { energy / double(n3), work };
        if (std::getenv("MATVIZ_GPU_SOLVER_TRACE"))
            std::fprintf(stderr, "    load %d: <strain : stress> %.6e  E : <stress> %.6e  share %.4f\n", k, energy / double(n3),
                         work, energy != 0.0 ? (energy - softEnergy) / energy : 1.0);
        for (int i = 0; i < 6; ++i) out.meanStress[size_t(k)][size_t(i)] = sum[i] / double(n3);
        out.softShare[size_t(k)] = energy != 0.0 ? (energy - softEnergy) / energy : 1.0;
        if (bt.keepStrain) out.strain[size_t(k)] = std::move(field);
    }
    return true;
}

} // namespace

std::string kernelSource(int n, int pairs)
{
    return generatedSource(n, pairs, /*qtable=*/0, /*lines=*/1, /*wg=*/64, /*groups=*/1);
}

Device device()
{
    return context().info;
}

bool supportedSize(int n)
{
    return n >= 2 && n <= 1024 && !radixPlan(n).empty();
}

size_t bytesNeeded(int n, int loads)
{
    const size_t n3 = size_t(n) * size_t(n) * size_t(n);
    const int pairs = std::max(1, std::min(kMaxPairs, (loads + 1) / 2));
    return 4 * size_t(6 * pairs) * n3 * sizeof(cf) + n3 * sizeof(int32_t);
}

BatchResult solveBatch(const Batch& bt, const LoadProgress& progress, const std::atomic<bool>* cancel)
{
    BatchResult out;
    const auto clock = std::chrono::steady_clock::now();
    auto elapsed = [clock] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - clock).count(); };
    Context& c = context();
    out.device = c.info.name;
    if (!c.info.available) {
        out.error = c.info.reason;
        return out;
    }
    const int n = bt.n;
    const int count = int(bt.loads.size());
    if (!bt.phase || n < 2) {
        out.error = "the cell is not an n x n x n field";
        return out;
    }
    if (count < 1 || count > 6) {
        out.error = "the GPU solver takes 1 to 6 loads at once, not " + std::to_string(count);
        return out;
    }
    if (bt.materials.empty()) {
        out.error = "no materials";
        return out;
    }
    if (!supportedSize(n)) {
        out.error = "the GPU solver takes grids of 2^a 3^b 5^c 7^d voxels up to 1024, not " + std::to_string(n);
        return out;
    }
    const size_t n3 = size_t(n) * size_t(n) * size_t(n);
    std::vector<char> used(bt.materials.size(), 0);
    for (size_t v = 0; v < n3; ++v) {
        const int ph = bt.phase[v];
        if (ph < 0 || size_t(ph) >= bt.materials.size()) {
            out.error = "voxel " + std::to_string(v) + " has phase " + std::to_string(ph) + ", there are "
                        + std::to_string(bt.materials.size()) + " materials";
            return out;
        }
        used[size_t(ph)] = 1;
    }
    // softest against stiffest phase present (C11)
    double lo = 0.0, hi = 0.0;
    for (size_t k = 0; k < used.size(); ++k) {
        if (!used[k]) continue;
        const double c11 = bt.materials[k][0][0];
        if (lo == 0.0 || c11 < lo) lo = c11;
        hi = std::max(hi, c11);
    }
    const double contrast = hi > 0.0 ? lo / hi : 1.0;

    // Two loads per complex field; when six together do not fit the GPU or the host budget, two at a time.
    const size_t gpuBudget = c.info.globalBytes / 10 * 8;
    auto fits = [&](int loads) {
        const int pairs = (loads + 1) / 2;
        return bytesNeeded(n, loads) <= gpuBudget && size_t(6 * pairs) * n3 * sizeof(cf) <= c.info.maxAllocBytes
               && hostBytes(n, loads) <= kHostBudget;
    };
    int per = count;
    if (!fits(per)) per = std::min(count, 2);
    if (!fits(per)) {
        out.error = "a " + std::to_string(n) + "^3 cell needs " + std::to_string(bytesNeeded(n, per) >> 20) + " MB of GPU memory and "
                    + std::to_string(hostBytes(n, per) >> 20) + " MB of host memory, " + c.info.name + " has "
                    + std::to_string(c.info.globalBytes >> 20) + " MB";
        return out;
    }

    // The wave vector per axis: Willot's rotated one (sin(pi k / n) along its own axis times cos(pi k / n) along the
    // others, the Nyquist index taken as sin = 1 (its sign; the mode is its own mirror), cos = 0), or the continuous
    // frequency (k for k <= n / 2, k - n above, as fft_homog.hpp's freq(); the scale does not matter).
    std::vector<double> rs(static_cast<size_t>(n)), rc(static_cast<size_t>(n));
    for (int k = 0; k < n; ++k) {
        const int kk = k <= n / 2 ? k : k - n;
        if (bt.rotated) {
            const bool nyquist = n % 2 == 0 && 2 * std::abs(kk) == n;
            const double a = M_PI * kk / n;
            rs[size_t(k)] = nyquist ? (kk > 0 ? 1.0 : -1.0) : std::sin(a);
            rc[size_t(k)] = nyquist ? 0.0 : std::cos(a);
        } else {
            rs[size_t(k)] = double(kk);
            rc[size_t(k)] = 1.0;
        }
    }
    std::vector<float> libf(bt.materials.size() * 36);
    for (size_t k = 0; k < bt.materials.size(); ++k)
        for (int i = 0; i < 6; ++i)
            for (int j = 0; j < 6; ++j) libf[k * 36 + size_t(i * 6 + j)] = float(bt.materials[k][size_t(i)][size_t(j)]);

    // The projectors of the Nyquist modes for the continuous wave vector on an even grid, for cells without a soft
    // phase. The projector's range holds strains of those modes that are not compatible; with a soft void the
    // solution leans on them (an octet cell at 32^3 with a 1e-4 void: C 13 times the CPU's, a negative energy share),
    // while the CPU's conjugate gradients barely move along them (the averaged projection is nearly zero there). On
    // dense cells the two are the same solution (Cu polycrystal: C within 5e-12, 27 CG steps against 352 with the
    // mean; carbon / epoxy: fields within 9e-8, 133 steps against 1 492). A porous cell keeps the mean, the CPU's own
    // operator - badly conditioned with the continuous scheme, so it may not converge in single precision and then
    // goes to the CPU (the rotated scheme is the one for pores).
    std::vector<double> nyq;
    std::vector<float> nyqf;
    if (!bt.rotated && n % 2 == 0 && contrast >= kTableContrast) {
        nyq = nyquistTable(n, rs, rc);
        nyqf.assign(nyq.begin(), nyq.end());
    }

    out.meanStress.assign(size_t(count), Vec6{});
    out.strain.assign(size_t(count), {});
    out.residual.assign(size_t(count), 0.0);
    out.iterations.assign(size_t(count), 0);
    out.softShare.assign(size_t(count), 1.0);
    std::vector<std::array<double, 2>> hill(size_t(count), std::array<double, 2>{ 0.0, 0.0 });   // <strain : stress>, E : <stress>

    std::lock_guard<std::mutex> lock(c.solving);
    try {
        for (int first = 0; first < count; first += per) {
            const int k = std::min(per, count - first);
            if (!solveChunk(c, bt, first, k, libf, contrast, rs, rc, nyq.empty() ? nullptr : &nyq, nyqf, progress, cancel, out,
                            hill)) {
                out.cancelled = true;
                out.seconds = elapsed();
                out.strain.clear();
                return out;
            }
        }
        // Hill's lemma over the loads: a load whose <strain : stress> misses E : <stress> by more than kHillTol of the
        // largest work of the batch holds strains that are not a solution (see the capped rounds in solveChunk()),
        // whatever its residual says - no answer then, the CPU solves instead. Measured against the largest work, the
        // scale of C the answer is judged on: a load the 1e-6 void alone carries (a cell without a solid path that
        // way, its modulus 1e-5 of the others) misses by a few per cent of its own small work on the GPU, while the
        // broken answers missed by 1e4 times the largest.
        double largest = 0.0;
        for (const auto& h : hill) largest = std::max({ largest, std::abs(h[0]), std::abs(h[1]) });
        for (int l = 0; l < count; ++l) {
            const double off = largest > 0.0 ? std::abs(hill[size_t(l)][0] - hill[size_t(l)][1]) / largest : 0.0;
            if (std::getenv("MATVIZ_GPU_SOLVER_TRACE"))
                std::fprintf(stderr, "[gpu solve] load %d: Hill's lemma off by %.2e of the largest work\n", l, off);
            if (!(off <= kHillTol)) {
                char why[220];
                std::snprintf(why, sizeof why, "load %d: <strain : stress> = %.3g Pa against E : <stress> = %.3g Pa, the answer "
                              "is not a solution (Hill's lemma)", l + 1, hill[size_t(l)][0], hill[size_t(l)][1]);
                throw std::runtime_error(why);
            }
        }
        out.converged = std::all_of(out.residual.begin(), out.residual.end(), [&](double r) { return r < bt.tol; });
        out.ok = true;
    } catch (const std::exception& ex) {
        out.error = ex.what();
        out.strain.clear();
    }
    out.seconds = elapsed();
    return out;
}

Result solve(const Problem& pb, const Progress& progress, const std::atomic<bool>* cancel)
{
    // The solid / void cell of the Neural tab as a batch: phase 0 the void (isotropic, E = voidEta x C11 of the solid,
    // nu 0.3, as ffth::isotropic_C), phase 1 the solid, the six unit Mandel strains, Willot's scheme.
    Result out;
    const int n = pb.n;
    if (!pb.solid || n < 2) {
        out.error = "the cell is not an n x n x n field";
        out.device = device().name;
        return out;
    }
    const size_t n3 = size_t(n) * size_t(n) * size_t(n);
    std::vector<int32_t> phase(n3);
    for (size_t v = 0; v < n3; ++v) phase[v] = pb.solid[v] != 0 ? 1 : 0;
    const double ev = pb.voidEta * pb.Cs[0][0];
    const double lam = ev * kVoidNu / ((1.0 + kVoidNu) * (1.0 - 2.0 * kVoidNu));
    const double mu2 = ev / (1.0 + kVoidNu);
    Mat6 Cv{}, Cs{};
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) Cv[size_t(i)][size_t(j)] = lam;
    for (int i = 0; i < 6; ++i) Cv[size_t(i)][size_t(i)] += mu2;
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 6; ++j) Cs[size_t(i)][size_t(j)] = pb.Cs[i][j];
    Batch bt;
    bt.n = n;
    bt.phase = phase.data();
    bt.materials = { Cv, Cs };
    for (int l = 0; l < 6; ++l) {
        Vec6 E{};
        E[size_t(l)] = 1.0;
        bt.loads.push_back(E);
    }
    bt.rotated = true;
    bt.tol = pb.tol;
    bt.maxIter = pb.maxIter;
    // the old rule "refine below a void of refineBelowEta" in terms of C11 against C11 (C11 of the void = 1.346 E)
    bt.refineBelowContrast = pb.refineBelowEta * Cv[0][0] / std::max(ev, 1e-300);
    bt.softPhase = 0;
    bt.keepStrain = false;

    // progress as before: CG steps of the solve, the largest residual, loads below tol
    std::array<double, 6> last{};
    last.fill(1.0);
    std::array<int, 6> steps{};
    LoadProgress lp;
    if (progress)
        lp = [&](int load, int s, double r) {
            last[size_t(load)] = r;
            steps[size_t(load)] = s;
            const double worst = *std::max_element(last.begin(), last.end());
            const int done = int(std::count_if(last.begin(), last.end(), [&](double x) { return x < pb.tol; }));
            progress(*std::max_element(steps.begin(), steps.end()), worst, done);
        };
    const BatchResult r = solveBatch(bt, lp, cancel);
    out.ok = r.ok;
    out.cancelled = r.cancelled;
    out.error = r.error;
    out.device = r.device;
    out.seconds = r.seconds;
    out.refinements = r.refinements;
    out.converged = r.converged;
    if (r.ok)
        for (int l = 0; l < 6; ++l) {
            for (int i = 0; i < 6; ++i) out.C[i][l] = r.meanStress[size_t(l)][size_t(i)];
            out.share[l] = r.softShare[size_t(l)];
            out.residual[l] = r.residual[size_t(l)];
            out.iterations[l] = r.iterations[size_t(l)];
        }
    return out;
}

} // namespace fftgpu
