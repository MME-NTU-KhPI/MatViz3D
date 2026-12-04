#include "test_wave_nucleation.h"
#include <QTest>
#include <QDebug>
#include "parameters.h"
#include "parent_algorithm.h"
#include "polycrystall.h"
#include "probability_algorithm.h"
#include "lowdiscrepancy.hpp"
#include <array>
#include <set>
#include <tuple>
#include <vector>

namespace {

class TestablePolycrystallWave : public Polycrystall
{
public:
    using Polycrystall::numCubes;
    using Polycrystall::numColors;
    using Polycrystall::voxels;
    using Polycrystall::grains;
    using Polycrystall::seedPoints;
    using Polycrystall::filled_voxels;
    using Polycrystall::flags;
    using Polycrystall::remainingPoints;

    TestablePolycrystallWave(short int nCubes, int nColors, bool thinLayer = false)
        : Polycrystall(nCubes, nColors, Polycrystall::Neighborhood::Moore, thinLayer)
    {
        Allocate_Memory();
    }

    ~TestablePolycrystallWave() override
    {
        if (voxels) {
            Delete3D(voxels);
            voxels = nullptr;
        }
    }
};

} // namespace

void TestWaveNucleation::init()
{
    Parameters::resetDefaults();
    Parameters::seed = 54321;
}

void TestWaveNucleation::cleanup()
{
    Parameters::resetDefaults();
}

void TestWaveNucleation::testWaveOffAllSeedsAtOnce()
{
    const short int size = 4;
    const int colors = 10;
    Parameters::wave_coefficient = 0.0f;
    Parameters::is_wave_generation = false;

    TestablePolycrystallWave algo(size, colors);
    algo.Initialization(false);

    // When wave nucleation is OFF, all seeds must be placed at step 0
    QCOMPARE(static_cast<int>(algo.seedPoints.size()), colors);
    QCOMPARE(algo.getRemainingPoints(), 0);
}

void TestWaveNucleation::testWaveBatchFormulaPolycrystall()
{
    // Check whether ApplyWaveNucleation exists in the merged Polycrystall class.
    // In current Polycrystall (polycrystall.h / polycrystall.cpp), CA growth uses OpenMP
    // atomic CAS front propagation and does not define ApplyWaveNucleation.
    // Per instructions: "First confirm ApplyWaveNucleation exists in the merged Polycrystalline; if not, flag it and skip."
    qWarning() << "[TestWaveNucleation] Checking ApplyWaveNucleation in Polycrystall: METHOD NOT PRESENT in merged Polycrystall.";
    QSKIP("ApplyWaveNucleation is not present in merged Polycrystall; skipping per instructions.");
}

void TestWaveNucleation::testSurfaceModeSkipsWave()
{
    const short int size = 6;
    const int colors = 12;

    // Enable wave generation in Parameters
    Parameters::is_wave_generation = true;
    Parameters::initial_nuclei_count = 3;
    Parameters::wave_coefficient = 0.5f;

    // Create algorithm in surface (thin layer) mode
    TestablePolycrystallWave algo(size, colors, /*isThinLayer=*/true);
    algo.Initialization(true);

    // In surface mode, Parent_Algorithm::Initialization explicitly clears remainingPoints to 0:
    // "numColors = static_cast<int>(seedPoints.size()); remainingPoints = 0;"
    // Thus surface mode skips wave nucleation entirely.
    QCOMPARE(algo.getRemainingPoints(), 0);
    QVERIFY(algo.seedPoints.size() > 0);
}

void TestWaveNucleation::testProbabilityWaveBatchesProgressive()
{
    const short int size = 4;
    const int totalColors = 8;
    const int initialNuclei = 2;

    Parameters::is_wave_generation = true;
    Parameters::initial_nuclei_count = initialNuclei;
    Parameters::wave_peak_fraction = 0.20;
    Parameters::wave_end_fraction = 0.60;

    Probability_Algorithm algo(size, totalColors);
    algo.Allocate_Memory();
    algo.Initialization(true);

    // Initially, only initial_nuclei_count seeds should be placed
    QCOMPARE(algo.seedPoints.size(), static_cast<size_t>(initialNuclei));

    // Run until completion
    int maxIters = 200;
    while (!algo.getDone() && maxIters-- > 0) {
        algo.Next_Iteration();
    }

    // At completion, cumulative seeds placed across all batches must equal totalColors
    QCOMPARE(algo.seedPoints.size(), static_cast<size_t>(totalColors));

    int32_t*** v = algo.getVoxels();
    algo.CleanUp();
    algo.Delete3D(v);
}

void TestWaveNucleation::testProbabilityWaveSobol_data()
{
    QTest::addColumn<QString>("mode");
    QTest::addColumn<int>("size");
    QTest::addColumn<int>("totalColors");

    QTest::newRow("precomputed")       << "Precomputed" << 12 << 60;
    QTest::newRow("stream")            << "Stream"      << 12 << 60;
    // nearly full grid (30 of 64 voxels, the wave takes most of them): points land on
    // taken voxels, so the precomputed list has to move them to the nearest free voxel
    QTest::newRow("precomputed dense") << "Precomputed" << 4  << 30;
    QTest::newRow("stream dense")      << "Stream"      << 4  << 30;
}

void TestWaveNucleation::testProbabilityWaveSobol()
{
    QFETCH(QString, mode);
    QFETCH(int, size);
    QFETCH(int, totalColors);

    const int initialNuclei = 6;
    Parameters::is_wave_generation = true;
    Parameters::initial_nuclei_count = initialNuclei;
    Parameters::wave_peak_fraction = 0.20;
    Parameters::wave_end_fraction = 0.60;
    Parameters::seed_method = Parameters::Sobol;
    Parameters::seed_sigma = 0.3;
    Parameters::wave_seed_mode = mode;

    using Seeds = std::vector<std::array<int, 3>>;
    // QCOMPARE returns from the function it is in, so this one returns void and hands the seeds back by reference
    auto run = [&](Seeds& out) {
        Probability_Algorithm algo(static_cast<short int>(size), totalColors);
        algo.Allocate_Memory();
        algo.Initialization(true);

        // step 0: the first points of the sequence of a totalColors-seed structure
        const auto ref = qmc::seedVoxels(totalColors, size, Parameters::seed, Parameters::seed_sigma);
        QCOMPARE(algo.seedPoints.size(), static_cast<size_t>(initialNuclei));
        for (int i = 0; i < initialNuclei; ++i) {
            QCOMPARE(algo.seedPoints[i].x, ref[i][0]);
            QCOMPARE(algo.seedPoints[i].y, ref[i][1]);
            QCOMPARE(algo.seedPoints[i].z, ref[i][2]);
        }

        int maxIters = 2000;
        while (!algo.getDone() && maxIters-- > 0)
            algo.Next_Iteration();

        // every nucleus of the wave is placed, each on its own voxel
        QCOMPARE(algo.seedPoints.size(), static_cast<size_t>(totalColors));
        std::set<std::tuple<int, int, int>> distinct;
        for (const auto& c : algo.seedPoints)
            distinct.insert({c.x, c.y, c.z});
        QCOMPARE(distinct.size(), static_cast<size_t>(totalColors));

        out.clear();
        for (const auto& c : algo.seedPoints) out.push_back({c.x, c.y, c.z});

        int32_t*** v = algo.getVoxels();
        algo.CleanUp();
        algo.Delete3D(v);
    };

    Seeds first, second;
    run(first);
    if (QTest::currentTestFailed()) return;
    run(second);
    if (QTest::currentTestFailed()) return;
    QVERIFY(second == first);   // same seed, same nuclei
}
