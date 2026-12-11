#include "test_hdf5_geometry.h"
#include "loadstepmanager.h"
#include "hdf5wrapper.h"

#include <hdf5.h>

#include <QTemporaryDir>
#include <QtTest>
#include <vector>

namespace {

void writeScalar(hid_t loc, const char* name, int value)
{
    hid_t space = H5Screate(H5S_SCALAR);
    hid_t ds = H5Dcreate2(loc, name, H5T_NATIVE_INT, space, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    H5Dwrite(ds, H5T_NATIVE_INT, H5S_ALL, H5S_ALL, H5P_DEFAULT, &value);
    H5Dclose(ds);
    H5Sclose(space);
}

// A file laid out like the program's own (/last_set, /1/{cubeSize, numPoints,
// voxels}) with the voxels dataset of the given shape: ids 1 .. 3 by x, or
// `negativeAt0` in the first voxel.
QString makeFile(const QTemporaryDir& dir, const char* name, int cubeSize, int numPoints,
                 hsize_t d0, hsize_t d1, hsize_t d2, int negativeAt0 = 0)
{
    const QString path = dir.filePath(name);
    hid_t file = H5Fcreate(path.toLocal8Bit().constData(), H5F_ACC_TRUNC, H5P_DEFAULT, H5P_DEFAULT);
    writeScalar(file, "last_set", 1);
    hid_t grp = H5Gcreate2(file, "1", H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    writeScalar(grp, "cubeSize", cubeSize);
    writeScalar(grp, "numPoints", numPoints);

    std::vector<int32_t> data(d0 * d1 * d2);
    for (hsize_t i = 0; i < d0; ++i)
        for (hsize_t j = 0; j < d1; ++j)
            for (hsize_t k = 0; k < d2; ++k)
                data[(i * d1 + j) * d2 + k] = int32_t(1 + i % 3);
    if (negativeAt0)
        data[0] = negativeAt0;
    const hsize_t dims[3] = { d0, d1, d2 };
    hid_t space = H5Screate_simple(3, dims, nullptr);
    hid_t ds = H5Dcreate2(grp, "voxels", H5T_STD_I32LE, space, H5P_DEFAULT, H5P_DEFAULT, H5P_DEFAULT);
    H5Dwrite(ds, H5T_NATIVE_INT32, H5S_ALL, H5S_ALL, H5P_DEFAULT, data.data());
    H5Dclose(ds);
    H5Sclose(space);
    H5Gclose(grp);
    H5Fclose(file);
    return path;
}

} // namespace

void TestHdf5Geometry::testConsistentFileOpens()
{
    QTemporaryDir dir;
    LoadStepManager& lsm = LoadStepManager::getInstance();
    QVERIFY(lsm.LoadFromHDF5(makeFile(dir, "ok.h5", 10, 3, 10, 10, 10)));
    QCOMPARE(lsm.getCubeSize(), 10);
    QVERIFY(lsm.getVoxelPtr() != nullptr);
    QCOMPARE(lsm.getVoxelPtr()[9][9][9], 1 + 9 % 3);
}

// audit/bad_cubesize.h5: cubeSize 200 over a 10^3 dataset crashed the reader.
void TestHdf5Geometry::testCubeSizeLargerThanTheDatasetRefused()
{
    QTemporaryDir dir;
    LoadStepManager& lsm = LoadStepManager::getInstance();
    QVERIFY(!lsm.LoadFromHDF5(makeFile(dir, "big.h5", 200, 3, 10, 10, 10)));
    QVERIFY(lsm.getVoxelPtr() == nullptr);
    QVERIFY(!lsm.isValid());
}

// audit/noncubic2.h5: 10 x 10 x 4 with cubeSize 10 read past every row.
void TestHdf5Geometry::testNonCubicDatasetRefused()
{
    QTemporaryDir dir;
    LoadStepManager& lsm = LoadStepManager::getInstance();
    QVERIFY(!lsm.LoadFromHDF5(makeFile(dir, "flat.h5", 10, 3, 10, 10, 4)));
    QVERIFY(lsm.getVoxelPtr() == nullptr);
    QVERIFY(!lsm.LoadFromHDF5(makeFile(dir, "flat0.h5", 0, 3, 4, 10, 10)));   // no usable cubeSize either
}

void TestHdf5Geometry::testNegativeGrainIdRefused()
{
    QTemporaryDir dir;
    LoadStepManager& lsm = LoadStepManager::getInstance();
    QVERIFY(!lsm.LoadFromHDF5(makeFile(dir, "neg.h5", 8, 3, 8, 8, 8, -7)));
    QVERIFY(lsm.getVoxelPtr() == nullptr);
}

// Files written while numPoints went through a short (BUG-012): 40000 grains
// were stored as -25536, 70000 as 4464. Such files open, with the count
// taken from the grid; a count above the largest id (Lattice: id 1, the
// panel's points) is the file's own and stays.
void TestHdf5Geometry::testShortNumPointsTakesTheLargestId()
{
    QTemporaryDir dir;
    LoadStepManager& lsm = LoadStepManager::getInstance();
    QVERIFY(lsm.LoadFromHDF5(makeFile(dir, "neg.h5", 6, int(short(40000)), 6, 6, 6)));
    QCOMPARE(lsm.getNumPoints(), 3);
    QVERIFY(lsm.getVoxelPtr() != nullptr);

    QVERIFY(lsm.LoadFromHDF5(makeFile(dir, "wrapped.h5", 6, 2, 6, 6, 6)));
    QCOMPARE(lsm.getNumPoints(), 3);

    QVERIFY(lsm.LoadFromHDF5(makeFile(dir, "zero.h5", 6, 0, 6, 6, 6)));
    QCOMPARE(lsm.getNumPoints(), 3);

    QVERIFY(lsm.LoadFromHDF5(makeFile(dir, "more.h5", 6, 50, 6, 6, 6)));
    QCOMPARE(lsm.getNumPoints(), 50);

    QVERIFY(lsm.LoadFromHDF5(makeFile(dir, "big.h5", 6, 40000, 6, 6, 6)));
    QCOMPARE(lsm.getNumPoints(), 40000);   // an int count above 32767 reads back as written
}

// --output to a path that cannot be written gave exit code 0 and no file
// (BUG-017): the writers log and go on, so the wrapper now says afterwards
// whether it opened and whether every call succeeded.
void TestHdf5Geometry::testWriteFailuresAreReported()
{
    {
        HDF5Wrapper bad("/proc/matviz_forbidden.h5");
        QVERIFY(!bad.isOpen());
        QVERIFY(!bad.ok());
        QVERIFY(!bad.flush());
    }
    QTemporaryDir dir;
    const std::string path = dir.filePath("w.h5").toStdString();
    {
        HDF5Wrapper h(path);
        QVERIFY(h.isOpen());
        h.write("/1", "cubeSize", 4);
        QVERIFY(h.ok());
        QVERIFY(h.flush());
        h.write("/1/cubeSize", "x", 1);   // a group where a dataset is: the write fails
        QVERIFY(!h.ok());
        QVERIFY(!h.flush());
    }
    HDF5Wrapper r(path, /*readOnly=*/true);
    QCOMPARE(r.readInt("/1", "cubeSize"), 4);   // what was written before stays
}
