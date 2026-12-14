#ifndef TEST_GROWTHRECORDER_H
#define TEST_GROWTHRECORDER_H

#include <QObject>

class TestGrowthRecorder : public QObject
{
    Q_OBJECT

private slots:
    void algorithms_data();
    void algorithms();
    void frameSelection();
    void connectedFronts();
    void periodicAndDetachedFronts();
    void uniformPolycrystall();
    void memoryLimit();
    void gifRoundTrip();
    void gifFrameTiming();
    void gifPalette();
    void gifCancellation();
};

#endif
