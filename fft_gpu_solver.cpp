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

constexpr int kFields = 18;       // 3 pairs of loads x 6 strain components
constexpr int kCheckEvery = 10;   // CG steps between two reads of the scalars on the host
constexpr int kOuterRounds = 12;  // refinement rounds
constexpr double kInnerTol = 1e-3;    // the most a correction is asked to reduce its right side by
constexpr double kFloatFloor = 1e-5;  // the tightest tolerance a single-precision CG run is given
constexpr double kVoidNu = 0.3;

// ---------------------------------------------------------------------------------------------------------------
// The kernels. The host puts the sizes in front as defines (N, N3, LINES, WG, GROUPS), the constant tables of the
// odd radices and the sequence of FFT stages (STAGES, FINAL).
//
// Fields: 18 complex fields of N3 values one after the other, field = pair * 6 + strain component (Mandel order xx,
// yy, zz, yz, xz, xy), voxel index (iz * N + iy) * N + ix; the real part is load 2 * pair, the imaginary part load
// 2 * pair + 1. The CG scalars of the six loads live in `st` (offsets ST_*).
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

// The 1-D transforms of all 18 fields along one axis (unnormalised), LINES lines per work-group.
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

// s = C(x) : x, the void (isotropic: lam tr(x) 1 + 2 mu x) everywhere plus D = solid - void in the solid.
__kernel void stress(__global const cf* x, __global cf* s, __global const uchar* chi, __constant float* D, float lam, float mu2)
{
    const int v = get_global_id(0);
    if (v >= N3) return;
    const int solid = chi[v] != 0;
    for (int p = 0; p < 3; ++p) {
        cf e[6];
        for (int c = 0; c < 6; ++c) e[c] = x[(size_t)(p * 6 + c) * N3 + v];
        const cf tr = lam * (e[0] + e[1] + e[2]);
        for (int i = 0; i < 6; ++i) {
            cf a = mu2 * e[i];
            if (i < 3) a += tr;
            if (solid)
                for (int j = 0; j < 6; ++j) a += D[i * 6 + j] * e[j];
            s[(size_t)(p * 6 + i) * N3 + v] = a;
        }
    }
}

// The compatibility projection of every Fourier mode, in place, times `scale` (1 / N3 for the inverse transform):
// g = d (x) (tau d) + (tau d) (x) d - (d . tau . d) d (x) d, d the unit rotated wave vector; 0 where it vanishes.
__kernel void project(__global cf* w, __global const float* rs, __global const float* rc, float scale)
{
    const int m = get_global_id(0);
    if (m >= N3) return;
    const int ix = m % N, iy = (m / N) % N, iz = m / (N * N);
    float d0 = rs[ix] * rc[iy] * rc[iz], d1 = rc[ix] * rs[iy] * rc[iz], d2 = rc[ix] * rc[iy] * rs[iz];
    const float q2 = d0 * d0 + d1 * d1 + d2 * d2;
    const size_t F = (size_t)N3;
    if (q2 == 0.0f) {
        for (int f = 0; f < 18; ++f) w[(size_t)f * F + m] = (cf)(0.0f, 0.0f);
        return;
    }
    const float inv = 1.0f / sqrt(q2);
    d0 *= inv; d1 *= inv; d2 *= inv;
    // The projection as a 6 x 6 matrix of Mandel components, P_ab = T_a : G(T_b) = 2 (T_a d) . (T_b d) - (d T_a d)(d T_b d)
    // for the basis tensors T_a, built so that it is exactly symmetric in single precision too: CG on a cell with a
    // 1e-6 void stalls when the operator's rounding is not symmetric (a 64^3 mycelium cell: rounds of 2 500 steps that
    // gained a factor 2 instead of 1e-3).
    const float h = 0.707106781186547524f, r2 = 1.41421356237309505f;
    const float u[6][3] = { { d0, 0.0f, 0.0f }, { 0.0f, d1, 0.0f }, { 0.0f, 0.0f, d2 },
                            { 0.0f, h * d2, h * d1 }, { h * d2, 0.0f, h * d0 }, { h * d1, h * d0, 0.0f } };
    const float wv[6] = { d0 * d0, d1 * d1, d2 * d2, r2 * (d1 * d2), r2 * (d0 * d2), r2 * (d0 * d1) };
    float P[6][6];
    for (int i = 0; i < 6; ++i)
        for (int j = i; j < 6; ++j) {
            const float v = scale * (2.0f * (u[i][0] * u[j][0] + u[i][1] * u[j][1] + u[i][2] * u[j][2]) - wv[i] * wv[j]);
            P[i][j] = v;
            P[j][i] = v;
        }
    for (int p = 0; p < 3; ++p) {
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
    for (int f = 0; f < 18; ++f) {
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
        for (int p = 0; p < 3; ++p)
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
    cf al[3];
    for (int q = 0; q < 3; ++q) al[q] = (cf)(st[ST_ALPHA + 2 * q], st[ST_ALPHA + 2 * q + 1]);
    float s[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
    for (int v = get_global_id(0); v < N3; v += get_global_size(0))
        for (int q = 0; q < 3; ++q)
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
    for (int q = 0; q < 3; ++q) {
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
    for (int q = 0; q < 3; ++q) {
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
    int n = 0, lines = 0, wg = 0, groups = 0;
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
    std::map<int, Program> programs;          // by grid size, built at the first solve of that size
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

std::string generatedSource(int n, int lines, int wg, int groups)
{
    std::string s;
    s += "#define N " + std::to_string(n) + "\n";
    s += "#define N3 " + std::to_string(n * n * n) + "\n";
    s += "#define LINES " + std::to_string(lines) + "\n";
    s += "#define WG " + std::to_string(wg) + "\n";
    s += "#define GROUPS " + std::to_string(groups) + "\n";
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

// Builds the kernels for grid n (once per size). The work-group size is lowered when a kernel cannot take it.
Program& program(Context& c, int n)
{
    auto it = c.programs.find(n);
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
        p.lines = lines;
        p.wg = wg;
        p.groups = int(std::min<size_t>(128, std::max<size_t>(1, (n3 + size_t(wg) - 1) / size_t(wg))));
        const std::string src = generatedSource(n, lines, wg, p.groups);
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
        if (fits >= size_t(wg)) return c.programs.emplace(n, p).first->second;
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

// ---------------------------------------------------------------------------------------------------------------
// The operator in double precision on the CPU, for the true residual of the refinement: the same equations with
// fft_homog.hpp's FFT. Vectors in the layout of the GPU (18 complex fields, the loads in pairs).
// ---------------------------------------------------------------------------------------------------------------
class CpuOperator {
public:
    CpuOperator(const Problem& pb, const std::vector<double>& rs, const std::vector<double>& rc,
                double lam, double mu2, const double D[6][6])
        : n_(pb.n), n3_(size_t(pb.n) * size_t(pb.n) * size_t(pb.n)), chi_(pb.solid), rs_(rs), rc_(rc), lam_(lam), mu2_(mu2),
          work_(kFields, std::vector<cd>(n3_))
    {
        for (int i = 0; i < 6; ++i)
            for (int j = 0; j < 6; ++j) D_[i][j] = D[i][j];
    }

    size_t size() const { return size_t(kFields) * n3_; }

    /// out = A x = G : (C : x)
    void apply(const std::vector<cd>& x, std::vector<cd>& out)
    {
        const long long n3 = static_cast<long long>(n3_);
        #pragma omp parallel for schedule(static)
        for (long long v = 0; v < n3; ++v) {
            const bool solid = chi_[v] != 0;
            for (int p = 0; p < 3; ++p) {
                cd e[6];
                for (int c = 0; c < 6; ++c) e[c] = x[size_t(p * 6 + c) * n3_ + size_t(v)];
                const cd tr = lam_ * (e[0] + e[1] + e[2]);
                for (int i = 0; i < 6; ++i) {
                    cd a = mu2_ * e[i];
                    if (i < 3) a += tr;
                    if (solid)
                        for (int j = 0; j < 6; ++j) a += D_[i][j] * e[j];
                    work_[size_t(p * 6 + i)][size_t(v)] = a;
                }
            }
        }
        projectWork(out);
    }

    /// out = G : x, the zero-mean compatible part of x
    void project(const std::vector<cf>& x, std::vector<cd>& out)
    {
        for (int f = 0; f < kFields; ++f)
            for (size_t v = 0; v < n3_; ++v) work_[size_t(f)][v] = cd(x[size_t(f) * n3_ + v]);
        projectWork(out);
    }

private:
    // the fields in work_ -> G applied in Fourier space -> out
    void projectWork(std::vector<cd>& out)
    {
        const long long n3 = static_cast<long long>(n3_);
        for (auto& f : work_) ffth::fft3d(f, n_, n_, n_, true);
        const double scale = 1.0 / double(n3_);
        const double h = 1.0 / std::sqrt(2.0), r2 = std::sqrt(2.0) * scale;
        #pragma omp parallel for schedule(static)
        for (long long m = 0; m < n3; ++m) {
            const int ix = int(m % n_), iy = int((m / n_) % n_), iz = int(m / (static_cast<long long>(n_) * n_));
            double d0 = rs_[ix] * rc_[iy] * rc_[iz], d1 = rc_[ix] * rs_[iy] * rc_[iz], d2 = rc_[ix] * rc_[iy] * rs_[iz];
            const double q2 = d0 * d0 + d1 * d1 + d2 * d2;
            if (q2 == 0.0) {
                for (auto& f : work_) f[size_t(m)] = 0.0;
                continue;
            }
            const double u = 1.0 / std::sqrt(q2);
            d0 *= u; d1 *= u; d2 *= u;
            for (int p = 0; p < 3; ++p) {
                cd* b[6];
                for (int c = 0; c < 6; ++c) b[c] = &work_[size_t(p * 6 + c)][size_t(m)];
                const cd t00 = *b[0], t11 = *b[1], t22 = *b[2], t12 = h * *b[3], t02 = h * *b[4], t01 = h * *b[5];
                const cd m0 = d0 * t00 + d1 * t01 + d2 * t02;
                const cd m1 = d0 * t01 + d1 * t11 + d2 * t12;
                const cd m2 = d0 * t02 + d1 * t12 + d2 * t22;
                const cd q = d0 * m0 + d1 * m1 + d2 * m2;
                *b[0] = scale * (2.0 * d0 * m0 - (d0 * d0) * q);
                *b[1] = scale * (2.0 * d1 * m1 - (d1 * d1) * q);
                *b[2] = scale * (2.0 * d2 * m2 - (d2 * d2) * q);
                *b[3] = r2 * (d1 * m2 + d2 * m1 - (d1 * d2) * q);
                *b[4] = r2 * (d0 * m2 + d2 * m0 - (d0 * d2) * q);
                *b[5] = r2 * (d0 * m1 + d1 * m0 - (d0 * d1) * q);
            }
        }
        for (auto& f : work_) ffth::fft3d(f, n_, n_, n_, false);
        out.resize(size());
        for (int f = 0; f < kFields; ++f) std::copy(work_[size_t(f)].begin(), work_[size_t(f)].end(), out.begin() + std::ptrdiff_t(size_t(f) * n3_));
    }

    int n_;
    size_t n3_;
    const uint8_t* chi_;
    std::vector<double> rs_, rc_;
    double lam_, mu2_;
    double D_[6][6];
    std::vector<std::vector<cd>> work_;
};

// Per load: |a|^2 of a vector in the pair layout.
std::array<double, 6> norms2(const std::vector<cd>& a, size_t n3)
{
    std::array<double, 6> s{};
    for (int p = 0; p < 3; ++p)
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
// One solve on the GPU: the buffers, the operator and conjugate gradients for the six loads at once.
// ---------------------------------------------------------------------------------------------------------------
class GpuRun {
public:
    GpuRun(Context& c, Program& p, const Problem& pb, const std::vector<double>& rs, const std::vector<double>& rc,
           double lam, double mu2, const double D[6][6])
        : c_(c), p_(p), cl_(c.cl), n_(pb.n), n3_(size_t(pb.n) * size_t(pb.n) * size_t(pb.n))
    {
        const size_t bytes = size_t(kFields) * n3_ * sizeof(cf);
        x_ = buffer(bytes);
        r_ = buffer(bytes);
        pv_ = buffer(bytes);
        w_ = buffer(bytes);
        partial_ = buffer(size_t(p.groups) * 6 * sizeof(float));
        st_ = buffer(ST_SIZE * sizeof(float));
        std::vector<uint8_t> chi(pb.solid, pb.solid + n3_);
        chi_ = buffer(n3_, chi.data());
        std::vector<float> d(36);
        for (int i = 0; i < 6; ++i)
            for (int j = 0; j < 6; ++j) d[size_t(i * 6 + j)] = float(D[i][j]);
        d_ = buffer(d.size() * sizeof(float), d.data());
        std::vector<cf> tw(size_t(pb.n));
        for (int k = 0; k < pb.n; ++k) {
            const double a = -2.0 * M_PI * k / pb.n;
            tw[size_t(k)] = cf(float(std::cos(a)), float(std::sin(a)));
        }
        tw_ = buffer(tw.size() * sizeof(cf), tw.data());
        std::vector<float> fs(rs.begin(), rs.end()), fc(rc.begin(), rc.end());
        rs_ = buffer(fs.size() * sizeof(float), fs.data());
        rc_ = buffer(fc.size() * sizeof(float), fc.data());

        const float flam = float(lam), fmu2 = float(mu2), scale = float(1.0 / double(n3_));
        arg(p.stress, 0, pv_); arg(p.stress, 1, w_); arg(p.stress, 2, chi_); arg(p.stress, 3, d_);
        value(p.stress, 4, flam); value(p.stress, 5, fmu2);
        arg(p.project, 0, w_); arg(p.project, 1, rs_); arg(p.project, 2, rc_); value(p.project, 3, scale);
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
        for (cl_mem m : { x_, r_, pv_, w_, partial_, st_, chi_, d_, tw_, rs_, rc_ })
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
        x.resize(size_t(kFields) * n3_);
        check(cl_->EnqueueReadBuffer(c_.queue, x_, CL_TRUE, 0, x.size() * sizeof(cf), x.data(), 0, nullptr, nullptr), "download");
        float st[ST_SIZE] = {};
        readState(st);
        for (int q = 0; q < 3; ++q) {
            const float a = st[ST_SCALE + 2 * q] > 0.0f ? 1.0f / st[ST_SCALE + 2 * q] : 1.0f;
            const float b = st[ST_SCALE + 2 * q + 1] > 0.0f ? 1.0f / st[ST_SCALE + 2 * q + 1] : 1.0f;
            for (size_t i = size_t(q * 6) * n3_; i < size_t(q * 6 + 6) * n3_; ++i) x[i] = cf(x[i].real() * a, x[i].imag() * b);
        }
    }

    /**
     * Conjugate gradients from x = 0 on the right side in r / p, the six loads at once. A load stops when the
     * residual the recurrence carries is under tol |b|, or at a breakdown. `shown` >= 0 replaces the residual
     * reported to `progress`. Returns false when stopped.
     */
    bool cg(double tol, int maxIter, double shown, std::array<double, 6>& rel, std::array<int, 6>& iters,
            int& steps, const Progress& progress, const std::atomic<bool>* cancel)
    {
        const float ftol = float(tol);
        value(p_.cgBeta, 2, ftol);
        dot(r_, r_);
        run(p_.cgInit, 8, 0);
        float st[ST_SIZE] = {};
        int reported = 0;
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
                steps += it - reported;
                reported = it;
                int active = 0;
                double worst = 0.0;
                for (int l = 0; l < 6; ++l) {
                    active += st[ST_ACTIVE + l] > 0.5f ? 1 : 0;
                    worst = std::max(worst, double(st[ST_REL + l]));
                }
                if (progress) progress(steps, shown >= 0.0 ? shown : worst, 6 - active);
                if (cancel && cancel->load()) return false;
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
        const size_t groups = size_t(kFields) * size_t(n_) * size_t(n_) / size_t(p_.lines);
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
    int n_;
    size_t n3_;
    cl_mem x_ = nullptr, r_ = nullptr, pv_ = nullptr, w_ = nullptr, partial_ = nullptr, st_ = nullptr, chi_ = nullptr,
           d_ = nullptr, tw_ = nullptr, rs_ = nullptr, rc_ = nullptr;
};

} // namespace

Device device()
{
    return context().info;
}

bool supportedSize(int n)
{
    return n >= 2 && n <= 1024 && !radixPlan(n).empty();
}

size_t bytesNeeded(int n)
{
    const size_t n3 = size_t(n) * size_t(n) * size_t(n);
    return 4 * size_t(kFields) * n3 * sizeof(cf) + n3;
}

Result solve(const Problem& pb, const Progress& progress, const std::atomic<bool>* cancel)
{
    Result out;
    const auto clock = std::chrono::steady_clock::now();
    auto elapsed = [clock] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - clock).count(); };
    Context& c = context();
    out.device = c.info.name;
    if (!c.info.available) {
        out.error = c.info.reason;
        return out;
    }
    const int n = pb.n;
    if (!pb.solid || n < 2) {
        out.error = "the cell is not an n x n x n field";
        return out;
    }
    if (!supportedSize(n)) {
        out.error = "the GPU solver takes grids of 2^a 3^b 5^c 7^d voxels up to 1024, not " + std::to_string(n);
        return out;
    }
    const size_t n3 = size_t(n) * size_t(n) * size_t(n);
    if (bytesNeeded(n) > c.info.globalBytes / 10 * 8 || size_t(kFields) * n3 * sizeof(cf) > c.info.maxAllocBytes) {
        out.error = "a " + std::to_string(n) + "^3 cell needs " + std::to_string(bytesNeeded(n) >> 20) + " MB of GPU memory, "
                    + c.info.name + " has " + std::to_string(c.info.globalBytes >> 20) + " MB";
        return out;
    }

    // The void: isotropic, E = eta x C11 of the solid, nu 0.3 (ffth::isotropic_C); D = solid - void.
    const double ev = pb.voidEta * pb.Cs[0][0];
    const double lam = ev * kVoidNu / ((1.0 + kVoidNu) * (1.0 - 2.0 * kVoidNu));
    const double mu2 = ev / (1.0 + kVoidNu);
    double Cv[6][6] = {}, D[6][6];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) Cv[i][j] = lam;
    for (int i = 0; i < 6; ++i) Cv[i][i] += mu2;
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 6; ++j) D[i][j] = pb.Cs[i][j] - Cv[i][j];

    // Willot's rotated wave vector: sin(pi k / n) along its own axis times cos(pi k / n) along the others, the
    // Nyquist index taken as sin = 1 (its sign; the mode is its own mirror), cos = 0.
    std::vector<double> rs(static_cast<size_t>(n)), rc(static_cast<size_t>(n));
    for (int k = 0; k < n; ++k) {
        const int kk = k <= n / 2 ? k : k - n;
        const bool nyquist = n % 2 == 0 && 2 * std::abs(kk) == n;
        const double a = M_PI * kk / n;
        rs[size_t(k)] = nyquist ? (kk > 0 ? 1.0 : -1.0) : std::sin(a);
        rc[size_t(k)] = nyquist ? 0.0 : std::cos(a);
    }

    std::lock_guard<std::mutex> lock(c.solving);
    try {
        Program& prog = program(c, n);
        GpuRun gpu(c, prog, pb, rs, rc, lam, mu2, D);

        // Rounds of: the residual in double precision on the CPU -> conjugate gradients in single precision on the GPU
        // for the correction -> e += correction and the true residual b - A e in double precision. The first round goes
        // straight to `tol` while the void is at least `refineBelowEta` of the solid (with the 1e-4 void that is one
        // round and a short second one), else to 1e-3 of its right side like every later round.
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
        CpuOperator cpu(pb, rs, rc, lam, mu2, D);
        std::vector<cd> E(cpu.size(), 0.0), b, res, eOld, resOld, Ae, d;
        for (int p = 0; p < 3; ++p) {
            std::fill_n(E.begin() + std::ptrdiff_t(size_t(p * 6 + 2 * p) * n3), n3, cd(1.0, 0.0));
            std::fill_n(E.begin() + std::ptrdiff_t(size_t(p * 6 + 2 * p + 1) * n3), n3, cd(0.0, 1.0));
        }
        cpu.apply(E, b);
        for (cd& v : b) v = -v;
        std::vector<cd> e(cpu.size(), 0.0);   // the answer, pair layout
        res = b;
        const std::array<double, 6> bn2 = norms2(b, n3);
        std::array<double, 6> bn{};
        for (int l = 0; l < 6; ++l) bn[size_t(l)] = std::sqrt(bn2[size_t(l)]);
        // a load whose right side is 0 (shear in the plane of flat layers: the stress is already in equilibrium) is
        // solved by e = 0, its relative residual is 0
        auto relOf = [&](const std::vector<cd>& r) {
            const std::array<double, 6> r2 = norms2(r, n3);
            std::array<double, 6> o{};
            for (int l = 0; l < 6; ++l) o[size_t(l)] = bn[size_t(l)] > 0.0 ? std::sqrt(r2[size_t(l)]) / bn[size_t(l)] : 0.0;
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
        auto residual = [&] {
            cpu.apply(e, Ae);
            for (size_t i = 0; i < b.size(); ++i) res[i] = b[i] - Ae[i];
            return relOf(res);
        };
        std::array<double, 6> rel = relOf(res);
        std::array<int, 6> total{};
        std::array<bool, 6> project{};
        project.fill(true);
        std::vector<cf> rhs(cpu.size()), xf;
        std::vector<cd> raw;
        int rounds = 0, steps = 0;
        auto worst = [&] { return *std::max_element(rel.begin(), rel.end()); };
        auto mostIters = [&] { return *std::max_element(total.begin(), total.end()); };
        auto open = [&](int l) { return !(rel[size_t(l)] < pb.tol); };
        auto stopped = [&] {
            out.cancelled = true;
            out.seconds = elapsed();
            return out;
        };
        while (rounds < 1 + kOuterRounds && std::any_of(rel.begin(), rel.end(), [&](double r) { return !(r < pb.tol); })
               && mostIters() < pb.maxIter) {
            // Each unfinished load's residual scaled to 1 is the right side of the correction; a finished one gets 0.
            const std::array<double, 6> r2 = norms2(res, n3);
            std::array<double, 6> s{};
            for (int l = 0; l < 6; ++l) s[size_t(l)] = open(l) && r2[size_t(l)] > 0.0 ? std::sqrt(r2[size_t(l)]) : 0.0;
            for (int p = 0; p < 3; ++p) {
                const double a = s[size_t(2 * p)] > 0.0 ? 1.0 / s[size_t(2 * p)] : 0.0;
                const double bb = s[size_t(2 * p + 1)] > 0.0 ? 1.0 / s[size_t(2 * p + 1)] : 0.0;
                for (size_t i = size_t(p * 6) * n3; i < size_t(p * 6 + 6) * n3; ++i)
                    rhs[i] = cf(float(res[i].real() * a), float(res[i].imag() * bb));
            }
            const bool plain = rounds == 0 && pb.voidEta >= pb.refineBelowEta;
            gpu.setRhs(rhs);
            std::array<double, 6> innerRel{};
            std::array<int, 6> its{};
            // The correction's own tolerance, relative to its right side: the plain round to `tol` (not below what
            // single precision resolves: run past it, CG in float wanders off), a later round to what the worst load
            // still lacks, at most 1e-3.
            const double inner = plain ? std::max(pb.tol, kFloatFloor) : std::max(kInnerTol, std::min(0.5, 0.3 * pb.tol / worst()));
            if (!gpu.cg(inner, pb.maxIter - mostIters(), plain ? -1.0 : worst(), innerRel, its, steps, progress, cancel))
                return stopped();
            for (int l = 0; l < 6; ++l) total[size_t(l)] += its[size_t(l)];
            ++rounds;
            gpu.readX(xf);
            raw.assign(xf.begin(), xf.end());
            const bool anyProjected = std::any_of(project.begin(), project.end(), [](bool v) { return v; });
            if (anyProjected) cpu.project(xf, d);
            eOld = e;
            resOld = res;
            const std::array<double, 6> before = rel;
            for (int l = 0; l < 6; ++l)
                if (s[size_t(l)] > 0.0) setLoad(e, eOld, l, project[size_t(l)] ? &d : &raw, s[size_t(l)]);
            rel = residual();
            // A projected correction that gained less than a factor 2: that load goes on with the corrections as they come.
            bool again = false;
            for (int l = 0; l < 6; ++l)
                if (s[size_t(l)] > 0.0 && project[size_t(l)] && open(l) && !(rel[size_t(l)] <= 0.5 * before[size_t(l)])) {
                    project[size_t(l)] = false;
                    setLoad(e, eOld, l, &raw, s[size_t(l)]);
                    again = true;
                }
            if (again) rel = residual();
            // A load the round made worse (CG broke down in single precision) takes its correction back.
            bool undone = false;
            for (int l = 0; l < 6; ++l) {
                if (s[size_t(l)] == 0.0 || (rel[size_t(l)] <= before[size_t(l)] && std::isfinite(rel[size_t(l)]))) continue;
                setLoad(e, eOld, l, nullptr, 0.0);
                setLoad(res, resOld, l, nullptr, 0.0);
                rel[size_t(l)] = before[size_t(l)];
                undone = true;
            }
            if (cancel && cancel->load()) return stopped();
            if (undone && !plain) break;   // the corrections stopped helping: what there is, is the answer
        }
        out.refinements = std::max(0, rounds - 1);
        for (int l = 0; l < 6; ++l) {
            out.residual[l] = rel[size_t(l)];
            out.iterations[l] = total[size_t(l)];
        }
        out.converged = std::all_of(std::begin(out.residual), std::end(out.residual), [&](double r) { return r < pb.tol; });

        // Mean stress of every load (a column of C) and the solid's share of the strain energy, in double precision.
        for (int l = 0; l < 6; ++l) {
            const int p = l / 2;
            const bool imag = l % 2 == 1;
            double sum[6] = {}, solidEnergy = 0.0, energy = 0.0;
            for (size_t v = 0; v < n3; ++v) {
                double eps[6];
                for (int k = 0; k < 6; ++k) {
                    const cd& z = e[size_t(p * 6 + k) * n3 + v];
                    eps[k] = (k == l ? 1.0 : 0.0) + (imag ? z.imag() : z.real());
                }
                const bool solid = pb.solid[v] != 0;
                double sig[6];
                for (int i = 0; i < 6; ++i) {
                    double a = 0.0;
                    for (int j = 0; j < 6; ++j) a += (solid ? pb.Cs[i][j] : Cv[i][j]) * eps[j];
                    sig[i] = a;
                    sum[i] += a;
                    energy += eps[i] * a;
                }
                if (solid)
                    for (int i = 0; i < 6; ++i) solidEnergy += eps[i] * sig[i];
            }
            for (int i = 0; i < 6; ++i) out.C[i][l] = sum[i] / double(n3);
            out.share[l] = energy != 0.0 ? solidEnergy / energy : 0.0;
        }
        out.ok = true;
    } catch (const std::exception& ex) {
        out.error = ex.what();
    }
    out.seconds = elapsed();
    return out;
}

} // namespace fftgpu
