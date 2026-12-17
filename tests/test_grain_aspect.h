#ifndef TEST_GRAIN_ASPECT_H
#define TEST_GRAIN_ASPECT_H

#include <QObject>

/// Probability: scatter of the half-axis b between grains (--aspect_sigma, --aspect_kappa).
class TestGrainAspect : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void testZeroSigmaKeepsTheStructure();
    void testAspectsFollowTheLognormal();
    void testStructureDoesNotDependOnThreads();
    void testElongationFollowsTheGrain();
    void testKappaCouplesVolumeAndElongation();
    void testCommandLine();

private:
    int m_threads = 1;
};

#endif // TEST_GRAIN_ASPECT_H
