#include "test_voxelgrid.h"

#include <QTemporaryDir>
#include <QTest>
#include <memory>
#include "algorithmfactory.h"
#include "hdf5wrapper.h"
#include "parameters.h"
#include "voxelgrid.h"

// Voxel (x, y, z) is data()[(x n + y) n + z], and rows()[x][y][z] reads the same
// voxel: the layout of Parent_Algorithm::Create3D, which the solvers and the HDF5
// writer still index through int32_t***.
void TestVoxelGrid::testLayoutMatchesRows()
{
    auto g = VoxelGrid::create(5);
    QVERIFY(g);
    QCOMPARE(g->size(), 5);
    QCOMPARE(g->voxelCount(), size_t(125));
    for (size_t v = 0; v < g->voxelCount(); ++v) QCOMPARE(g->data()[v], 0);

    g->at(1, 2, 3) = 7;
    g->at(4, 0, 4) = 9;
    QCOMPARE(g->data()[(1 * 5 + 2) * 5 + 3], 7);
    QCOMPARE(g->rows()[1][2][3], 7);
    QCOMPARE(g->rows()[4][0][4], 9);
    QCOMPARE(g->index(4, 0, 4), size_t((4 * 5 + 0) * 5 + 4));
}

void TestVoxelGrid::testCreateRefusesOutOfRange()
{
    std::string why;
    QVERIFY(!VoxelGrid::create(0, &why));
    QVERIFY(!why.empty());
    why.clear();
    QVERIFY(!VoxelGrid::create(-3, &why));
    QVERIFY(!why.empty());
    why.clear();
    QVERIFY(!VoxelGrid::create(VoxelGrid::kMaxSize + 1, &why));
    QVERIFY(why.find(std::to_string(VoxelGrid::kMaxSize)) != std::string::npos);
}

// BUG-003: replacing the program's grid frees the previous cube once nothing holds it.
void TestVoxelGrid::testReplacedGridIsFreed()
{
    std::weak_ptr<const VoxelGrid> first;
    {
        auto g = VoxelGrid::create(8);
        first = g;
        Parameters::setGrid(g);
    }
    QVERIFY(!first.expired());

    // A worker that copied the pointer keeps the cube alive past the replacement.
    std::shared_ptr<const VoxelGrid> held = Parameters::grid();
    Parameters::setGrid(VoxelGrid::create(4));
    QVERIFY(!first.expired());
    QCOMPARE(held->size(), 8);

    held.reset();
    QVERIFY(first.expired());
    Parameters::setGrid(nullptr);
}

// The algorithm fills a grid it owns; once published, the grid survives the algorithm.
void TestVoxelGrid::testAlgorithmGridOutlivesTheAlgorithm()
{
    Parameters& params = *Parameters::instance();
    params.setSize(6);
    params.setPoints(3);
    params.setAlgorithm("Voronoi");
    auto algo = AlgorithmFactory::instance().createAlgorithm("Voronoi", params);
    QVERIFY(algo);
    QVERIFY(algo->Allocate_Memory());
    QVERIFY(algo->grid());
    QCOMPARE(algo->grid()->size(), 6);
    QCOMPARE(algo->getVoxels(), algo->grid()->rows());

    std::weak_ptr<VoxelGrid> w = algo->grid();
    Parameters::setGrid(algo->grid());
    algo.reset();
    QVERIFY(!w.expired());
    Parameters::setGrid(nullptr);
    QVERIFY(w.expired());
}

// BUG-004: the Size field may already hold the next structure's size; the grid keeps its own.
void TestVoxelGrid::testGridKeepsItsOwnSize()
{
    Parameters::setGrid(VoxelGrid::create(20));
    Parameters::instance()->setSize(400);
    QCOMPARE(Parameters::grid()->size(), 20);
    Parameters::setGrid(nullptr);
}

// BUG-004: the cubeSize written next to a cube is that cube's edge, not the Size field.
void TestVoxelGrid::testMetadataTakesTheCubeSize()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const std::string file = dir.filePath("meta.hdf5").toStdString();
    Parameters::instance()->setAlgorithm("Voronoi");
    Parameters::instance()->setSize(400);
    {
        HDF5Wrapper hdf5(file);
        saveGeometryMetadataToHDF5(hdf5, "/1", QString(), 20);
    }
    HDF5Wrapper hdf5(file, /*readOnly=*/true);
    QCOMPARE(hdf5.readInt("/1", "cubeSize"), 20);
    QCOMPARE(hdf5.readInt("/1/geometry", "cubeSize"), 20);
}
