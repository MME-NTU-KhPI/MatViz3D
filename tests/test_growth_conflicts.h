#ifndef TEST_GROWTH_CONFLICTS_H
#define TEST_GROWTH_CONFLICTS_H

#include <QObject>

/// Conflicts of grains on one voxel and the growth front of Probability and Polycrystall.
class TestGrowthConflicts : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void testStructureDoesNotDependOnThreads_data();
    void testStructureDoesNotDependOnThreads();
    void testGrainIdGivesNoAdvantage_data();
    void testGrainIdGivesNoAdvantage();
    void testFrontIsCompleteAndWithoutRepeats_data();
    void testFrontIsCompleteAndWithoutRepeats();

private:
    int m_threads = 1;
};

#endif // TEST_GROWTH_CONFLICTS_H
