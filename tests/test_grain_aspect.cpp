#include "test_grain_aspect.h"
#include <QTest>
#include <QCommandLineParser>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>
#include <omp.h>
#include "commandline_parser.h"
#include "parameters.h"
#include "probability_algorithm.h"

namespace {

struct Setup
{
    double b = 2.0;
    double sigma = 0.0;
    double kappa = 1.5;
    bool wave = false;
    bool periodic = true;
    unsigned int seed = 7;
};

// One growth with the half-axes 1 : b : 1; returns the grain ids, x-major
std::vector<int32_t> grow(const Setup& s, int size, int grains)
{
    Parameters::resetDefaults();
    Parameters::seed = s.seed;
    Parameters::halfaxis_a = 1.0f;
    Parameters::halfaxis_b = static_cast<float>(s.b);
    Parameters::halfaxis_c = 1.0f;
    Parameters::aspect_sigma = s.sigma;
    Parameters::aspect_kappa = s.kappa;
    Parameters::is_wave_generation = s.wave;
    Parameters::initial_nuclei_count = 5;
    Probability_Algorithm algo(static_cast<short>(size), grains);
    algo.setPeriodicStructure(s.periodic);
    int32_t*** v = algo.Allocate_Memory();
    algo.Initialization(s.wave);
    algo.Generate_To_End();
    return std::vector<int32_t>(v[0][0], v[0][0] + size_t(size) * size * size);
}

std::vector<double> ranks(const std::vector<double>& x)
{
    std::vector<size_t> o(x.size());
    std::iota(o.begin(), o.end(), 0);
    std::sort(o.begin(), o.end(), [&](size_t i, size_t j) { return x[i] < x[j]; });
    std::vector<double> r(x.size());
    for (size_t i = 0; i < o.size(); ++i) r[o[i]] = double(i);
    return r;
}

double spearman(const std::vector<double>& x, const std::vector<double>& y)
{
    const std::vector<double> rx = ranks(x), ry = ranks(y);
    const double n = double(x.size()), m = (n - 1) / 2;
    double sxy = 0, sxx = 0, syy = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        sxy += (rx[i] - m) * (ry[i] - m);
        sxx += (rx[i] - m) * (rx[i] - m);
        syy += (ry[i] - m) * (ry[i] - m);
    }
    return sxy / std::sqrt(sxx * syy);
}

// Per grain of a non-periodic cube: volume and sqrt(var y / mean of var x, var z)
struct GrainShape { std::vector<double> volume, elongation, aspect; };

GrainShape shapes(const std::vector<int32_t>& v, int n, int grains)
{
    std::vector<double> c(grains + 1, 0), m[3], q[3];
    for (int k = 0; k < 3; ++k) { m[k].assign(grains + 1, 0); q[k].assign(grains + 1, 0); }
    for (int x = 0; x < n; ++x)
        for (int y = 0; y < n; ++y)
            for (int z = 0; z < n; ++z) {
                const int id = v[(size_t(x) * n + y) * n + z];
                if (id <= 0 || id > grains) continue;
                const double p[3] = { double(x), double(y), double(z) };
                c[id] += 1;
                for (int k = 0; k < 3; ++k) { m[k][id] += p[k]; q[k][id] += p[k] * p[k]; }
            }
    GrainShape s;
    for (int id = 1; id <= grains; ++id) {
        if (c[id] < 30) continue;
        double var[3];
        for (int k = 0; k < 3; ++k) var[k] = q[k][id] / c[id] - std::pow(m[k][id] / c[id], 2);
        s.volume.push_back(c[id]);
        s.elongation.push_back(std::sqrt(var[1] / std::max(1e-9, 0.5 * (var[0] + var[2]))));
        s.aspect.push_back(Parameters::grain_aspect.at(id));
    }
    return s;
}

} // namespace

void TestGrainAspect::init()
{
    m_threads = omp_get_max_threads();
}

void TestGrainAspect::cleanup()
{
    omp_set_num_threads(m_threads);
    Parameters::resetDefaults();
}

// sigma 0 keeps the one shared kernel: kappa then plays no role and nothing is published.
void TestGrainAspect::testZeroSigmaKeepsTheStructure()
{
    Setup s;
    const std::vector<int32_t> reference = grow(s, 32, 60);
    QVERIFY(Parameters::grain_aspect.empty());
    s.kappa = 0.0;
    QVERIFY(grow(s, 32, 60) == reference);
    s.sigma = 0.3;
    QVERIFY(grow(s, 32, 60) != reference);
    QCOMPARE(int(Parameters::grain_aspect.size()), 61);
}

// ln(b_g / b) ~ N(0, sigma) clipped at 2.5 sigma, rounded to sigma / 16
void TestGrainAspect::testAspectsFollowTheLognormal()
{
    Parameters::resetDefaults();
    Parameters::halfaxis_a = 1.0f;
    Parameters::halfaxis_b = 2.0f;
    Parameters::aspect_sigma = 0.4;
    const int grains = 4000;
    Probability_Algorithm algo(20, grains);
    algo.Allocate_Memory();
    algo.Initialization(true);   // wave: only a few seeds placed, the kernels cover every id
    QCOMPARE(int(Parameters::grain_aspect.size()), grains + 1);
    double s1 = 0, s2 = 0, lo = 1e9, hi = -1e9;
    for (int id = 1; id <= grains; ++id) {
        const double l = std::log(Parameters::grain_aspect[id] / 2.0);
        s1 += l; s2 += l * l; lo = std::min(lo, l); hi = std::max(hi, l);
    }
    const double mean = s1 / grains, sd = std::sqrt(s2 / grains - mean * mean);
    qInfo() << "ln(b_g/b): mean" << mean << "sd" << sd << "range" << lo << hi;
    QVERIFY(std::abs(mean) < 0.02);
    QVERIFY(sd > 0.37 && sd < 0.41);
    QVERIFY(lo >= -1.0 - 1e-6 && hi <= 1.0 + 1e-6);
}

void TestGrainAspect::testStructureDoesNotDependOnThreads()
{
    for (bool wave : { false, true }) {
        for (double kappa : { 0.0, 1.5 }) {
            Setup s;
            s.sigma = 0.4;
            s.kappa = kappa;
            s.wave = wave;
            omp_set_num_threads(1);
            const std::vector<int32_t> reference = grow(s, 40, 200);
            QVERIFY(std::find(reference.begin(), reference.end(), 0) == reference.end());
            for (int threads : { 2, 3, 8 }) {
                omp_set_num_threads(threads);
                QVERIFY2(grow(s, 40, 200) == reference,
                         qPrintable(QString("wave %1, kappa %2, %3 threads").arg(wave).arg(kappa).arg(threads)));
            }
        }
    }
}

// The grain grown with a larger b is the more elongated one along y.
void TestGrainAspect::testElongationFollowsTheGrain()
{
    Setup s;
    s.sigma = 0.4;
    s.periodic = false;
    const GrainShape g = shapes(grow(s, 64, 200), 64, 200);
    const double rho = spearman(g.elongation, g.aspect);
    qInfo() << g.aspect.size() << "grains, Spearman(elongation, b_g)" << rho;
    QVERIFY(g.aspect.size() > 150);
    QVERIFY(rho > 0.6);
}

// kappa 0: an elongated grain grows smaller; kappa 1.5: its volume hardly depends on b_g (b/a 2).
void TestGrainAspect::testKappaCouplesVolumeAndElongation()
{
    Setup s;
    s.sigma = 0.4;
    s.periodic = false;
    s.kappa = 0.0;
    const GrainShape own = shapes(grow(s, 64, 200), 64, 200);
    s.kappa = 1.5;
    const GrainShape coupled = shapes(grow(s, 64, 200), 64, 200);
    const double r0 = spearman(own.volume, own.aspect), r15 = spearman(coupled.volume, coupled.aspect);
    qInfo() << "Spearman(volume, b_g): kappa 0" << r0 << ", kappa 1.5" << r15;
    QVERIFY(r0 < -0.6);
    QVERIFY(std::abs(r15) < 0.4);
}

void TestGrainAspect::testCommandLine()
{
    Parameters::resetDefaults();
    QString err;
    QVERIFY(Commandline_Parser::applyParameter("aspect_sigma", "0.35", &err));
    QVERIFY(std::abs(Parameters::aspect_sigma - 0.35) < 1e-6);
    QVERIFY(Commandline_Parser::applyParameter("aspect_kappa", "0", &err));
    QCOMPARE(Parameters::aspect_kappa, 0.0);
    QVERIFY(!Commandline_Parser::applyParameter("aspect_sigma", "2", &err));
    QVERIFY(!Commandline_Parser::applyParameter("aspect_kappa", "-1", &err));
    QVERIFY(std::abs(Parameters::aspect_sigma - 0.35) < 1e-6);
}
