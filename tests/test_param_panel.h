#ifndef TEST_PARAM_PANEL_H
#define TEST_PARAM_PANEL_H

#include <QObject>

// Numeric fields of the parameter panel: what the typed text is taken as.
class TestParamPanel : public QObject
{
    Q_OBJECT

private slots:
    void testIntFieldTakesWholeNumbersInRange();
    void testDoubleFieldReadsDecimalComma();
    void testRefusedText();
    void testSchemaRangesHoldTheirDefaults();
    void testCubeSizeFieldStopsAtTheSoftLimit();
};

#endif // TEST_PARAM_PANEL_H
