#include "test_ansys_mesh.h"
#include "ansyswrapper.h"
#include "voxelgrid.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

namespace {

class ApdlWrapper : public ansysWrapper
{
public:
    ApdlWrapper() : ansysWrapper(true, false) {}
    const QString& apdl() const { return m_apdl; }
};

// 4^3 cube in three slabs along x: grains 1, 2, 3.
std::shared_ptr<VoxelGrid> threeSlabs()
{
    auto g = VoxelGrid::create(4);
    for (int x = 0; x < 4; ++x)
        for (int y = 0; y < 4; ++y)
            for (int z = 0; z < 4; ++z)
                g->rows()[x][y][z] = x < 2 ? 1 : (x == 2 ? 2 : 3);
    return g;
}

// Runs the mesher in its own working directory, as the program would be run
// from one; `seedFile` is what crystallization_seeds.csv holds there (empty:
// no file at all).
QString meshIn(const QByteArray& seedFile)
{
    QTemporaryDir dir;
    const QString cwd = QDir::currentPath();
    QDir::setCurrent(dir.path());
    if (!seedFile.isEmpty()) {
        QFile f("crystallization_seeds.csv");
        if (f.open(QIODevice::WriteOnly))
            f.write(seedFile);
    }
    auto grid = threeSlabs();
    ApdlWrapper wr;
    wr.createFEfromArray8Node(grid->rows(), 4, 3, true, {});
    QDir::setCurrent(cwd);
    return wr.apdl();
}

int count(const QString& apdl, const QString& pattern)
{
    return int(apdl.count(QRegularExpression(pattern, QRegularExpression::MultilineOption)));
}

} // namespace

// A seed file left by another structure (one seed) used to decide the number
// of coordinate systems: grains 2 and 3 got none and lost their orientation
// (BUG-018). Now it is ignored: CS 11 (void) + one per grain id.
void TestAnsysMesh::testOneLocalCsPerGrainFromTheGrid()
{
    const QString apdl = meshIn("x,y,z,color\n1,1,1,1\n");
    QCOMPARE(count(apdl, "^LOCAL,"), 4);
    QVERIFY(apdl.contains("LOCAL,14,"));
    QVERIFY(!apdl.contains("LOCAL,15,"));
    // grain 3 is the slab x = 3: its CS sits at the slab's centroid
    QVERIFY(QRegularExpression("^LOCAL,14,0,3,1\\.5,1\\.5,", QRegularExpression::MultilineOption)
                .match(apdl).hasMatch());
    QCOMPARE(apdl, meshIn(QByteArray()) );   // the file makes no difference
}

// Without the file the mesher returned before writing a single element.
void TestAnsysMesh::testNoSeedFileStillMeshes()
{
    const QString apdl = meshIn(QByteArray());
    QVERIFY(apdl.contains("NBLOCK"));
    QVERIFY(apdl.contains("EBLOCK"));
    QCOMPARE(count(apdl, "^LOCAL,"), 4);
}
