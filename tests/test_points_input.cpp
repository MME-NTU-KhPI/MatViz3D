#include "test_points_input.h"
#include "parameters.h"
#include "schemacontroller.h"

#include <QtTest>

namespace {
int s_size = 0;
int s_points = 0;
QString s_mode;
}

void TestPointsInput::init()
{
    Parameters* p = Parameters::instance();
    s_size = p->getSize();
    s_points = p->getPoints();
    s_mode = p->getPointsMode();
}

void TestPointsInput::cleanup()
{
    Parameters* p = Parameters::instance();
    p->setSize(s_size);
    p->setPoints(s_points);
    p->setPointsMode(s_mode);
}

void TestPointsInput::testCountInRangeTaken()
{
    Parameters* p = Parameters::instance();
    p->setSize(10);
    p->setPointsMode("count");
    QVERIFY(p->processPointInput("1"));
    QCOMPARE(p->getPoints(), 1);
    QVERIFY(p->processPointInput("1000"));     // a seed in every voxel
    QCOMPARE(p->getPoints(), 1000);
    QVERIFY(p->processPointInput(" 25 "));
    QCOMPARE(p->getPoints(), 25);

    p->setPointsMode("density");
    QVERIFY(p->processPointInput("100"));
    QCOMPARE(p->getPoints(), 1000);
    QVERIFY(p->processPointInput("0.1"));
    QCOMPARE(p->getPoints(), 1);
    QVERIFY(p->processPointInput("2,5"));      // decimal comma, as typed in a ru/uk locale
    QCOMPARE(p->getPoints(), 25);
}

// Typed into the field these threw std::length_error out of the palette
// resize (BUG-008); now they are refused and points stays as it was.
void TestPointsInput::testBadCountRefused()
{
    Parameters* p = Parameters::instance();
    p->setSize(100);
    p->setPointsMode("count");
    QVERIFY(p->processPointInput("20"));
    for (const char* text : { "-5", "0", "", "abc", "12abc", "1e3", "1000001", "99999999999" }) {
        QVERIFY2(!p->processPointInput(QString::fromLatin1(text)), text);
        QCOMPARE(p->getPoints(), 20);
    }
}

void TestPointsInput::testConcentrationOutOfRangeRefused()
{
    Parameters* p = Parameters::instance();
    p->setSize(1000);
    p->setPointsMode("density");
    QVERIFY(p->processPointInput("0.002"));
    QCOMPARE(p->getPoints(), 20000);
    for (const char* text : { "300", "100.5", "0", "-1", "nan", "inf", "0.00000001" }) {
        QVERIFY2(!p->processPointInput(QString::fromLatin1(text)), text);
        QCOMPARE(p->getPoints(), 20000);
    }
}

// 100 % of a 1290^3 cube is 2 146 689 000 seeds, still an int; the old code
// cast lround() of larger products to int and wrapped negative.
void TestPointsInput::testConcentrationAboveIntRefused()
{
    Parameters* p = Parameters::instance();
    p->setPointsMode("density");
    p->setSize(1290);
    QVERIFY(p->processPointInput("100"));
    QCOMPARE(p->getPoints(), 1290 * 1290 * 1290);
    p->setSize(1300);                           // 2 197 000 000 > INT_MAX
    QVERIFY(!p->processPointInput("100"));
    QCOMPARE(p->getPoints(), 1290 * 1290 * 1290);
    QVERIFY(p->getPoints() > 0);
}

// A rebuilt panel (another algorithm, a preset) seeds the points field from
// the schema's defValue. Under "density" that was the raw count, which the
// field then read as a percentage: 50 points became 500 000 (BUG-001).
void TestPointsInput::testPanelShowsTheConcentration()
{
    Parameters* p = Parameters::instance();
    p->setSize(100);
    p->setPointsMode("count");
    QVERIFY(p->processPointInput("50"));
    p->setPointsMode("density");

    SchemaController sc;
    sc.onAlgorithmSelected("Voronoi");
    QString shown;
    for (const QVariant& v : sc.mainSchema()) {
        const QVariantMap m = v.toMap();
        if (m["key"].toString() == "points")
            shown = m["defValue"].toString();
    }
    QCOMPARE(shown, p->pointsDisplayValue());   // "0.005", not "50"
    QCOMPARE(shown, QString("0.005"));
    QCOMPARE(p->getPoints(), 50);

    p->setPointsMode("count");
    sc.onAlgorithmSelected("Voronoi");
    for (const QVariant& v : sc.mainSchema()) {
        const QVariantMap m = v.toMap();
        if (m["key"].toString() == "points")
            shown = m["defValue"].toString();
    }
    QCOMPARE(shown, QString("50"));
}
