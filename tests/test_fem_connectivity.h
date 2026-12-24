#ifndef TEST_FEM_CONNECTIVITY_H
#define TEST_FEM_CONNECTIVITY_H

#include <QObject>

// Which voxel contacts share nodes in the ANSYS model (--fem_connectivity): face for DLCA,
// the nodes merged by coordinate for everything else. No ANSYS needed.
class TestFemConnectivity : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanup();

    void testContacts_data();
    void testContacts();
    void testEveryNodeOfAWeakContactIsKept();
    void testDlcaDeckIsConsistent_data();
    void testDlcaDeckIsConsistent();
    void testAnchorOnlyInAnotherCorner();
    void testSpringsWhenTheMainPartMissesTheCorner();
    void testDenseCubeIsTheSharedMesh();

    void testSharedDlcaDeckIsUnchanged();
    void testOtherAlgorithmsAreUnchanged_data();
    void testOtherAlgorithmsAreUnchanged();

    void testModeOfAnAlgorithm_data();
    void testModeOfAnAlgorithm();
    void testFaceIsRefusedOnTheCommandLine();

    void testFileNamesTheStructureNotThePanel();
    void testNeuralCellKeepsThePanelNameInTheFile();
    void testSavedFaceResultsAreReadByNode();
};

#endif // TEST_FEM_CONNECTIVITY_H
