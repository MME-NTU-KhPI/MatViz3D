#include "test_growth_conflicts.h"
#include <QTest>
#include <memory>
#include <set>
#include <vector>
#include <omp.h>
#include "parameters.h"
#include "polycrystall.h"
#include "probability_algorithm.h"

namespace {

// Owns the voxel array, which the program hands over to Parameters
struct Run
{
    std::unique_ptr<Parent_Algorithm> algo;
    int32_t*** voxels = nullptr;

    Run(const QString& name, int size, int grains, float stefan, bool wave, unsigned int seed)
    {
        Parameters::resetDefaults();
        Parameters::seed = seed;
        Parameters::stefan_number = stefan;
        Parameters::is_wave_generation = wave;
        Parameters::initial_nuclei_count = 5;
        if (name == "Probability")
            algo = std::make_unique<Probability_Algorithm>(static_cast<short>(size), grains);
        else
            algo = std::make_unique<Polycrystall>(static_cast<short>(size), grains, Polycrystall::neighborhoodFromString(name));
        algo->setPeriodicStructure(true);
        voxels = algo->Allocate_Memory();
        algo->Initialization(wave);
    }
    ~Run() { delete[] voxels[0][0]; delete[] voxels[0]; delete[] voxels; }
    Run(const Run&) = delete;
    Run& operator=(const Run&) = delete;

    std::vector<int32_t> finish()
    {
        algo->Generate_To_End();
        const size_t n = algo->getNumCubes();
        return std::vector<int32_t>(voxels[0][0], voxels[0][0] + n * n * n);
    }
};

void addCases()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<float>("stefan");
    QTest::addColumn<bool>("wave");
    QTest::newRow("Probability") << "Probability" << 0.0f << false;
    QTest::newRow("Probability, thermal limit") << "Probability" << 100.0f << false;
    QTest::newRow("Moore") << "Moore" << 0.0f << false;
    QTest::newRow("von Neumann") << "Neumann" << 0.0f << false;
    QTest::newRow("Radial") << "Radial" << 0.0f << false;
}

} // namespace

void TestGrowthConflicts::init()
{
    m_threads = omp_get_max_threads();
}

void TestGrowthConflicts::cleanup()
{
    omp_set_num_threads(m_threads);
    Parameters::resetDefaults();
}

void TestGrowthConflicts::testStructureDoesNotDependOnThreads_data()
{
    addCases();
    QTest::newRow("Probability, wave") << "Probability" << 0.0f << true;
    QTest::newRow("Probability, wave, thermal limit") << "Probability" << 300.0f << true;
}

void TestGrowthConflicts::testStructureDoesNotDependOnThreads()
{
    QFETCH(QString, name);
    QFETCH(float, stefan);
    QFETCH(bool, wave);

    omp_set_num_threads(1);
    const std::vector<int32_t> reference = Run(name, 40, 200, stefan, wave, 7).finish();
    QVERIFY(std::find(reference.begin(), reference.end(), 0) == reference.end());
    for (int threads : { 2, 3, 8, 8 }) {
        omp_set_num_threads(threads);
        QVERIFY2(Run(name, 40, 200, stefan, wave, 7).finish() == reference, qPrintable(QString("%1 threads").arg(threads)));
    }
}

void TestGrowthConflicts::testGrainIdGivesNoAdvantage_data()
{
    addCases();
}

// The seeds are placed independently of their ids, so the first and the last quarter of the ids
// must get equal volumes. With "the smallest id wins" the ratio was 1.2 .. 1.5.
void TestGrowthConflicts::testGrainIdGivesNoAdvantage()
{
    QFETCH(QString, name);
    QFETCH(float, stefan);

    const int grains = 400;
    double first = 0.0, last = 0.0;
    for (unsigned int seed = 1; seed <= 20; ++seed)
        for (int32_t id : Run(name, 40, grains, stefan, false, seed).finish()) {
            if (id <= grains / 4) first += 1.0;
            else if (id > grains - grains / 4) last += 1.0;
        }
    const double ratio = first / last;
    qInfo() << name << "volume of the first quarter of ids / the last quarter:" << ratio;
    QVERIFY2(ratio > 0.93 && ratio < 1.07, qPrintable(QString::number(ratio)));
}

void TestGrowthConflicts::testFrontIsCompleteAndWithoutRepeats_data()
{
    QTest::addColumn<float>("stefan");
    QTest::addColumn<bool>("wave");
    QTest::newRow("no limit") << 0.0f << false;
    QTest::newRow("limit") << 100.0f << false;
    QTest::newRow("strong limit") << 1000.0f << false;
    QTest::newRow("limit, wave") << 300.0f << true;
}

// After every step the front holds each filled voxel with an empty neighbour, once. A cell lost
// when the active cells are replaced would leave voxels to fillIsolatedVoxels() unnoticed.
void TestGrowthConflicts::testFrontIsCompleteAndWithoutRepeats()
{
    QFETCH(float, stefan);
    QFETCH(bool, wave);

    const int n = 20;
    Run run("Probability", n, 30, stefan, wave, 3);
    int steps = 0;
    while (!run.algo->getDone() && ++steps < 5000) {
        run.algo->Next_Iteration();
        std::set<int> front;
        const auto cells = run.algo->getGrains();
        for (const auto& c : cells) {
            QVERIFY(run.voxels[c.x][c.y][c.z] != 0);
            front.insert((c.x * n + c.y) * n + c.z);
        }
        QCOMPARE(front.size(), cells.size());

        for (int x = 0; x < n; ++x)
            for (int y = 0; y < n; ++y)
                for (int z = 0; z < n; ++z) {
                    if (run.voxels[x][y][z] == 0 || front.count((x * n + y) * n + z)) continue;
                    for (int d = 0; d < 27; ++d)
                        QVERIFY2(run.voxels[(x + d / 9 - 1 + n) % n][(y + d / 3 % 3 - 1 + n) % n][(z + d % 3 - 1 + n) % n] != 0,
                                 "a growing cell is missing from the front");
                }
    }
    QVERIFY(steps < 5000);
}
