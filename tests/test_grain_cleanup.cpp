#include "test_grain_cleanup.h"
#include <QTest>
#include <QCommandLineParser>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <random>
#include <set>
#include <vector>
#include <omp.h>
#include "algorithmfactory.h"
#include "commandline_parser.h"
#include "grainclean.hpp"
#include "parameters.h"

namespace {

// A cube in one block with the int*** view the functions take
struct Cube
{
    int n;
    std::vector<int32_t> data;
    std::vector<int32_t*> rows;
    std::vector<int32_t**> planes;

    Cube(int size, int32_t grain) : n(size), data(size_t(size) * size * size, grain), rows(size_t(size) * size), planes(size)
    {
        for (int i = 0; i < n * n; ++i) rows[i] = data.data() + size_t(i) * n;
        for (int i = 0; i < n; ++i) planes[i] = rows.data() + size_t(i) * n;
    }
    Cube(const Cube&) = delete;
    Cube& operator=(const Cube&) = delete;

    int32_t*** v() { return planes.data(); }
    int32_t& at(int x, int y, int z) { return planes[x][y][z]; }
    void box(int x0, int x1, int y0, int y1, int z0, int z1, int32_t grain)   // inclusive
    {
        for (int x = x0; x <= x1; ++x)
            for (int y = y0; y <= y1; ++y)
                for (int z = z0; z <= z1; ++z) at(x, y, z) = grain;
    }
    int count(int32_t grain) const { return int(std::count(data.begin(), data.end(), grain)); }
};

// Nearest of the seeds on the periodic cube, then a share of the voxels redrawn: ragged grains with loose pieces
void fillNoisy(Cube& c, int grains, double noise)
{
    std::mt19937 rng(7);
    std::vector<std::array<int, 3>> seeds;
    for (int g = 0; g < grains; ++g) seeds.push_back({int(rng() % c.n), int(rng() % c.n), int(rng() % c.n)});
    auto d = [&](int a, int b) { const int k = std::abs(a - b); return std::min(k, c.n - k); };
    for (int x = 0; x < c.n; ++x)
        for (int y = 0; y < c.n; ++y)
            for (int z = 0; z < c.n; ++z)
            {
                int best = 0, bestD = 1 << 30;
                for (int g = 0; g < grains; ++g)
                {
                    const int dx = d(x, seeds[g][0]), dy = d(y, seeds[g][1]), dz = d(z, seeds[g][2]);
                    const int s = dx * dx + dy * dy + dz * dz;
                    if (s < bestD) { bestD = s; best = g; }
                }
                if (rng() % 1000 < noise * 1000) best = int(rng() % grains);
                c.at(x, y, z) = 2 * best + 1;   // ids with gaps
            }
}

} // namespace

void TestGrainCleanup::init()
{
    Parameters::resetDefaults();
    m_threads = omp_get_max_threads();
}

void TestGrainCleanup::cleanup()
{
    omp_set_num_threads(m_threads);
    Parameters::resetDefaults();
}

void TestGrainCleanup::testSingleForeignVoxelDisappears()
{
    Cube c(8, 1);
    c.at(4, 4, 4) = 2;
    QCOMPARE(grainclean::majorityPass(c.v(), c.n, false), size_t(1));
    QCOMPARE(c.count(1), 512);
}

void TestGrainCleanup::testFlatBoundaryStays()
{
    for (bool periodic : {false, true})
    {
        Cube c(8, 1);
        c.box(4, 7, 0, 7, 0, 7, 2);
        const std::vector<int32_t> before = c.data;
        QCOMPARE(grainclean::clean(c.v(), c.n, periodic, 3), size_t(0));
        QVERIFY(c.data == before);
    }
}

void TestGrainCleanup::testEqualVotesChangeNothing()
{
    // 13 neighbours of the centre are its own grain, 13 the other: no strict majority
    Cube c(3, 1);
    for (size_t i = 14; i < 27; ++i) c.data[i] = 2;
    grainclean::majorityPass(c.v(), c.n, true);
    QCOMPARE(c.at(1, 1, 1), 1);

    // One more vote decides
    Cube e(3, 1);
    for (size_t i = 14; i < 27; ++i) e.data[i] = 2;
    e.data[0] = 2;
    grainclean::majorityPass(e.v(), e.n, true);
    QCOMPARE(e.at(1, 1, 1), 2);

    // Two foreign grains with equal votes: the first in the order of the neighbours
    Cube f(3, 5);
    for (size_t i = 0; i < 27; ++i) f.data[i] = i < 13 ? 9 : 4;
    f.at(1, 1, 1) = 5;
    grainclean::majorityPass(f.v(), f.n, true);
    QCOMPARE(f.at(1, 1, 1), 9);
}

void TestGrainCleanup::testLargestPartStays()
{
    Cube c(12, 1);
    c.box(1, 4, 1, 4, 1, 4, 2);     // 64 voxels
    c.box(8, 10, 8, 10, 8, 10, 2);  // 27 voxels
    QCOMPARE(grainclean::largestPart(c.v(), c.n, false), size_t(27));
    QCOMPARE(c.count(2), 64);
    QCOMPARE(c.at(2, 2, 2), 2);
    QCOMPARE(c.at(9, 9, 9), 1);
    QCOMPARE(c.count(0), 0);
}

void TestGrainCleanup::testGrainAcrossThePeriodicFace()
{
    auto fill = [](Cube& c) {
        c.box(0, 1, 2, 5, 2, 5, 2);
        c.box(7, 9, 2, 5, 2, 5, 2);
    };
    Cube periodic(10, 1);
    fill(periodic);
    QCOMPARE(grainclean::largestPart(periodic.v(), periodic.n, true), size_t(0));
    QCOMPARE(periodic.count(2), 80);

    Cube cut(10, 1);
    fill(cut);
    QCOMPARE(grainclean::largestPart(cut.v(), cut.n, false), size_t(32));
    QCOMPARE(cut.count(2), 48);
    QCOMPARE(cut.at(0, 3, 3), 1);
}

void TestGrainCleanup::testEmptyVoxelsStay()
{
    Cube c(16, 1);
    fillNoisy(c, 12, 0.2);
    std::mt19937 rng(3);
    for (int32_t& g : c.data) if (rng() % 4 == 0) g = 0;
    const std::vector<int32_t> before = c.data;
    grainclean::clean(c.v(), c.n, true, 2);
    for (size_t i = 0; i < before.size(); ++i) QCOMPARE(c.data[i] == 0, before[i] == 0);
}

void TestGrainCleanup::testIslandInEmptySpaceKeepsItsId()
{
    Cube c(12, 0);
    c.box(1, 4, 1, 4, 1, 4, 3);
    c.box(8, 9, 8, 9, 8, 9, 3);
    const std::vector<int32_t> before = c.data;
    QCOMPARE(grainclean::largestPart(c.v(), c.n, true), size_t(0));
    QVERIFY(c.data == before);

    Cube empty(4, 0);
    QCOMPARE(grainclean::clean(empty.v(), empty.n, true, 2), size_t(0));
    QCOMPARE(grainclean::countGrains(empty.v(), empty.n), size_t(0));
}

void TestGrainCleanup::testThreadsDoNotMatter()
{
    std::vector<int32_t> result[2];
    for (int k = 0; k < 2; ++k)
    {
        Cube c(32, 1);
        fillNoisy(c, 40, 0.3);
        omp_set_num_threads(k == 0 ? 1 : 8);
        QVERIFY(grainclean::clean(c.v(), c.n, true, 2) > 0);
        result[k] = c.data;
    }
    QVERIFY(result[0] == result[1]);
}

void TestGrainCleanup::testNoNewIds()
{
    for (bool periodic : {false, true})
    {
        Cube c(24, 1);
        fillNoisy(c, 30, 0.3);
        const std::vector<int32_t> before = c.data;
        const std::set<int32_t> ids(before.begin(), before.end());
        const size_t changed = grainclean::clean(c.v(), c.n, periodic, 2);

        size_t different = 0;
        for (size_t i = 0; i < before.size(); ++i) different += before[i] != c.data[i];
        QCOMPARE(changed, different);

        const std::set<int32_t> left(c.data.begin(), c.data.end());
        QVERIFY(std::includes(ids.begin(), ids.end(), left.begin(), left.end()));
        QCOMPARE(grainclean::countGrains(c.v(), c.n), left.size());
        QCOMPARE(grainclean::largestPart(c.v(), c.n, periodic), size_t(0));   // every grain is one piece
    }
}

void TestGrainCleanup::testZeroPassesChangeNothing()
{
    Cube c(16, 1);
    fillNoisy(c, 12, 0.3);
    const std::vector<int32_t> before = c.data;
    QCOMPARE(grainclean::clean(c.v(), c.n, true, 0), size_t(0));
    QVERIFY(c.data == before);
}

void TestGrainCleanup::testOption()
{
    QCOMPARE(Parameters::grain_smooth, 0);

    auto run = [](const QString& value) {
        QCommandLineParser parser;
        Commandline_Parser::setupParser(parser);
        QString err;
        return parser.parse({ "MatViz3D", "--grain_smooth=" + value }) && Commandline_Parser::processOptions(parser, &err);
    };
    QVERIFY(run("2"));
    QCOMPARE(Parameters::grain_smooth, 2);
    for (const char* bad : {"-1", "11", "abc", "1.5", ""})
    {
        QVERIFY2(!run(bad), bad);
        QCOMPARE(Parameters::grain_smooth, 2);
    }
    QVERIFY(run("10"));
    QVERIFY(run("0"));
    QCOMPARE(Parameters::grain_smooth, 0);

    // Only the algorithms whose ids are grains with rough boundaries offer it
    for (const char* const name : {"Probability", "Polycrystall", "Voronoi", "Composite", "Lattice", "DLCA"})
    {
        bool offered = false;
        for (const ParamField& f : AlgorithmFactory::instance().schemaFor(name)) offered |= f.key == "grain_smooth";
        QCOMPARE(offered, QString(name) == "Probability" || QString(name) == "Polycrystall");
    }
}
