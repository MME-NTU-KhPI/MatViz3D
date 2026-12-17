#include <QGuiApplication>
#include <QTest>
#include <iostream>
#include "parameters.h"
#include "test_polycrystall_seeding.h"
#include "test_polycrystall_growth.h"
#include "test_growth_conflicts.h"
#include "test_grain_cleanup.h"
#include "test_grain_aspect.h"
#include "test_wave_nucleation.h"
#include "test_texturemath.h"
#include "test_hillcriterion.h"
#include "test_svgexporter.h"
#include "test_commandline_parser.h"
#include "test_lattice.h"
#include "test_ffthomog.h"
#include "test_printability.h"
#include "test_datasetbrowser.h"
#include "test_seed_distribution.h"
#include "test_propertysearch.h"
#include "test_celldecoder.h"
#include "test_celldiffusion.h"
#include "test_cellpredictor.h"
#include "test_cellstiffness.h"
#include "test_requestcheck.h"
#include "test_dlca.h"
#include "test_voxelgrid.h"
#include "test_points_input.h"
#include "test_param_panel.h"
#include "test_ansys_locate.h"
#include "test_ansys_mesh.h"
#include "test_hdf5_geometry.h"
#include "test_numeric_locale.h"
#include "test_material_db.h"
#include "numericlocale.h"

int main(int argc, char *argv[])
{
    // QGuiApplication is required for GUI math/color primitives (QMatrix4x4, QColor, QRgb)
    // but operates headlessly without opening any windows.
    QGuiApplication app(argc, argv);

    useCNumericFormat();   // numbers keep the C format (BUG-025, BUG-026)

    int totalFailures = 0;

    // MATVIZ_TEST_SUITE=<name>: run that suite only (QTest's own arguments then name its functions)
    const QString onlySuite = qEnvironmentVariable("MATVIZ_TEST_SUITE");
    auto runSuite = [&](QObject* testObject, const char* name) {
        if (!onlySuite.isEmpty() && onlySuite != QLatin1String(name)) return;
        std::cout << "\n=======================================================\n";
        std::cout << " Running Suite: " << name << "\n";
        std::cout << "=======================================================\n" << std::flush;
        Parameters::resetDefaults();
        int result = QTest::qExec(testObject, argc, argv);
        Parameters::resetDefaults();
        if (result != 0) {
            totalFailures++;
        }
    };

    TestPolycrystallSeeding testSeeding;
    runSuite(&testSeeding, "TestPolycrystallSeeding");

    TestPolycrystallGrowth testGrowth;
    runSuite(&testGrowth, "TestPolycrystallGrowth");

    TestGrowthConflicts testConflicts;
    runSuite(&testConflicts, "TestGrowthConflicts");

    TestGrainCleanup testCleanup;
    runSuite(&testCleanup, "TestGrainCleanup");

    TestGrainAspect testAspect;
    runSuite(&testAspect, "TestGrainAspect");

    TestWaveNucleation testWave;
    runSuite(&testWave, "TestWaveNucleation");

    TestTextureMath testTextureMath;
    runSuite(&testTextureMath, "TestTextureMath");

    TestHillCriterion testHill;
    runSuite(&testHill, "TestHillCriterion");

    TestSvgExporter testSvg;
    runSuite(&testSvg, "TestSvgExporter");

    TestCommandlineParser testCli;
    runSuite(&testCli, "TestCommandlineParser");

    TestLattice testLattice;
    runSuite(&testLattice, "TestLattice");

    TestFftHomog testFft;
    runSuite(&testFft, "TestFftHomog");

    TestPrintability testPrint;
    runSuite(&testPrint, "TestPrintability");

    TestDatasetBrowser testBrowser;
    runSuite(&testBrowser, "TestDatasetBrowser");

    TestSeedDistribution testSeeds;
    runSuite(&testSeeds, "TestSeedDistribution");

    TestPropertySearch testSelector;
    runSuite(&testSelector, "TestPropertySearch");

    TestCellDecoder testDecoder;
    runSuite(&testDecoder, "TestCellDecoder");

    TestCellDiffusion testDiffusion;
    runSuite(&testDiffusion, "TestCellDiffusion");

    TestCellPredictor testPredictor;
    runSuite(&testPredictor, "TestCellPredictor");

    TestCellStiffness testStiffness;
    runSuite(&testStiffness, "TestCellStiffness");

    TestRequestCheck testRequestCheck;
    runSuite(&testRequestCheck, "TestRequestCheck");

    TestDlca testDlca;
    runSuite(&testDlca, "TestDlca");

    TestVoxelGrid testVoxelGrid;
    runSuite(&testVoxelGrid, "TestVoxelGrid");

    TestPointsInput testPointsInput;
    runSuite(&testPointsInput, "TestPointsInput");

    TestParamPanel testParamPanel;
    runSuite(&testParamPanel, "TestParamPanel");

    TestAnsysLocate testAnsysLocate;
    runSuite(&testAnsysLocate, "TestAnsysLocate");

    TestAnsysMesh testAnsysMesh;
    runSuite(&testAnsysMesh, "TestAnsysMesh");

    TestHdf5Geometry testHdf5Geometry;
    runSuite(&testHdf5Geometry, "TestHdf5Geometry");

    TestNumericLocale testNumericLocale;
    runSuite(&testNumericLocale, "TestNumericLocale");

    TestMaterialDb testMaterialDb;
    runSuite(&testMaterialDb, "TestMaterialDb");

    std::cout << "\n=======================================================\n";
    if (totalFailures == 0) {
        std::cout << " ALL MATVIZ3D TEST SUITES PASSED!\n";
    } else {
        std::cout << " " << totalFailures << " TEST SUITE(S) FAILED!\n";
    }
    std::cout << "=======================================================\n" << std::flush;

    return totalFailures;
}
