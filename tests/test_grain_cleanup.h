#ifndef TEST_GRAIN_CLEANUP_H
#define TEST_GRAIN_CLEANUP_H

#include <QObject>

/// Cleanup of a grown grain map (grainclean.hpp) and its option --grain_smooth.
class TestGrainCleanup : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void testSingleForeignVoxelDisappears();
    void testFlatBoundaryStays();
    void testEqualVotesChangeNothing();
    void testLargestPartStays();
    void testGrainAcrossThePeriodicFace();
    void testEmptyVoxelsStay();
    void testIslandInEmptySpaceKeepsItsId();
    void testThreadsDoNotMatter();
    void testNoNewIds();
    void testZeroPassesChangeNothing();
    void testOption();

private:
    int m_threads = 1;
};

#endif // TEST_GRAIN_CLEANUP_H
