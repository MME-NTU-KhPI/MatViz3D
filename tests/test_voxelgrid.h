#ifndef TEST_VOXELGRID_H
#define TEST_VOXELGRID_H

#include <QObject>

class TestVoxelGrid : public QObject
{
    Q_OBJECT

private slots:
    void testLayoutMatchesRows();
    void testCreateRefusesOutOfRange();
    void testReplacedGridIsFreed();
    void testAlgorithmGridOutlivesTheAlgorithm();
    void testGridKeepsItsOwnSize();
    void testMetadataTakesTheCubeSize();
};

#endif // TEST_VOXELGRID_H
