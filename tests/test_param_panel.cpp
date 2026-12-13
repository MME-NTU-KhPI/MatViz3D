#include "test_param_panel.h"
#include "schemacontroller.h"
#include "algorithmfactory.h"
#include "voxelgrid.h"

#include <QtTest>

namespace {
const int kInt = ParamField::Int;
const int kDouble = ParamField::Double;
}

void TestParamPanel::testIntFieldTakesWholeNumbersInRange()
{
    SchemaController sc;
    QCOMPARE(sc.parseNumber("42", kInt, 1, 1000), QVariant(42));
    QCOMPARE(sc.parseNumber(" 7 ", kInt, 1, 1000), QVariant(7));
    QCOMPARE(sc.parseNumber("1", kInt, 1, 1000), QVariant(1));
    QCOMPARE(sc.parseNumber("1000", kInt, 1, 1000), QVariant(1000));
    QCOMPARE(sc.parseNumber("-3", kInt, QVariant(), QVariant()), QVariant(-3));
}

void TestParamPanel::testDoubleFieldReadsDecimalComma()
{
    SchemaController sc;
    QCOMPARE(sc.parseNumber("0,3", kDouble, 0.01, 0.99).toDouble(), 0.3);   // parseFloat gave 0
    QCOMPARE(sc.parseNumber("0.3", kDouble, 0.01, 0.99).toDouble(), 0.3);
    QCOMPARE(sc.parseNumber("2", kDouble, 0.2, 20.0).toDouble(), 2.0);
    QCOMPARE(sc.parseNumber("1e2", kDouble, 1.0, 1000.0).toDouble(), 100.0);
}

// What parseInt / parseFloat let through before (BUG-020).
void TestParamPanel::testRefusedText()
{
    SchemaController sc;
    for (const char* text : { "1e9", "12abc", "abc", "1.5", "0,5", "", "-", "99999999999" })
        QVERIFY2(!sc.parseNumber(QString::fromLatin1(text), kInt, QVariant(), QVariant()).isValid(), text);
    QVERIFY(!sc.parseNumber("-3", kInt, 1, 64).isValid());         // cells per edge
    QVERIFY(!sc.parseNumber("1001", kInt, 1, 1000).isValid());     // cube size above the GUI limit
    for (const char* text : { "nan", "inf", "-inf", "abc", "0.3x", "1,2,3" })
        QVERIFY2(!sc.parseNumber(QString::fromLatin1(text), kDouble, QVariant(), QVariant()).isValid(), text);
    QVERIFY(!sc.parseNumber("1.5", kDouble, 0.01, 0.99).isValid()); // relative density
    QVERIFY(!sc.parseNumber("0", kDouble, 0.01, 0.99).isValid());
}

// Every numeric field of every algorithm: a range that holds its own default,
// or the field refuses the value the panel starts with.
void TestParamPanel::testSchemaRangesHoldTheirDefaults()
{
    const AlgorithmFactory& factory = AlgorithmFactory::instance();
    const QStringList names = factory.algorithmNames();
    QVERIFY(!names.isEmpty());
    for (const QString& name : names) {
        for (const ParamField& f : factory.schemaFor(name)) {
            if (f.type != ParamField::Int && f.type != ParamField::Double)
                continue;
            const QString what = name + "/" + f.key;
            QVERIFY2(f.minValue.isValid() && f.maxValue.isValid(), qPrintable(what));
            QVERIFY2(f.minValue.toDouble() <= f.maxValue.toDouble(), qPrintable(what));
            QVERIFY2(f.defValue.toDouble() >= f.minValue.toDouble()
                         && f.defValue.toDouble() <= f.maxValue.toDouble(), qPrintable(what));
        }
    }
}

void TestParamPanel::testCubeSizeFieldStopsAtTheSoftLimit()
{
    const AlgorithmFactory& factory = AlgorithmFactory::instance();
    int sizeFields = 0;
    for (const QString& name : factory.algorithmNames()) {
        for (const ParamField& f : factory.schemaFor(name)) {
            if (f.key != "size")
                continue;
            ++sizeFields;
            QCOMPARE(f.maxValue.toInt(), 1000);
            QVERIFY(f.maxValue.toInt() <= VoxelGrid::kMaxSize);   // the CLI's hard ceiling is 1290
        }
    }
    QVERIFY(sizeFields > 0);
}
