#ifndef TEST_POINTS_INPUT_H
#define TEST_POINTS_INPUT_H

#include <QObject>

// The points field of the parameter panel (Parameters::processPointInput).
class TestPointsInput : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void testCountInRangeTaken();
    void testBadCountRefused();
    void testConcentrationOutOfRangeRefused();
    void testConcentrationAboveIntRefused();
};

#endif // TEST_POINTS_INPUT_H
