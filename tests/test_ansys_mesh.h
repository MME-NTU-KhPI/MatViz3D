#ifndef TEST_ANSYS_MESH_H
#define TEST_ANSYS_MESH_H

#include <QObject>

// The ANSYS model the wrapper writes for a voxel grid (no ANSYS needed).
class TestAnsysMesh : public QObject
{
    Q_OBJECT

private slots:
    void testOneLocalCsPerGrainFromTheGrid();
    void testNoSeedFileStillMeshes();
};

#endif // TEST_ANSYS_MESH_H
