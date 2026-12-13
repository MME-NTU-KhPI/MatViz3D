#ifndef TEST_HDF5_GEOMETRY_H
#define TEST_HDF5_GEOMETRY_H

#include <QObject>

// Opening the geometry of an HDF5 file (LoadStepManager) that does not hold
// together: the voxels dataset against cubeSize, numPoints.
class TestHdf5Geometry : public QObject
{
    Q_OBJECT

private slots:
    void testConsistentFileOpens();
    void testCubeSizeLargerThanTheDatasetRefused();
    void testNonCubicDatasetRefused();
    void testNegativeGrainIdRefused();
    void testShortNumPointsTakesTheLargestId();
    void testWriteFailuresAreReported();
};

#endif // TEST_HDF5_GEOMETRY_H
